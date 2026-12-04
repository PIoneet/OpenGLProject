#include "Camera.h"
#include "Robot.h"
#include "Renderer.h"
#include "Stage.h"
#include "Impact.h"

// ============================================================
//  필살기 카메라 연출 (제안서의 차별점)
//
//  3인칭 -> 1인칭(플레이어 눈) -> 맞는 상대 얼굴 앞 -> 3인칭 복귀.
//
//  모드를 "딱딱 전환" 하지 않고, 각 시점의 목표 위치를 매 프레임 전부 계산한 뒤
//  가중치로 섞는다. 이렇게 하면 전환 구간이 저절로 부드러운 이동이 되고,
//  경계에서 카메라가 튀는 일이 없다.
//
//      가중치 ┤   3인칭 ＼        ／ 3인칭
//             │          ＼      ／
//             │  1인칭 ／  ＼  ／
//             │      ／  얼굴앞 ＼
//             └────┬────┬────┬────┬──→ 필살기 진행도 t
//                 0.18 0.55 0.62 0.86
//                      (타격)
// ============================================================

namespace
{
    // 연출 구간 경계 (필살기 진행도 t 기준). specialImpactT = 0.55 가 타격 시점.
    const float toFirstStart = 0.00f, toFirstEnd = 0.18f;   // 3인칭 -> 1인칭
    const float toFaceStart = 0.52f, toFaceEnd = 0.62f;     // 1인칭 -> 얼굴 앞
    const float toBackStart = 0.86f, toBackEnd = 1.00f;     // 얼굴 앞 -> 3인칭

    // 상대 얼굴 앞 시점의 오프셋.
    // 잡고 거는 필살기는 두 로봇이 1.0 도 안 떨어져 있다. 정면으로 많이 빼면
    // 카메라가 때리는 쪽 몸 안으로 들어가 자기 몸만 찍힌다.
    // 그래서 정면은 조금만, 옆으로 크게 비껴서 3/4 각도로 잡는다.
    // 육면체 로봇은 몸통이 두꺼워서 얼굴에 너무 붙이면 몸통만 화면을 채운다.
    // 머리에서 약 2.1 떨어진 3/4 상단 각도가 얼굴과 자세가 함께 읽힌다.
    const float faceFront = 1.00f;
    const float faceSide = 2.10f;
    const float faceLift = 0.70f;
    const float faceAimDrop = 0.35f;   // 머리보다 살짝 아래를 본다 -> 무릎과 자세가 같이 들어온다

    const float firstPersonFov = 58.0f;   // 1인칭은 시야를 넓혀 속도감을 준다
    const float impactFov = 42.0f;        // 타격 순간엔 좁혀서 얼굴에 집중시킨다

    // 0 -> 1 로 부드럽게 올라가는 램프 (양 끝에서 기울기가 0 이라 이어붙여도 안 튄다)
    float SmoothRamp(float x, float a, float b)
    {
        if (b <= a) return (x >= b) ? 1.0f : 0.0f;
        const float t = glm::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // ---- 3인칭 추적 ----
    void FollowShot(const Camera& cam, const Robot& player,
        glm::vec3& outPos, glm::vec3& outTarget)
    {
        const glm::mat4 root = RobotRootMatrix(player);

        outPos = glm::vec3(root * glm::vec4(cam.followSide, cam.followHeight, -cam.followDist, 1.0f));

        // 로봇보다 한참 앞(상대가 서 있는 쪽)을 본다
        // -> 플레이어가 화면 아래쪽, 상대가 화면 가운데에 놓인다
        const glm::vec3 lookLocal = RobotSpec::headCenter + glm::vec3(0.0f, -0.9f, 3.2f);
        outTarget = glm::vec3(root * glm::vec4(lookLocal, 1.0f));

        // 로봇이 벽에 붙거나 점프하면 카메라가 벽/천장 밖으로 밀려난다.
        // 그대로 두면 방이 뚫려 보이므로 방 안으로 당겨 둔다.
        ClampCameraInsideRoom(outPos, 0.3f);
    }

    // ---- 1인칭 : 플레이어의 눈에서 상대를 본다 ----
    const float minViewDist = 1.30f;   // 피사체가 이보다 가까우면 뒤로 물린다

    void FirstPersonShot(const RobotParts& playerParts, const glm::vec3& victimHead,
        glm::vec3& outPos, glm::vec3& outTarget)
    {
        outPos = RobotEyePos(playerParts);
        outTarget = victimHead;

        // 잡고 거는 필살기는 상대가 코앞에 있어서, 눈 위치 그대로면
        // 화면이 상대 몸통으로 꽉 차 아무것도 안 보인다.
        // 모자란 거리만큼만 시선 반대로 물러난다 (1인칭 느낌은 유지된다).
        const glm::vec3 toVictim = victimHead - outPos;
        const float dist = glm::length(toVictim);

        if (dist > 1e-4f && dist < minViewDist)
            outPos -= (toVictim / dist) * (minViewDist - dist);

        ClampCameraInsideRoom(outPos, 0.15f);
    }

    // ---- 타격 순간 : 맞는 상대의 얼굴 앞 ----
    void VictimFaceShot(const Robot& victim, const glm::vec3& victimHead,
        glm::vec3& outPos, glm::vec3& outTarget)
    {
        // 상대가 바라보는 방향(= 플레이어 쪽) 앞에 선다
        const glm::vec3 forward = RobotForward(victim);
        const glm::vec3 side{ -forward.z, 0.0f, forward.x };

        // 쓰러진 상대를 밟을 때는 머리가 바닥 근처(y 0.3)에 있다.
        // 그대로 옆에 서면 카메라가 낮아 바닥만 보이고,
        // 머리보다 아래를 겨누면 아예 바닥 밑을 본다.
        // 머리가 낮을수록 카메라를 올리고, 겨냥 하향은 줄인다.
        const float lowness = glm::clamp((1.7f - victimHead.y) / 1.4f, 0.0f, 1.0f);

        outPos = victimHead
            + forward * faceFront
            + side * faceSide
            + glm::vec3(0.0f, faceLift + lowness * 1.5f, 0.0f);

        // 머리만 정확히 보면 무릎이 화면 밖으로 나간다. 조금 아래를 겨눈다.
        // 단 누워 있을 때는 내려다보는 각이라 하향 겨냥이 필요 없다.
        outTarget = victimHead - glm::vec3(0.0f, faceAimDrop * (1.0f - lowness), 0.0f);

        ClampCameraInsideRoom(outPos, 0.15f);
    }

    // 타격 순간 카메라를 작게 떤다.
    // 서로 다른 주파수의 sin 을 쓰면 난수 없이도 불규칙해 보인다.
    glm::vec3 ShakeOffset(float amount)
    {
        if (amount <= 0.0f) return glm::vec3(0.0f);

        const float t = static_cast<float>(glfwGetTime());
        const float a = amount * amount * 0.16f;   // 제곱해서 끝자락을 빨리 죽인다

        return glm::vec3(std::sin(t * 57.0f),
            std::sin(t * 73.0f + 1.3f),
            std::sin(t * 91.0f + 2.7f)) * a;
    }
}

void ResetCamera(Camera& cam)
{
    cam.mode = CameraMode::Follow;
    cam.up = glm::vec3(0.0f, 1.0f, 0.0f);
    cam.fovDeg = 45.0f;
    cam.snapNext = true;    // 다음 갱신에서 목표 위치로 즉시 이동
}

void UpdateCamera(Camera& cam, const Robot& player, const RobotParts& playerParts,
    const Robot& victim, const RobotParts& victimParts, float dt)
{
    glm::vec3 followPos, followTarget;
    FollowShot(cam, player, followPos, followTarget);

    const float t = SpecialProgress(player);

    // ---------- 평소 : 3인칭만 ----------
    if (t < 0.0f)
    {
        cam.mode = CameraMode::Follow;
        cam.firstPersonWeight = 0.0f;
        cam.fovDeg += (45.0f - cam.fovDeg) * SmoothFactor(6.0f, dt);

        if (cam.snapNext)
        {
            cam.pos = followPos;
            cam.target = followTarget;
            cam.snapNext = false;
        }
        else
        {
            // 프레임레이트에 상관없이 같은 느낌으로 따라붙는 지수 보간
            cam.pos += (followPos - cam.pos) * SmoothFactor(cam.posLambda, dt);
            cam.target += (followTarget - cam.target) * SmoothFactor(cam.targetLambda, dt);
        }

        // 흔들림은 보간된 결과 위에 얹는다. 목표값에 섞으면 보간이 흔들림을 먹어 버린다.
        const glm::vec3 shake = ShakeOffset(CurrentShake());
        cam.pos += shake;
        cam.target += shake * 0.25f;
        return;
    }

    // ---------- 필살기 연출 ----------
    const glm::vec3 victimHead = RobotHeadPos(victimParts);

    glm::vec3 firstPos, firstTarget;
    FirstPersonShot(playerParts, victimHead, firstPos, firstTarget);

    glm::vec3 facePos, faceTarget;
    VictimFaceShot(victim, victimHead, facePos, faceTarget);

    // 구간 가중치. 세 시점을 동시에 계산해 두고 섞기 때문에
    // "전환" 이 곧 "부드러운 이동" 이 된다.
    const float inFirst = SmoothRamp(t, toFirstStart, toFirstEnd);
    const float inFace = SmoothRamp(t, toFaceStart, toFaceEnd);
    const float outFace = SmoothRamp(t, toBackStart, toBackEnd);

    float wFace = inFace * (1.0f - outFace);
    float wFirst = inFirst * (1.0f - inFace);
    float wFollow = glm::max(0.0f, 1.0f - wFirst - wFace);

    const float sum = wFollow + wFirst + wFace;
    if (sum > 1e-5f)
    {
        wFollow /= sum;
        wFirst /= sum;
        wFace /= sum;
    }

    cam.firstPersonWeight = wFirst;

    cam.mode = (wFace > 0.5f) ? CameraMode::VictimFace
        : (wFirst > 0.5f) ? CameraMode::FirstPerson
        : CameraMode::Follow;

    // 가중 평균. 이미 램프가 부드러우므로 지수 보간을 덧씌우지 않는다
    // (덧씌우면 연출이 한 박자 늦게 따라와 타격 타이밍이 어긋난다).
    cam.pos = followPos * wFollow + firstPos * wFirst + facePos * wFace;
    cam.target = followTarget * wFollow + firstTarget * wFirst + faceTarget * wFace;

    // 시야각도 같이 섞는다. 타격 직후 확 좁혀서 얼굴에 집중시킨다.
    const float punchIn = inFace * (1.0f - outFace);
    const float wantFov = 45.0f * wFollow
        + firstPersonFov * wFirst
        + impactFov * wFace;

    cam.fovDeg = wantFov;
    (void)punchIn;

    const glm::vec3 shake = ShakeOffset(CurrentShake());
    cam.pos += shake;
    cam.target += shake * 0.25f;

    ClampCameraInsideRoom(cam.pos, 0.15f);

    // 연출이 끝나는 순간 3인칭으로 이어지도록, 마지막엔 추적 시점과 같아져 있다
    cam.snapNext = false;
}

void ApplyCamera(const Camera& cam, int fbWidth, int fbHeight)
{
    const glm::mat4 view = glm::lookAt(cam.pos, cam.target, cam.up);

    const float aspect = (fbHeight > 0)
        ? static_cast<float>(fbWidth) / static_cast<float>(fbHeight)
        : 1.0f;
    const glm::mat4 proj = glm::perspective(glm::radians(cam.fovDeg), aspect, 0.1f, 100.0f);

    SetCameraUniforms(view, proj, cam.pos);
}
