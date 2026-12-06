// ============================================================
//  DragonGame  -  카메라 연출형 필살기 격투 게임
//  팀 프로젝트 20팀 : 선홍재(카메라 연출/충돌), 안세현(로봇 모션/충돌)
//
//  main.cpp 는 초기화와 메인 루프만 담당한다.
//  실제 내용은 Robot / Camera / Stage / Renderer 로 나뉘어 있다.
// ============================================================

#include "Common.h"
#include "Renderer.h"
#include "Input.h"
#include "Robot.h"
#include "Camera.h"
#include "Stage.h"
#include "Combat.h"
#include "Special.h"
#include "Sound.h"
#include "Impact.h"
#include "Hud.h"
#include "Screenshot.h"

#include <iostream>
#include <cmath>

#define WIDTH  1600
#define HEIGHT 1200

namespace
{
    int fbWidth{ WIDTH };
    int fbHeight{ HEIGHT };

    Robot      player;
    RobotParts playerParts;     // 매 프레임 한 번만 계산해서 카메라와 그리기가 함께 쓴다

    // ---- 난투 : 적이 여럿이다 ----
    //
    // 제안서의 "연습 상대 1체" 를 여럿으로 늘렸다. **행동 트리는 여전히 없다.**
    // 각자 하는 일은 세 가지뿐이다 — 플레이어와 간격을 맞추고, 옆으로 돌고,
    // 차례가 오면 큰 휘두르기를 낸다. 그런데 여럿이 **서로 다른 위상**으로
    // 그 셋을 하면, 화면에서는 둘러싸고 들어오는 난투로 읽힌다.
    // 3 체. 5 체로 해 보니 **화면이 혼잡해서** 누가 무엇을 하는지 읽히지 않았다.
    // 셋이면 둘러싸는 모양은 그대로 나오면서 한 명 한 명의 동작이 보인다.
    const int enemyCount = 3;

    // Robot 을 **연속 배열**로 들고 다닌다. HUD 가 Robot* 하나로 전부 받기 때문에,
    // AI 값과 섞어 struct 로 묶으면 그 자리에서 복사본을 만들어야 한다.
    Robot      enemies[enemyCount];
    RobotParts enemyParts[enemyCount];

    // 적 한 명분의 행동 값. 전부 **개체마다 다르게** 준다 — 같으면 다섯이
    // 한 몸처럼 같은 순간에 같은 자리로 움직여 오히려 하나로 보인다.
    struct FoeAI
    {
        float attackCooldown;   // 다음 휘두르기까지 남은 시간
        float attackInterval;   // 휘두르기 간격
        float standoff;         // 플레이어에게서 유지하려는 거리
        float slotAngleDeg;     // **플레이어 정면 기준 각도** (0 = 정면)
        float slotDriftSign;    // 그 각도가 천천히 도는 방향
    };

    FoeAI foeAI[enemyCount];

    // 격파 순간을 한 번만 알리기 위한 기억. 폰트가 없어 화면에 글자를
    // 띄울 수 없으므로 콘솔로 알린다 (HUD 는 바가 비는 것으로 보여 준다).
    bool foeWasAlive[enemyCount];

    // 아무 적이나 하나가 휘두르면 그 다음 휘두르기까지 비워 두는 시간.
    // 개체별 간격만으로는 우연히 겹쳐서 "두 명이 동시에" 가 자주 나온다.
    float enemyAttackGate = 0.0f;

    // 필살기 / 카메라 / HUD 가 보는 "지금 상대" 하나.
    // **연출 중에는 절대 바뀌지 않는다** - 바뀌면 카메라가 다른 적으로 튄다.
    int targetIndex = 0;

    Camera     camera;

    double prevFrame{ 0.0 };

    // --shot <파일> 로 실행하면 몇 프레임 뒤 자동으로 저장하고 종료한다.
    // (렌더링 결과를 확인하거나, 보고서용 캡처를 뽑을 때)
    std::string autoShotPath;
    int         autoShotCountdown{ -1 };

    // 처음에 서로 마주 보고 서는 거리 (제안서: "플레이어와 적이 마주 선 상태로 시작")
    const float startGap = 2.2f;
    const float enemyTurnSpeedDeg = 90.0f;   // 적이 플레이어를 향해 돌아서는 속도

    bool showHitboxes = false;               // F1 토글

    // 적은 행동 트리 없이, 사거리 안에 들어오면 일정 간격으로 공격만 한다.
    // 제안서의 "조건부 상황" - 플레이어가 회피(조건 4)를 시험할 상대가 필요하다.
    const float enemyAttackRange = 2.4f;     // 큰 휘두르기는 파고들며 치므로 조금 넓다

    const float enemySpeedScale = 0.62f;     // 플레이어(4.0/s)보다 느리게 걷는다

    // ---- 적이 서는 자리 : 플레이어를 둘러싼 "슬롯" ----
    //
    // 전부 플레이어 쪽으로 곧장 걸어오게 두면 **한 덩어리로 뭉쳐** 카메라를
    // 파묻어 버린다(실제로 그랬다). 그래서 각자 **자기 각도**를 들고 그 자리로
    // 간다. 각도는 천천히 돌아서 가만히 선 대형처럼 보이지 않는다.
    //
    // 정면 기준 ±125도까지만 쓴다. **플레이어 바로 뒤는 비워 둔다** —
    // 거기는 3인칭 카메라가 있는 자리라, 적이 들어오면 화면을 가린다.
    // 적이 셋이면 슬롯이 ±spread 와 0 세 자리다. 125 로 두면 양쪽 둘이
    // 거의 옆구리까지 가서 화면에 한 명만 남는다. 100 이 셋이 다 보이는 각이다.
    const float slotSpreadDeg = 100.0f;
    const float slotDriftDegPerSec = 16.0f;

    // 동시에 휘두를 수 있는 수. **한 명**이다. 둘만 돼도 피할 방법이 없고,
    // 화면에서도 무슨 일이 일어나는지 읽히지 않는다.
    // 격투/난투 게임이 흔히 쓰는 "공격권" 방식이다.
    const int   maxSimultaneousAttackers = 1;
    const float enemyAttackGap = 1.10f;      // 누가 휘두른 뒤 전체가 쉬는 시간

    // 필살기 연출 중, **연출에 끼지 않은 적들이 물러나는 거리.**
    // 그냥 두면 1인칭 구간에서 구경꾼의 몸통이 화면을 덮는다.
    // 한 프레임에 밀어내면 순간이동이므로, 평소보다 빠르게 **걸어서** 물러난다.
    const float specialClearance = 2.90f;

    SpecialKind specialReady = SpecialKind::None;

    // 잡기/필살기 중에는 이동·밀어내기·추적회전을 멈춘다.
    // 연출이 두 로봇의 위치를 직접 정하기 때문에, 그대로 두면 서로 싸운다.
    bool IsScripted(const Robot& r)
    {
        return r.state == RobotActionState::Grab
            || r.state == RobotActionState::Grabbed
            || r.state == RobotActionState::Ultimate
            || r.state == RobotActionState::Suffer
            // 잡은 채로 때리는 동안에도 위치는 연출이 정한다.
            // 여기서 빠지면 ResolveBodyOverlap 이 붙든 상대를 밀어내 버린다.
            || (r.state == RobotActionState::Attack && r.attackFromGrab);
    }

    void FramebufferSizeCallback(GLFWwindow* /*window*/, int width, int height)
    {
        fbWidth = width;
        fbHeight = height;
        glViewport(0, 0, width, height);
    }

    // 연출(잡기/필살기) 중에 다른 적이 플레이어 자리로 걸어 들어오면 몸이 겹친다.
    // 그렇다고 ResolveBodyOverlap 을 쓰면 **플레이어까지 밀려** 연출이 정한 위치가
    // 흐트러진다. 그래서 이때는 **적만 한 방향으로** 비켜 세운다.
    void PushFoeAside(Robot& foe, const glm::vec3& at)
    {
        glm::vec3 d = foe.pos - at;
        d.y = 0.0f;

        const float minDist = RobotSpec::bodyRadius * 2.0f;
        const float dist = std::sqrt(d.x * d.x + d.z * d.z);
        if (dist >= minDist) return;

        const glm::vec3 dir = (dist > 1e-4f) ? (d / dist) : glm::vec3(1.0f, 0.0f, 0.0f);
        foe.pos = at + dir * minDist;
        ClampInsideRoom(foe.pos, RobotSpec::bodyRadius);
    }

    void ResetAll()
    {
        // 플레이어는 -z 쪽에서 +z 를 본다
        ResetRobot(player, glm::vec3(0.0f, 0.0f, -startGap), 0.0f);

        // 적은 플레이어 정면을 중심으로 **부채꼴**로 흩어 세운다.
        // 한 줄로 세우면 뒤쪽이 앞쪽에 가려 "여럿" 으로 보이지 않는다.
        // 반지름을 번갈아 다르게 줘서 앞뒤로도 어긋나게 한다.
        for (int i = 0; i < enemyCount; ++i)
        {
            const float u = (enemyCount > 1)
                ? static_cast<float>(i) / static_cast<float>(enemyCount - 1)
                : 0.5f;

            const float angle = glm::radians(glm::mix(-52.0f, 52.0f, u));
            const float radius = 3.4f + ((i % 2 != 0) ? 1.4f : 0.0f);

            const glm::vec3 pos = player.pos
                + glm::vec3(std::sin(angle), 0.0f, std::cos(angle)) * radius;

            // 플레이어를 보도록 (부채꼴 각 + 180도)
            ResetRobot(enemies[i], pos, glm::degrees(angle) + 180.0f);

            // **적은 쓰러지면 그대로다.** 다시 붙으려면 P 로 리셋한다.
            // (플레이어는 기본값 true — 연습장이라 혼자 남아도 움직일 수 있어야 한다)
            enemies[i].revivesOnDown = false;

            foeAI[i].attackCooldown = 1.3f + 0.7f * static_cast<float>(i);
            foeAI[i].attackInterval = 2.2f + 0.45f * static_cast<float>(i);

            // 거리도 개체마다 다르게 — 같으면 정확히 원 위에 늘어서서
            // 싸우는 게 아니라 둘러싸고 구경하는 그림이 된다.
            foeAI[i].standoff = 2.00f + 0.55f * static_cast<float>(i % 3);

            foeAI[i].slotAngleDeg = glm::mix(-slotSpreadDeg, slotSpreadDeg, u);
            foeAI[i].slotDriftSign = (i % 2 != 0) ? 1.0f : -1.0f;

            foeWasAlive[i] = true;
        }

        enemyAttackGate = 0.0f;
        targetIndex = 0;
        ResetCamera(camera);
        ClearImpact();
    }

    // 지금 상대를 고른다. **연출 중에는 바꾸지 않는다.**
    int PickTarget()
    {
        if (IsScripted(player)) return targetIndex;

        // 잡혀 있거나 필살기를 맞는 중인 적이 있으면 그쪽이 당연히 상대다
        for (int i = 0; i < enemyCount; ++i)
            if (IsScripted(enemies[i])) return i;

        // 그 외에는 가장 가까운 적. 다만 **정면에 가까운 쪽을 우선**한다 —
        // 거리만 보면 등 뒤에 붙은 적이 상대가 되어, 보고 있지도 않은 쪽으로
        // 필살기가 나가고 카메라가 돌아간다.
        const glm::vec3 fwd = RobotForward(player);

        int   best = targetIndex;
        float bestScore = 1e9f;

        for (int i = 0; i < enemyCount; ++i)
        {
            // 쓰러진 적은 고르지 않는다. 전부 쓰러졌으면 아래에서
            // 지금 값을 그대로 돌려줘 HUD 가 마지막 상대를 계속 보여 준다.
            if (enemies[i].IsDefeated()) continue;

            glm::vec3 d = enemies[i].pos - player.pos;
            d.y = 0.0f;

            const float dist = std::sqrt(d.x * d.x + d.z * d.z);
            if (dist < 1e-4f) return i;

            const float facing = glm::dot(d / dist, fwd);   // +1 이면 정면
            const float score = dist - facing * 1.2f;

            if (score < bestScore)
            {
                bestScore = score;
                best = i;
            }
        }

        return best;
    }

    void Update(const InputState& input, float dt)
    {
        // 입력보다 **먼저** 고른다. K(잡기/필살기)가 이번 프레임에 누구를
        // 상대로 나갈지가 여기서 정해진다.
        targetIndex = PickTarget();

        if (input.resetPressed)
        {
            ResetAll();
        }
        else
        {
            //  [추가] 펀치(J), 킥(L), 회피(Left Shift) 입력 연결
            if (input.punchPressed) StartRobotPunch(player);

            // I : 큰 휘두르기. 적이 쓰는 것과 **같은 기술**이다.
            // 낸 직후(0.18초 안)에 K 를 누르면 연타 필살기로 이어진다.
            if (input.heavySwingPressed) StartRobotHeavySwing(player);
            // L : 셋 중 하나로 갈린다 (위에서부터 우선)
            //   1. 상대가 쓰러져 있고 가까우면  -> 다운 추격타
            //   2. 약공격(J) 3타 직후면          -> 피니쉬 블로우 (용과 같이식 마무리)
            //   3. 그 외                          -> 평소 킥 콤보
            if (input.kickPressed &&
                !TryGroundKick(player, enemies[targetIndex]) &&
                !TryFinishBlow(player))
                StartRobotKick(player);
            if (input.dodgePressed)
            {
                const RobotActionState before = player.state;
                StartRobotDodge(player, input.move);

                if (player.state == RobotActionState::Dodge && before != RobotActionState::Dodge)
                {
                    PlayGameSound(SoundId::Whoosh);
                    RequestImpact(0.0f, 0.14f);   // 멈추지는 않고 카메라만 살짝 흔든다
                }
            }

            // K : 조건이 맞으면 필살기, 아니면 잡기를 시도한다
            if (input.specialPressed)
            {
                const SpecialKind started = TrySpecialOrGrab(player, enemies[targetIndex]);
                if (started != SpecialKind::None)
                    std::cout << "필살기 발동 : " << SpecialName(started) << std::endl;
                else if (IsRobotGrabbing(player))
                    std::cout << "잡기 성공 (K 를 다시 누르면 필살기)" << std::endl;
            }
            
            // 회피가 성공 으로 인정된 순간을 알려 준다.
            // 조건 4(팔 꺾기)가 열렸는지 눈으로 확인할 방법이 HUD 색 띠뿐이라,
            // 연습할 때 이 줄이 가장 확실한 신호가 된다.
            {
                static bool prevDodgeOk = false;
                if (player.dodgeSucceeded && !prevDodgeOk)
                    std::cout << "회피 성공! (K 로 팔 꺾기)" << std::endl;
                prevDodgeOk = player.dodgeSucceeded;
            }
            UpdateRobotMotion(player, input.move, input.turn, input.jumpPressed, dt);

            // ---- 적 AI (행동 트리 없음) ----
            //
            // 지금 몇 명이 공격 중인지 먼저 센다. 공격권이 남아 있을 때만
            // 새로 휘두를 수 있다.
            int attackers = 0;
            for (int i = 0; i < enemyCount; ++i)
                if (enemies[i].state == RobotActionState::Attack) ++attackers;

            enemyAttackGate = glm::max(0.0f, enemyAttackGate - dt);

            for (int i = 0; i < enemyCount; ++i)
            {
                Robot& foe = enemies[i];
                FoeAI& ai = foeAI[i];

                glm::vec2 move(0.0f);

                // 연출 중에는 위치를 연출이 정한다. 입력을 0 으로 줘서
                // 중력과 스윙 감쇠만 돌린다.
                // 연출에 **직접 참여하는** 적(잡힌 / 당하는 쪽)만 멈춘다.
                // 나머지는 평소처럼 걷되, 물러나서 지켜본다 - 멈춰 세우면
                // 다섯이 얼어붙은 채 연출만 도는 이상한 그림이 된다.
                const bool cinematic = IsScripted(player);

                if (!IsScripted(foe) && !foe.IsDefeated())
                {
                    FaceTowards(foe, player.pos, enemyTurnSpeedDeg, dt);

                    // 1) 자기 슬롯이 천천히 돈다. 끝에 닿으면 방향을 되돌린다
                    //    (한 바퀴 돌게 두면 플레이어 바로 뒤를 지나간다).
                    ai.slotAngleDeg += ai.slotDriftSign * slotDriftDegPerSec * dt;
                    if (ai.slotAngleDeg > slotSpreadDeg)
                    {
                        ai.slotAngleDeg = slotSpreadDeg;
                        ai.slotDriftSign = -1.0f;
                    }
                    else if (ai.slotAngleDeg < -slotSpreadDeg)
                    {
                        ai.slotAngleDeg = -slotSpreadDeg;
                        ai.slotDriftSign = 1.0f;
                    }

                    glm::vec3 gap = player.pos - foe.pos;
                    gap.y = 0.0f;
                    const float dist = std::sqrt(gap.x * gap.x + gap.z * gap.z);

                    // 2) 슬롯 자리 = 플레이어 정면을 slotAngleDeg 만큼 돌린 방향으로
                    //    반지름만큼 떨어진 점. 그 점을 향해 걷는다.
                    //
                    // ⚠️ 반지름은 standoff 와 **지금 거리 중 작은 쪽**이다.
                    //    standoff 를 그대로 쓰면, 플레이어가 다가갈 때마다 적이
                    //    그만큼 물러나 **영영 때릴 수 없다**(처음에 실제로 그랬다 —
                    //    적의 휘두르기는 파고들며 2.4 까지 닿는데 플레이어의 펀치는
                    //    1.4 라, 일방적으로 맞기만 하는 상대가 된다).
                    //    가까울 때는 반지름을 지금 거리로 고정해 **옆으로만** 돈다.
                    // 연출 중에는 **밖으로** 물러난다 (min 을 쓰지 않는다)
                    const float radius = cinematic
                        ? glm::max(ai.standoff, specialClearance)
                        : glm::min(ai.standoff, dist);

                    const float a = glm::radians(player.yawDeg + ai.slotAngleDeg);
                    const glm::vec3 want = player.pos
                        + glm::vec3(std::sin(a), 0.0f, std::cos(a)) * radius;

                    glm::vec3 to = want - foe.pos;
                    to.y = 0.0f;

                    const float need = std::sqrt(to.x * to.x + to.z * to.z);

                    if (need > 0.22f)
                    {
                        // 적은 플레이어를 보고 있으므로, 목표 방향을 **자기 기준**
                        // 앞/옆 성분으로 나누면 다가가기와 옆걸음이 저절로 섞인다.
                        const glm::vec3 dir = to / need;
                        const glm::vec3 ffwd = RobotForward(foe);
                        const glm::vec3 fright{ -std::cos(glm::radians(foe.yawDeg)), 0.0f,
                                                 std::sin(glm::radians(foe.yawDeg)) };

                        // 거의 다 왔으면 속도를 줄인다 (슬롯 위에서 떨지 않게)
                        // 연출 중에는 빨리 비켜야 한다 - 1인칭 전환이 0.4초 뒤다
                        const float scale = cinematic ? 1.0f : enemySpeedScale;
                        const float speed = glm::min(1.0f, need / 1.1f) * scale;
                        move = glm::vec2(glm::dot(dir, fright), glm::dot(dir, ffwd)) * speed;
                    }

                    // 3) 차례가 오면 큰 휘두르기.
                    //    예고가 0.5초인 기술이라 플레이어가 보고 피할 수 있다.
                    ai.attackCooldown -= dt;

                    if (!cinematic
                        && foe.IsAlive() && player.IsAlive()
                        && ai.attackCooldown <= 0.0f
                        && enemyAttackGate <= 0.0f
                        && attackers < maxSimultaneousAttackers
                        && dist < enemyAttackRange)
                    {
                        StartRobotHeavySwing(foe);

                        // 못 나갔으면(공중/다른 상태) 공격권을 쓰지 않는다
                        if (foe.state == RobotActionState::Attack)
                        {
                            ai.attackCooldown = ai.attackInterval;
                            enemyAttackGate = enemyAttackGap;
                            ++attackers;
                        }
                    }
                }

                UpdateRobotMotion(foe, move, 0.0f, false, dt);
            }

            // ---- 몸통 밀어내기 ----
            // **적끼리도 민다.** 안 그러면 다섯이 한 점에 겹쳐 한 명처럼 보인다.
            // 쓰러진 적은 빼 준다. 바닥에 누운 몸이 **기둥처럼 막으면** 안 된다.
            for (int i = 0; i < enemyCount; ++i)
                for (int j = i + 1; j < enemyCount; ++j)
                    if (!IsScripted(enemies[i]) && !IsScripted(enemies[j])
                        && !enemies[i].IsDefeated() && !enemies[j].IsDefeated())
                        ResolveBodyOverlap(enemies[i], enemies[j]);

            for (int i = 0; i < enemyCount; ++i)
            {
                if (IsScripted(enemies[i]) || enemies[i].IsDefeated()) continue;

                if (IsScripted(player))
                    PushFoeAside(enemies[i], player.pos);
                else
                    ResolveBodyOverlap(player, enemies[i]);
            }

            // 잡기 유지 / 필살기 타격 — 지금 상대 한 명만
            UpdateSpecial(player, enemies[targetIndex], dt);
        }

        // 관절 행렬을 먼저 확정해야 카메라(1인칭 눈 위치)와 그리기, 히트박스가
        // 모두 같은 자세를 본다
        playerParts = ComputeRobotParts(player);
        for (int i = 0; i < enemyCount; ++i)
            enemyParts[i] = ComputeRobotParts(enemies[i]);

        // 벽 충돌. 뿌리만 원으로 막으면 뻗은 팔다리가 벽을 뚫고 나가므로,
        // 방금 확정한 관절 행렬로 파고든 양을 재서 뿌리를 물린다.
        // 밀어냈으면 그 자세로 다시 계산해야 그리기와 판정이 어긋나지 않는다.
        if (ResolveWallCollision(player, playerParts)) playerParts = ComputeRobotParts(player);

        for (int i = 0; i < enemyCount; ++i)
            if (ResolveWallCollision(enemies[i], enemyParts[i]))
                enemyParts[i] = ComputeRobotParts(enemies[i]);

        // 타격 판정 : 주먹/발 구 vs 상대 몸통·머리 구
        // (피격 반응은 다음 프레임 자세부터 반영된다)
        //
        // 플레이어의 한 모션은 attackHitDealt 때문에 **한 명만** 맞힌다.
        // 그래서 검사 순서가 곧 우선순위다 — 지금 상대를 먼저 본다.
        // 그러지 않으면 겨누고 있지도 않은 옆의 적이 먼저 맞는다.
        ResolveAttack(player, playerParts, enemies[targetIndex], enemyParts[targetIndex]);

        for (int i = 0; i < enemyCount; ++i)
            if (i != targetIndex)
                ResolveAttack(player, playerParts, enemies[i], enemyParts[i]);

        // 적은 **플레이어만** 때린다. 서로 때리게 두면 난투가 아니라
        // 자기들끼리 싸우는 그림이 되고, 피해량도 걷잡을 수 없다.
        for (int i = 0; i < enemyCount; ++i)
            ResolveAttack(enemies[i], enemyParts[i], player, playerParts);

        // ---- 격파 알림 ----
        for (int i = 0; i < enemyCount; ++i)
        {
            if (!foeWasAlive[i] || enemies[i].IsAlive()) continue;
            foeWasAlive[i] = false;

            int left = 0;
            for (int j = 0; j < enemyCount; ++j)
                if (enemies[j].IsAlive()) ++left;

            if (left > 0)
                std::cout << "적 " << (i + 1) << " 격파!  남은 적 " << left << std::endl;
            else
                std::cout << "적 전멸!  P 로 다시 시작" << std::endl;
        }

        // 지금 K 를 누르면 무엇이 나가는지 (HUD 표시용)
        specialReady = EvaluateSpecial(player, enemies[targetIndex]);

        UpdateCamera(camera, player, playerParts,
            enemies[targetIndex], enemyParts[targetIndex], dt);
    }

    void Render()
    {
        BeginFrame(glm::vec3(0.08f, 0.08f, 0.10f));

        ApplyCamera(camera, fbWidth, fbHeight);
        SetLightUniforms(StageLightPos(), StageLightColor());

        DrawStage();

        // 1인칭 구간에서는 보통 플레이어 본인을 그리지 않는다.
        // 카메라가 눈 위치에 있어서 자기 팔이 화면을 통째로 가리기 때문이다.
        // 다만 밟기와 벽꽂기는 "1인칭" 자리에도 눈이 아니라 **옆에서 보는 외부 시점**을
        // 쓰므로(Camera.cpp 의 StompShot / WallSlamShot) 자기 몸을 그려야 한다.
        // 밟기는 내려오는 다리가, 벽꽂기는 얼굴을 미는 팔이 연출의 핵심이다.
        // 연타는 **진짜 1인칭(눈)에서도 그린다.** 내 주먹이 번갈아 날아가는 것
        // 자체가 연출이라, 가리면 상대 머리만 흔들리는 화면이 된다.
        // 다만 3인칭에서 눈으로 날아오는 **전환 구간에는 카메라가 내 몸을 통과**하므로
        // 그동안은 가려야 한다. 가중치로 자르면 경계를 손으로 맞춰야 하니
        // "내 머리가 카메라 앞에 있는가" 를 직접 본다 — 눈은 머리 앞면에 있으므로
        // 눈 위치에 붙은 순간에는 머리가 뒤에 남아 저절로 음수가 된다.
        bool hideSelf = camera.firstPersonWeight >= 0.75f
            && player.special != SpecialKind::Stomp
            && player.special != SpecialKind::WallSlam;

        if (player.special == SpecialKind::Flurry)
        {
            const glm::vec3 view = camera.target - camera.pos;
            const float len = glm::length(view);
            hideSelf = (len > 1e-4f)
                && glm::dot(RobotHeadPos(playerParts) - camera.pos, view / len) > -0.10f;
        }

        if (!hideSelf)
            DrawRobot(playerParts, PlayerPalette());

        // 적은 개체마다 강조색이 다르다. 전부 같은 색이면 난투에서
        // 누구를 때리고 있는지 화면으로 알 수 없다.
        for (int i = 0; i < enemyCount; ++i)
            DrawRobot(enemyParts[i], EnemyPalette(i));

        if (showHitboxes)
        {
            DrawHitboxDebug(player, playerParts);
            for (int i = 0; i < enemyCount; ++i)
                DrawHitboxDebug(enemies[i], enemyParts[i]);
        }

        // UI 는 3D 를 다 그린 뒤에 (깊이 테스트를 끄고 맨 위에 올린다)
        DrawHud(player, enemies, enemyCount, targetIndex,
            specialReady, fbWidth, fbHeight);
    }

    void PrintControls()
    {
        std::cout <<
            "---------------- 조작법 ----------------\n"
            "  W / A / S / D   : 이동 (전진/좌/후진/우)\n"
            "  J / L           : 펀치 (3단 콤보) / 킥 (2단 콤보)\n"
            "  Left Shift / C  : 스웨이 (방향키와 함께 누르면 그 방향으로)\n"
            "  <- / ->         : 방향 회전\n"
            "  Space           : 점프\n"
            "  K               : 잡기 / 필살기 (조건이 맞으면 발동)\n"
            "                    잡은 뒤 J / L 로 때리거나 K 로 필살기\n"
            "  F1              : 히트박스 표시 토글\n"
            "  F12             : 스크린샷 (shot_0001.bmp ...)\n"
            "  P               : 초기 상태로 리셋 (쓰러진 적까지 다시 세운다)\n"
            "  Q / ESC         : 종료\n"
            "----------------------------------------\n";
    }
}

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::string(argv[i]) == "--shot" && i + 1 < argc)
        {
            autoShotPath = argv[i + 1];
            autoShotCountdown = 30;     // 카메라 보간이 자리를 잡을 만큼 기다린다
            ++i;
        }
    }

    if (!glfwInit())
    {
        std::cerr << "GLFW 초기화 실패!" << std::endl;
        return -1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(WIDTH, HEIGHT, "DragonGame", nullptr, nullptr);
    if (!window)
    {
        std::cerr << "윈도우 생성 실패!" << std::endl;
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);            // 수직동기화 : dt 가 지나치게 작아지는 것을 막는다

    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK)
    {
        std::cerr << "GLEW 초기화 실패!" << std::endl;
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
    glViewport(0, 0, fbWidth, fbHeight);
    glfwSetFramebufferSizeCallback(window, FramebufferSizeCallback);

    // 깊이 테스트 : 가까운 면이 먼 면을 가린다.
    // 면 컬링     : 뒷면(시계 방향으로 보이는 면)은 그리지 않는다. 앞면 = 반시계(CCW).
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    InitSound();

    if (!InitRenderer("VS.glsl", "PS.glsl"))
    {
        std::cerr << "렌더러 초기화 실패!" << std::endl;
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    ResetAll();
    PrintControls();

    prevFrame = glfwGetTime();

    InputState input;

    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();

        const double now = glfwGetTime();
        float dt = static_cast<float>(now - prevFrame);
        prevFrame = now;
        if (dt > 0.05f) dt = 0.05f;     // 창을 끌거나 멈췄다 돌아올 때 튀지 않게

        // 타격 순간의 히트스톱. 여기서부터 dt 는 "게임 시간" 이다.
        // (UpdateImpact 내부 타이머는 실제 시간으로 돈다)
        dt = UpdateImpact(dt);

        PollInput(window, input);
        if (input.quitPressed)
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        if (input.hitboxDebugPressed)
            showHitboxes = !showHitboxes;

        Update(input, dt);
        Render();

        // 스왑 전에 백버퍼를 읽어야 이번 프레임 화면이 그대로 저장된다
        if (input.screenshotPressed)
        {
            std::string saved;
            if (SaveScreenshotAuto(fbWidth, fbHeight, saved))
                std::cout << "스크린샷 저장: " << saved << std::endl;
        }

        if (autoShotCountdown > 0)
        {
            --autoShotCountdown;
            if (autoShotCountdown == 0)
            {
                SaveScreenshotBMP(autoShotPath, fbWidth, fbHeight);
                std::cout << "스크린샷 저장: " << autoShotPath << std::endl;
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
        }

        glfwSwapBuffers(window);
    }

    ShutdownRenderer();
    ShutdownSound();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
