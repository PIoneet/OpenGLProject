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
    RobotParts playerParts;
    Robot      enemy;
    RobotParts enemyParts;

    Camera     camera;

    double prevFrame{ 0.0 };

    std::string autoShotPath;
    int         autoShotCountdown{ -1 };

    const float startGap = 2.2f;
    const float enemyTurnSpeedDeg = 90.0f;

    bool showHitboxes = false;

    float enemyAttackCooldown = 2.0f;
    const float enemyAttackRange = 2.4f;
    const float enemyAttackInterval = 2.2f;

    SpecialKind specialReady = SpecialKind::None;

    bool IsScripted(const Robot& r)
    {
        return r.state == RobotActionState::Grab
            || r.state == RobotActionState::Grabbed
            || r.state == RobotActionState::Ultimate
            || r.state == RobotActionState::Suffer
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
            const bool wasDodging = (player.state == RobotActionState::Dodge);

            // 펀치(J), 킥(L) 입력 연결
            if (input.punchPressed) StartRobotPunch(player);
            // L : 우선순위
            //   1. 상대가 쓰러져 있고 가까우면 -> 다운 추격타
            //   2. 약공격(J) 3타 직후면         -> 피니쉬 블로우 (앞차기)
            //   3. 그 외                        -> 평소 킥 콤보 / J 1~2타 중 해머 슬램 / 스웨이 중 드롭킥
            if (input.kickPressed &&
                !TryGroundKick(player, enemy) &&
                !TryFinishBlow(player))
                StartRobotKick(player);

            // 스웨이 도중 숄더 태클 / 점핑 드롭킥 파생 시 돌진 효과음과 카메라 진동
            if (wasDodging && player.state == RobotActionState::Attack)
            {
                PlayGameSound(SoundId::Whoosh);
                RequestImpact(0.0f, 0.16f);
            }

            if (input.dodgePressed)
            {
                const RobotActionState before = player.state;
                StartRobotDodge(player, input.move);

                if (player.state == RobotActionState::Dodge && before != RobotActionState::Dodge)
                {
                    PlayGameSound(SoundId::Whoosh);
                    RequestImpact(0.0f, 0.14f);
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

            {
                static bool prevDodgeOk = false;
                if (player.dodgeSucceeded && !prevDodgeOk)
                    std::cout << "회피 성공! (K 로 팔 꺾기)" << std::endl;
                prevDodgeOk = player.dodgeSucceeded;
            }

            UpdateRobotMotion(player, input.move, input.turn, input.jumpPressed, dt);
            UpdateRobotMotion(enemy, glm::vec2(0.0f), 0.0f, false, dt);

            if (!IsScripted(enemy) && !IsScripted(player))
            {
                FaceTowards(enemy, player.pos, enemyTurnSpeedDeg, dt);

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

                ResolveBodyOverlap(player, enemy);
            }

            UpdateSpecial(player, enemy, dt);
        }

        playerParts = ComputeRobotParts(player);
        enemyParts = ComputeRobotParts(enemy);

        ResolveAttack(player, playerParts, enemy, enemyParts);
        ResolveAttack(enemy, enemyParts, player, playerParts);

        specialReady = EvaluateSpecial(player, enemy);

        UpdateCamera(camera, player, playerParts, enemy, enemyParts, dt);
    }

    void Render()
    {
        BeginFrame(glm::vec3(0.08f, 0.08f, 0.10f));

        ApplyCamera(camera, fbWidth, fbHeight);
        SetLightUniforms(StageLightPos(), StageLightColor());

        DrawStage();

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

        DrawHud(player, enemy, specialReady, fbWidth, fbHeight);
    }

    void PrintControls()
    {
        std::cout <<
            "---------------- 조작법 ----------------\n"
            "  W / A / S / D   : 이동 (전진/좌/후진/우)\n"
            "  J / L           : 펀치 (4단 콤보) / 킥 (3단 콤보)\n"
            "  J 1~2타 중 L    : 도약 양손 해머 슬램\n"
            "  J 3타 뒤 L      : 피니쉬 블로우 (마무리 앞차기)\n"
            "  Left Shift / C  : 스웨이 (방향키와 함께 누르면 그 방향으로)\n"
            "  스웨이 중 J / L : 숄더 태클 / 점핑 드롭킥\n"
            "  <- / ->         : 방향 회전\n"
            "  Space           : 점프\n"
            "  K               : 잡기 / 필살기 (조건이 맞으면 발동)\n"
            "                    잡은 뒤 이동 가능, J / L 로 때리거나 K 로 필살기\n"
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
            autoShotCountdown = 30;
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
    glfwSwapInterval(1);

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
        if (dt > 0.05f) dt = 0.05f;

        dt = UpdateImpact(dt);

        PollInput(window, input);
        if (input.quitPressed)
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        if (input.hitboxDebugPressed)
            showHitboxes = !showHitboxes;

        Update(input, dt);
        Render();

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