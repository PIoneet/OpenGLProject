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
    // 3인칭 시점과 1인칭(눈) 시점은 약 6.5 떨어져 있다. 구간이 짧으면 그 거리를
    // 짧은 시간에 훑어야 해서 프레임당 이동량이 커지고, 프레임이 조금만 늘어져도
    // 카메라가 순간이동한 것처럼 보인다.
    //  (실측: 0.86~1.00 복귀 구간은 6.5 를 0.22초에 훑어 프레임당 1.2 까지 이동했다)
    // 그래서 들어가는 구간과 복귀 구간을 둘 다 넓혔다. 얼굴 앞 체류가 0.24 -> 0.16
    // 으로 줄지만 1.6초 필살기에서 0.26초라 얼굴을 읽기에는 충분하다.
    const float toFirstStart = 0.00f, toFirstEnd = 0.22f;   // 3인칭 -> 1인칭 (0.18 에서 넓힘)
    const float toFaceStart = 0.52f, toFaceEnd = 0.62f;     // 1인칭 -> 얼굴 앞
    const float toBackStart = 0.78f, toBackEnd = 1.00f;     // 얼굴 앞 -> 3인칭 (0.86 에서 넓힘)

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

    // 밟기 전용 구도 (두 단계로 쓴다 : 넓게 -> 클로즈업)
    const float stompWideFov = 50.0f;     // 다리를 드는 동안은 넓게, 거는 쪽까지 담는다
    const float stompCloseFov = 40.0f;    // 밟는 순간은 좁혀서 발과 가슴에 집중
    //
    // [중요] 여백(pad)은 "거리 = (세로길이/2 + pad) / tan(시야각/2)" 의 상수항이다.
    // 즉 **발이 가슴에 닿는 순간의 거리**를 사실상 이 값이 정한다.
    // 처음에는 1.15 / 0.95 로 뒀는데, 다리를 들어도 세로 길이가 0.49 밖에 안 되므로
    // 거리가 최소값(2.40)에 붙어 **줌인이 3.26 -> 2.40(26%) 밖에 안 일어났다.**
    // 그래서 "클로즈업이 안 된다" 는 말이 나왔다.
    // 지금은 두 구도 모두 닿는 순간의 거리를 직접 정하고, 그 위에 다리 높이만큼
    // 멀어지게 둔다 -> 넓게 3.12 -> 클로즈업 1.60 (거의 2배 줌인).
    // 1.60 까지 당겨 봤더니 이번에는 **육면체가 화면을 덮어** 무엇이 무엇인지
    // 읽히지 않았다. 2.05 면 밟힌 가슴 · 누른 발 · 상대 머리가 한 화면에 들어온다.
    const float stompWidePad = 1.21f;     // 닿는 순간 2.60 (거는 쪽 몸까지 들어간다)
    const float stompClosePad = 0.74f;    // 닿는 순간 2.05 (발과 가슴, 머리까지)
    const float stompWideNear = 2.40f;
    const float stompCloseNear = 1.55f;   // 육면체 가슴이 화면을 덮지 않는 최소 거리
    const float stompCloseFar = 3.00f;
    const float stompFar = 5.00f;

    // 벽꽂기 전용 구도 (밟기와 같은 생각 : 넓게 -> 클로즈업)
    const float wallWideFov = 50.0f;
    const float wallCloseFov = 40.0f;
    const float wallWidePad = 0.72f;     // 닿는 순간의 거리를 정한다(밟기와 같은 역산)
    const float wallWideNear = 2.80f;
    const float wallWideFar = 4.30f;
    const float wallCloseDist = 3.15f;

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
    void VictimFaceShot(const Robot& victim, const glm::vec3& victimHead, float t,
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

        // 얼굴 앞 구간은 목표가 거의 고정이라, 예전에는 카메라가 15프레임(약 0.23초)
        // 동안 이동량이 정확히 0 이었다. 화면이 멈춘 것처럼 보이는 데다, 복귀 구간에서
        // 속도 0 에서 갑자기 출발하니 그 순간이 "툭" 끊겨 보였다.
        // 아주 느리게 돌면서 조금씩 다가가게 둔다. 들고 찍는 카메라 느낌이 나고,
        // 복귀로 넘어갈 때 이미 움직이고 있어서 출발이 부드럽다.
        const float drift = glm::max(0.0f, t - toFaceStart);
        const float driftN = glm::clamp(drift / (toBackStart - toFaceStart), 0.0f, 1.0f);
        const float ang = glm::radians(-26.0f * drift);   // 체류 동안 약 7도
        // 거리는 "조금 물러나는" 쪽으로만 움직인다.
        // 다가가게 했더니 머리에서 2.4 떨어져야 얼굴과 자세가 함께 읽히는 거리가
        // 2.1 까지 좁혀져 몸통이 화면을 덮었다. 멀어지는 쪽은 그 위험이 없다.
        const float dolly = 1.0f + 0.06f * driftN;

        const glm::vec3 flat = forward * (faceFront * dolly) + side * (faceSide * dolly);
        const glm::vec3 orbit{ flat.x * std::cos(ang) + flat.z * std::sin(ang),
                               0.0f,
                              -flat.x * std::sin(ang) + flat.z * std::cos(ang) };

        outPos = victimHead + orbit
            + glm::vec3(0.0f, faceLift + lowness * 1.5f + 0.18f * driftN, 0.0f);

        // 머리만 정확히 보면 무릎이 화면 밖으로 나간다. 조금 아래를 겨눈다.
        // 단 누워 있을 때는 내려다보는 각이라 하향 겨냥이 필요 없다.
        outTarget = victimHead - glm::vec3(0.0f, faceAimDrop * (1.0f - lowness), 0.0f);

        ClampCameraInsideRoom(outPos, 0.15f);
    }

    // ---- 밟기 전용 구도 ----
    //
    // 누운 상대에게는 다른 필살기의 구도가 둘 다 맞지 않는다.
    //  * "얼굴 앞" : 머리가 바닥 근처(y 0.3)라 `lowness` 보정이 카메라를 1.5 나 들어올리고
    //    옆으로도 2.10 벌어져, 밟는 장면이 아니라 **멀찍이서 바닥을 비추는** 그림이 된다.
    //  * "1인칭"   : 눈에서 바닥을 내려다보므로 화면이 **자기 가슴팍으로 꽉 찬다.**
    //    (밟기는 자기 몸을 그리는 예외라 더 심하다 — 실측 20프레임 중 7프레임이 그랬다)
    //
    // 그래서 밟기만 **옆에서 보는 한 가족의 구도 두 단계**로 바꿨다.
    //   넓게(다리를 드는 동안) -> 클로즈업(밟는 순간). 가중치 혼합이 그대로 줌인이 된다.
    //
    // 거리는 상수가 아니라 "발과 머리가 화면에 다 들어오는 최소 거리" 로 매 프레임 구한다.
    // 발이 내려올수록 둘 사이가 좁아지므로 거리가 저절로 줄어, 연출을 따로
    // 키프레임하지 않아도 **모션이 카메라를 끌고 간다.**
    void StompShot(const Robot& attacker, const glm::vec3& chest,
        const glm::vec3& stompFoot, float t, bool wide,
        glm::vec3& outPos, glm::vec3& outTarget, float& outFov)
    {
        const float fov = wide ? stompWideFov : stompCloseFov;
        const float pad = wide ? stompWidePad : stompClosePad;
        outFov = fov;

        // 겨냥은 **밟히는 자리(가슴)**. 넓은 구도에서는 발 쪽으로 절반 올려 둘 다 담는다.
        const glm::vec3 aim = glm::mix(chest, stompFoot, wide ? 0.45f : 0.22f);

        // 세로로 담아야 할 길이 -> 그 길이가 화면에 꽉 차는 거리
        const float span = std::fabs(stompFoot.y - chest.y);
        const float halfH = span * 0.5f + pad;
        const float dist = glm::clamp(halfH / std::tan(glm::radians(fov * 0.5f)),
            wide ? stompWideNear : stompCloseNear,
            wide ? stompFar : stompCloseFar);

        // 밟는 쪽 -> 밟히는 자리 축. 그 수직 방향(옆)에서 봐야 다리가 내려오는 호가 보인다.
        //
        // [중요] 예전에는 이 축을 victimHead 로 구했다. 그런데 누운 몸의 머리는
        // 밟는 쪽 **뒤**에 있을 수 있다(실측: 머리 z 3.80 / 밟는 쪽 z 4.23).
        // 그러면 축이 180도 뒤집혀 카메라가 반대쪽으로 돌아가 버린다.
        // 밟는 자리는 늘 앞에 있으므로 그쪽으로 구한다.
        glm::vec3 axis = chest - attacker.pos;
        axis.y = 0.0f;
        const float axisLen = glm::length(axis);
        axis = (axisLen > 1e-4f) ? axis / axisLen : glm::vec3(0.0f, 0.0f, 1.0f);
        const glm::vec3 perp{ -axis.z, 0.0f, axis.x };

        // 체류 구간에서 자세가 거의 멈추므로 아주 느리게 돌려 둔다
        // (얼굴 앞 시점에서 15프레임 동안 이동량이 0 이었던 것과 같은 이유)
        // 두 구도 모두 **자기 구간이 시작된 뒤부터** 아주 느리게 돈다.
        // 넓은 구도에 드리프트가 없었을 때 다리를 드는 동안 이동량이 정확히 0 인
        // 프레임이 10개 나왔다(얼굴 앞 시점에서 겪은 것과 같은 "멈춘 화면").
        const float drift = glm::max(0.0f, t - (wide ? toFirstEnd : toFaceStart));
        const float ang = glm::radians((wide ? -14.0f : -18.0f) * drift);
        const glm::vec3 flat = perp * 0.92f + axis * 0.24f;
        const glm::vec3 orbit{ flat.x * std::cos(ang) + flat.z * std::sin(ang),
                               0.0f,
                              -flat.x * std::sin(ang) + flat.z * std::cos(ang) };

        // [중요] 충분히 내려다봐야 한다. 광원이 천장에 하나뿐이라 바닥에 누운 로봇은
        // **윗면만 빛을 받는다.** 낮은 각에서 보면 옆면만 보여 화면이 통째로 어둡다.
        // 처음에 0.34 로 뒀다가 클로즈업 구간이 전부 시커멓게 나왔다.
        // 거는 쪽이 밟을 자리 바로 위에 서 있어서, 각이 낮으면 그 몸통이 화면 위를 덮는다.
        const float rise = wide ? 0.62f : 0.84f;

        // 체류하는 동안 조금씩 물러난다. 멈춘 화면도 피하고(얼굴 앞 시점과 같은 이유),
        // 3인칭으로 돌아갈 때 카메라가 거는 쪽 몸을 뚫고 지나가는 거리도 줄어든다.
        const float dolly = 1.0f + (wide ? 0.20f : 0.45f) * drift;
        outPos = aim + glm::normalize(orbit + glm::vec3(0.0f, rise, 0.0f)) * (dist * dolly);
        outTarget = aim;

        ClampCameraInsideRoom(outPos, 0.15f);
    }

    // 벽꽂기 전용 구도.
    //
    // 두 시점이 **둘 다 쓸 수 없다.**
    //   1인칭 : 상대 뒤통수가 0.95 앞에 있어 화면이 통째로 막힌다.
    //   얼굴 앞 : 상대가 벽을 보고 있으므로 "얼굴 앞" 은 **벽 속**이다.
    // 그래서 밟기처럼 옆에서 보는 한 가족의 구도 두 단계로 바꾼다.
    // 옆에서 봐야 "얼굴이 벽에 눌리고 팔이 밀고 있는" 그림이 한 화면에 들어온다.
    void WallSlamShot(const Robot& attacker, const glm::vec3& victimHead,
        const glm::vec3& attackerHead, float t, bool wide, float& sideSign,
        glm::vec3& outPos, glm::vec3& outTarget, float& outFov)
    {
        outFov = wide ? wallWideFov : wallCloseFov;

        // 벽 법선 = 거는 쪽이 보는 방향 (StartSpecial 이 벽을 보게 세웠다).
        // 상대의 yaw 는 연출 중에 180도 돌아가므로 쓰면 카메라가 같이 휩쓸린다.
        glm::vec3 n = RobotForward(attacker);
        n.y = 0.0f;
        const float nl = glm::length(n);
        n = (nl > 1e-4f) ? n / nl : glm::vec3(0.0f, 0.0f, 1.0f);

        // 좌우 중 **방이 더 넓은 쪽**에서 본다 (구석에서 벽에 끼지 않게)
        // [중요] 좌우는 **처음 한 번만** 고른다. 매 프레임 다시 고르면 상대가
        // 방 중앙선을 지날 때 기준이 뒤집혀 카메라가 반대쪽으로 날아간다.
        glm::vec3 perp{ -n.z, 0.0f, n.x };
        if (sideSign == 0.0f)
            sideSign = (DistanceToWall(victimHead, perp)
                      < DistanceToWall(victimHead, -perp)) ? -1.0f : 1.0f;
        perp *= sideSign;

        // [중요] 겨냥을 **벽면의 찍히는 자리**에 못박는다.
        // 머리를 겨냥하면 머리가 움직인 만큼 카메라도 같이 따라가서
        // **화면에서는 머리가 제자리에 있는 것으로 보인다** —
        // 그것이 "찍히는 느낌이 전혀 없다" 의 정체였다.
        const glm::vec3 contact = victimHead + n * DistanceToWall(victimHead, n);

        if (wide)
        {
            // 벽면의 찍히는 자리 ~ 거는 쪽 머리를 한 화면에 담는 최소 거리.
            // 둘 다 n 축 위에 있고 카메라는 옆에서 보니 그 거리가 곧 화면 가로폭이다.
            // 머리가 벽으로 끌려 들어오며 둘 사이가 좁아지므로
            // **거리가 저절로 줄어 찍는 순간 줌인이 된다** (밟기와 같은 방식).
            // [중요] 상한(wallWideFar)을 낮게 잡는다. 동일한 구도를
            // 계속 맞추면 둘을 당기는 동안 카메라가 같이 물러나
            // **화면에서는 머리가 거의 안 움직인다**(또 같은 문제).
            // 상한에 붙여 놓으면 당기는 구간은 거리가 고정되어
            // 머리가 화면을 가로지르며 뒤로 빠진다.
            const float span = glm::length(contact - attackerHead);
            const float dist = glm::clamp(
                (span * 0.5f + wallWidePad) / std::tan(glm::radians(wallWideFov * 0.5f)),
                wallWideNear, wallWideFar);

            const glm::vec3 aim = glm::mix(contact, attackerHead, 0.42f);
            const glm::vec3 dir = glm::normalize(perp
                - n * 0.52f + glm::vec3(0.0f, 0.44f, 0.0f));

            outPos = aim + dir * dist;
            outTarget = aim;
        }
        else
        {
            // 찍힌 뒤: 눌린 얼굴에 붙는다. 겨냥도 벽면 바로 앞이다.
            // 벽에서 얼마나 물러나 볼 것인가(-n 성분)가 이 구도의 전부다.
            // 많이 물러나면 벽을 정면으로 보게 되어 **얼굴이 벽에 눌린 것이
            // 아니라 그냥 둘이 서 있는** 그림이 된다.
            const glm::vec3 aim = glm::mix(contact - n * 0.24f, attackerHead, 0.10f)
                                - glm::vec3(0.0f, 0.14f, 0.0f);

            // 얼굴 앞 시점에서 겪은 "멈춘 화면" 을 막는 드리프트.
            const float drift = glm::max(0.0f, t - toFaceStart);
            const float ang = glm::radians(-16.0f * drift);
            const glm::vec3 swung{ perp.x * std::cos(ang) + perp.z * std::sin(ang),
                                   0.0f,
                                  -perp.x * std::sin(ang) + perp.z * std::cos(ang) };
            const glm::vec3 dir = glm::normalize(swung
                - n * 0.30f + glm::vec3(0.0f, 0.72f, 0.0f));

            outPos = aim + dir * (wallCloseDist * (1.0f + 0.24f * drift));
            outTarget = aim;
        }

        ClampCameraInsideRoom(outPos, 0.15f);
    }

    // 타격 순간 카메라를 작게 떤다.
    // 서로 다른 주파수의 sin 을 쓰면 난수 없이도 불규칙해 보인다.
    glm::vec3 ShakeOffset(float amount, float viewDist)
    {
        if (amount <= 0.0f) return glm::vec3(0.0f);

        const float t = static_cast<float>(glfwGetTime());

        // [중요] 주파수는 프레임레이트가 표본화할 수 있는 범위여야 한다.
        // 예전 값 57 / 73 / 91 rad/s 는 9~14.5Hz 로, 60fps 에서 한 주기를 4~6번밖에
        // 표본화하지 못한다. 그래서 "흔들림" 이 아니라 프레임마다 제멋대로 튀는
        // 지글거림으로 보였다 (실측: 히트스톱 9프레임 동안 카메라가 프레임당
        // 0.10~0.24 씩 아무 방향으로나 움직였다 — 끊김의 가장 큰 원인이었다).
        // 처음 고칠 때 28 / 36 / 44 (4.5~7Hz) 까지 낮췄더니 끊김은 사라졌지만
        // 너무 느릿해져서 "떨림" 이 아니라 흐느적거림이 됐다.
        // 34 / 43 / 53 rad/s (5.4~8.4Hz) 가 절충점이다 — 한 주기에 7.1 표본이라
        // 여전히 매끄럽고(원래 값은 4.1 이었다), 0.2초 감쇠 동안 1.7 주기를 떨어
        // 날카로움이 살아난다.
        //
        // [세기] 끊김의 원인은 주파수였지 세기가 아니었다. 처음에 0.10 까지
        // 줄였던 것은 과잉 교정이라 0.17 로 되돌렸다.
        // 거리 비례는 남긴다(얼굴 앞은 피사체가 2 밖에 안 떨어져 있어서 같은
        // 세기면 화면에서 훨씬 크게 흔들린다) — 다만 바닥을 0.35 -> 0.70 으로
        // 올려 가까운 시점에서도 타격이 충분히 느껴지게 했다.
        const float a = amount * amount * 0.17f        // 제곱해서 끝자락을 빨리 죽인다
            * glm::clamp(viewDist / 4.0f, 0.70f, 1.0f);

        return glm::vec3(std::sin(t * 34.0f),
            std::sin(t * 43.0f + 1.3f),
            std::sin(t * 53.0f + 2.7f)) * a;
    }

    // 맞는 순간 카메라를 시선 반대쪽으로 한 번 세게 밀었다가 되돌린다.
    //
    // 좌우로 떠는 흔들림만으로는 "떨리기만" 하고 맞은 느낌이 약하다.
    // 대칭으로 왔다 갔다 하는 운동은 방향이 없어서 충격으로 읽히지 않기 때문이다.
    // 한 방향으로 확 밀렸다가 돌아와야 그제야 "맞았다" 가 된다.
    // 세기를 제곱해 끝자락을 죽이고, 감쇠도 흔들림의 두 배(11/s)라 한 방으로 끝난다.
    glm::vec3 KickOffset(const glm::vec3& pos, const glm::vec3& target)
    {
        const float k = CurrentKick();
        if (k <= 0.0f) return glm::vec3(0.0f);

        const glm::vec3 view = target - pos;
        const float len = glm::length(view);
        if (len < 1e-4f) return glm::vec3(0.0f);

        // 0.45 로 뒀더니 카메라 변위가 원래 버전의 2.3배가 나와서, 맞은 느낌을
        // 넘어 카메라가 끌려다니는 것처럼 보였다. 0.28 이면 약 1.7배 —
        // 원래보다 확실히 세면서 과하지 않다.
        return -(view / len) * (k * k * 0.28f);
    }
}

void ResetCamera(Camera& cam)
{
    cam.mode = CameraMode::Follow;
    cam.up = glm::vec3(0.0f, 1.0f, 0.0f);
    cam.fovDeg = 45.0f;
    cam.shakeOffset = glm::vec3(0.0f);
    cam.snapNext = true;    // 다음 갱신에서 목표 위치로 즉시 이동
}

void UpdateCamera(Camera& cam, const Robot& player, const RobotParts& playerParts,
    const Robot& victim, const RobotParts& victimParts, float dt)
{
    glm::vec3 followPos, followTarget;
    FollowShot(cam, player, followPos, followTarget);

    const float t = SpecialProgress(player);

    // 카메라 보간은 "보여 주기 위한" 필터라 실제 시간으로 돌려야 한다.
    // 게임 dt 를 쓰면 히트스톱 동안(dt 가 8%) 보간까지 같이 얼어붙어서,
    // 타격 직후 0.14초 동안 카메라가 멈췄다가 갑자기 튀어나간다.
    const float camDt = glm::max(RealDeltaTime(), 1e-5f);

    // ---------- 평소 : 3인칭만 ----------
    if (t < 0.0f)
    {
        cam.mode = CameraMode::Follow;
        cam.firstPersonWeight = 0.0f;
        cam.fovDeg += (45.0f - cam.fovDeg) * SmoothFactor(6.0f, camDt);

        if (cam.snapNext)
        {
            cam.pos = followPos;
            cam.target = followTarget;
            cam.snapNext = false;
        }
        else
        {
            // 프레임레이트에 상관없이 같은 느낌으로 따라붙는 지수 보간
            cam.pos += (followPos - cam.pos) * SmoothFactor(cam.posLambda, camDt);
            cam.target += (followTarget - cam.target) * SmoothFactor(cam.targetLambda, camDt);
        }

        // 흔들림은 pos 에 더하지 않고 따로 들고 있는다 (ApplyCamera 에서 합친다).
        // 더해 버리면 그 값이 다음 프레임 보간의 출발점이 되어 보간이 흔들림을 먹는다.
        cam.shakeOffset = ShakeOffset(CurrentShake(),
            glm::length(cam.target - cam.pos))
            + KickOffset(cam.pos, cam.target);

        cam.wallSide = 0.0f;    // 연출이 끝났으니 다음 벽꽂기는 좌우를 새로 고른다
        return;
    }

    // ---------- 필살기 연출 ----------
    const glm::vec3 victimHead = RobotHeadPos(victimParts);

    const bool stomping = (player.special == SpecialKind::Stomp);
    const bool wallSlam = (player.special == SpecialKind::WallSlam);
    const glm::vec3 attackerHead = RobotHeadPos(playerParts);
    const glm::vec3 stompFoot = RobotFootPos(playerParts, false);   // 밟는 발 = 오른발
    // 밟히는 자리 = 상대 몸통 중심. Combat 의 몸통 히트박스와 같은 점이다.
    const glm::vec3 stompChest = glm::vec3(victimParts.torso[3]);

    // 밟기는 "1인칭" 자리에도 눈 대신 넓은 옆 구도를 쓴다 (눈에서는 자기 가슴만 보인다)
    glm::vec3 firstPos, firstTarget;
    float firstFov = firstPersonFov;
    if (stomping)
        StompShot(player, stompChest, stompFoot, t, true, firstPos, firstTarget, firstFov);
    else if (wallSlam)
        WallSlamShot(player, victimHead, attackerHead, t, true, cam.wallSide, firstPos, firstTarget, firstFov);
    else
        FirstPersonShot(playerParts, victimHead, firstPos, firstTarget);

    // 밟기는 피사체가 "얼굴" 이 아니라 "내리찍는 발과 맞는 지점" 이라 구도를 따로 잡는다.
    glm::vec3 facePos, faceTarget;
    float faceFov = impactFov;
    if (stomping)
        StompShot(player, stompChest, stompFoot, t, false, facePos, faceTarget, faceFov);
    else if (wallSlam)
        WallSlamShot(player, victimHead, attackerHead, t, false, cam.wallSide, facePos, faceTarget, faceFov);
    else
        VictimFaceShot(victim, victimHead, t, facePos, faceTarget);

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

    // 세 시점의 가중 평균이 이번 프레임의 "목표" 다.
    const glm::vec3 wantPos = followPos * wFollow + firstPos * wFirst + facePos * wFace;
    const glm::vec3 wantTarget = followTarget * wFollow + firstTarget * wFirst + faceTarget * wFace;

    // 시야각도 같이 섞는다. 타격 직후 확 좁혀서 얼굴에 집중시킨다.
    const float wantFov = 45.0f * wFollow
        + firstFov * wFirst
        + faceFov * wFace;

    // 목표를 그대로 쓰지 않고 "약하게" 따라가게 둔다.
    //
    // 예전에는 보간을 아예 쓰지 않았다 — 램프가 이미 부드럽다는 이유였다.
    // 그런데 램프가 부드러운 것은 t 에 대해서고, t 는 프레임 시간만큼 올라간다.
    // 그래서 프레임 간격이 흔들리면(창 끌기, dt 상한 0.05, 히트스톱) 그 흔들림이
    // 카메라 위치에 그대로 나타난다. 실측에서 프레임 하나가 50ms 로 늘어난 구간에
    // 카메라가 한 프레임에 1.46 이나 이동했다.
    //
    // lambda 30 이면 지연이 1/30 초 ≈ 2프레임뿐이라 타격 타이밍에는 영향이 없고,
    // 한 프레임짜리 튐은 걸러진다. (lambda 를 6~12 처럼 낮게 잡으면 CLAUDE.md 에
    // 적어 둔 대로 연출이 한 박자 늦게 따라와 타격 순간이 어긋난다.)
    if (cam.snapNext)
    {
        cam.pos = wantPos;
        cam.target = wantTarget;
        cam.fovDeg = wantFov;
    }
    else
    {
        cam.pos += (wantPos - cam.pos) * SmoothFactor(cam.specialPosLambda, camDt);
        cam.target += (wantTarget - cam.target) * SmoothFactor(cam.specialTargetLambda, camDt);
        cam.fovDeg += (wantFov - cam.fovDeg) * SmoothFactor(cam.fovLambda, camDt);
    }

    cam.shakeOffset = ShakeOffset(CurrentShake(), glm::length(cam.target - cam.pos))
        + KickOffset(cam.pos, cam.target);

    ClampCameraInsideRoom(cam.pos, 0.15f);

    // 연출이 끝나는 순간 3인칭으로 이어지도록, 마지막엔 추적 시점과 같아져 있다
    cam.snapNext = false;
}

void ApplyCamera(const Camera& cam, int fbWidth, int fbHeight)
{
    // 흔들림은 보간된 결과 위에 "그릴 때만" 얹는다.
    // cam.pos 자체에 더하면 다음 프레임 보간의 출발점이 흔들린 위치가 되어,
    // 보간이 흔들림을 먹고 저주파로 번진다.
    const glm::vec3 eye = cam.pos + cam.shakeOffset;
    const glm::vec3 at = cam.target + cam.shakeOffset * 0.25f;

    const glm::mat4 view = glm::lookAt(eye, at, cam.up);

    const float aspect = (fbHeight > 0)
        ? static_cast<float>(fbWidth) / static_cast<float>(fbHeight)
        : 1.0f;
    const glm::mat4 proj = glm::perspective(glm::radians(cam.fovDeg), aspect, 0.1f, 100.0f);

    SetCameraUniforms(view, proj, eye);
}
