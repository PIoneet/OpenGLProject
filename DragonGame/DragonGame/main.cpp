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

#define WIDTH  1600
#define HEIGHT 1200

namespace
{
    int fbWidth{ WIDTH };
    int fbHeight{ HEIGHT };

    Robot      player;
    RobotParts playerParts;     // 매 프레임 한 번만 계산해서 카메라와 그리기가 함께 쓴다
    Robot      enemy;
    RobotParts enemyParts;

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
    float enemyAttackCooldown = 2.0f;
    const float enemyAttackRange = 2.4f;     // 큰 휘두르기는 파고들며 치므로 조금 넓다
    const float enemyAttackInterval = 2.2f;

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

    void ResetAll()
    {
        // 플레이어는 -z 쪽에서 +z 를 보고, 적은 +z 쪽에서 -z 를 보며 마주 선다
        ResetRobot(player, glm::vec3(0.0f, 0.0f, -startGap), 0.0f);
        ResetRobot(enemy, glm::vec3(0.0f, 0.0f, startGap), 180.0f);
        ResetCamera(camera);
        ClearImpact();
    }

    void Update(const InputState& input, float dt)
    {
        if (input.resetPressed)
        {
            ResetAll();
        }
        else
        {
            //  [추가] 펀치(J), 킥(L), 회피(Left Shift) 입력 연결
            if (input.punchPressed) StartRobotPunch(player);
            // L : 셋 중 하나로 갈린다 (위에서부터 우선)
            //   1. 상대가 쓰러져 있고 가까우면  -> 다운 추격타
            //   2. 약공격(J) 3타 직후면          -> 피니쉬 블로우 (용과 같이식 마무리)
            //   3. 그 외                          -> 평소 킥 콤보
            if (input.kickPressed &&
                !TryGroundKick(player, enemy) &&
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
                const SpecialKind started = TrySpecialOrGrab(player, enemy);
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

            // 적은 제자리에 서서 플레이어를 바라본다. (행동 트리 없음 - 제안서대로)
            // 입력을 0 으로 줘서 중력과 스윙 감쇠만 돌린다.
            UpdateRobotMotion(enemy, glm::vec2(0.0f), 0.0f, false, dt);
            if (!IsScripted(enemy) && !IsScripted(player))
            {
                FaceTowards(enemy, player.pos, enemyTurnSpeedDeg, dt);

                // 사거리 안이면 일정 간격으로 "큰 휘두르기" 를 낸다.
                // 예전에는 잽(0.30초)이라 때리는 구간이 0.1초뿐이어서
                // 스웨이 타이밍을 맞출 수가 없었고, 조건 4(팔 꺾기)를
                // 확인하기가 거의 불가능했다. 예고가 0.5초인 기술로 바꿨다.
                enemyAttackCooldown -= dt;

                glm::vec3 gap = player.pos - enemy.pos;
                gap.y = 0.0f;

                if (enemy.IsAlive() && player.IsAlive()
                    && enemyAttackCooldown <= 0.0f
                    && glm::dot(gap, gap) < enemyAttackRange * enemyAttackRange)
                {
                    StartRobotHeavySwing(enemy);
                    enemyAttackCooldown = enemyAttackInterval;
                }

                // 몸통끼리 겹치면 서로 반씩 밀어낸다 (서로를 통과해 지나가지 않게)
                ResolveBodyOverlap(player, enemy);
            }

            // 잡기 유지 / 필살기 타격(피해 + 사운드)
            UpdateSpecial(player, enemy, dt);


        }

        // 관절 행렬을 먼저 확정해야 카메라(1인칭 눈 위치)와 그리기, 히트박스가
        // 모두 같은 자세를 본다
        playerParts = ComputeRobotParts(player);
        enemyParts = ComputeRobotParts(enemy);

        // 타격 판정 : 주먹/발 구 vs 상대 몸통·머리 구
        // (피격 반응은 다음 프레임 자세부터 반영된다)
        ResolveAttack(player, playerParts, enemy, enemyParts);
        ResolveAttack(enemy, enemyParts, player, playerParts);

        // 지금 K 를 누르면 무엇이 나가는지 (HUD 표시용)
        specialReady = EvaluateSpecial(player, enemy);

        UpdateCamera(camera, player, playerParts, enemy, enemyParts, dt);
    }

    void Render()
    {
        BeginFrame(glm::vec3(0.08f, 0.08f, 0.10f));

        ApplyCamera(camera, fbWidth, fbHeight);
        SetLightUniforms(StageLightPos(), StageLightColor());

        DrawStage();

        // 1인칭 구간에서는 보통 플레이어 본인을 그리지 않는다.
        // 카메라가 눈 위치에 있어서 자기 팔이 화면을 통째로 가리기 때문이다.
        // 다만 밟기는 "내 다리가 내려오는 것" 자체가 연출의 핵심이라 예외로 그린다.
        const bool hideSelf = camera.firstPersonWeight >= 0.75f
            && player.special != SpecialKind::Stomp;

        if (!hideSelf)
            DrawRobot(playerParts, PlayerPalette());

        DrawRobot(enemyParts, EnemyPalette());

        if (showHitboxes)
        {
            DrawHitboxDebug(player, playerParts);
            DrawHitboxDebug(enemy, enemyParts);
        }

        // UI 는 3D 를 다 그린 뒤에 (깊이 테스트를 끄고 맨 위에 올린다)
        DrawHud(player, enemy, specialReady, fbWidth, fbHeight);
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
            "  P               : 초기 상태로 리셋\n"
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
