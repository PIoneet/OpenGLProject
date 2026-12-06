#include "Input.h"

namespace
{
    // 직전 프레임에 눌려 있었는지 기억해 두고, "안 눌림 -> 눌림" 인 순간만 true 로 만든다.
    bool gPrevJump{ false };
    bool gPrevPunch{ false };
    bool gPrevKick{ false };
    bool gPrevDodge{ false };
    bool gPrevSpecial{ false };
    bool gPrevHeavy{ false };
    bool gPrevReset{ false };
    bool gPrevShot{ false };
    bool gPrevHitbox{ false };

    bool Down(GLFWwindow* w, int key)
    {
        return glfwGetKey(w, key) == GLFW_PRESS;
    }

    // 눌린 순간 한 번만 true (엣지 검출)
    bool JustPressed(bool now, bool& prev)
    {
        const bool edge = now && !prev;
        prev = now;
        return edge;
    }
}

void PollInput(GLFWwindow* window, InputState& out)
{
    out = InputState{};

    // ---- 이동 (로봇이 바라보는 방향 기준) ----
    if (Down(window, GLFW_KEY_W)) out.move.y += 1.0f;   // 앞
    if (Down(window, GLFW_KEY_S)) out.move.y -= 1.0f;   // 뒤
    if (Down(window, GLFW_KEY_A)) out.move.x -= 1.0f;   // 왼쪽
    if (Down(window, GLFW_KEY_D)) out.move.x += 1.0f;   // 오른쪽

    // 대각선이 직선보다 빠르지 않도록 길이를 1 로 맞춘다
    if (glm::dot(out.move, out.move) > 1.0f)
        out.move = glm::normalize(out.move);

    // ---- 방향 회전 ----
    if (Down(window, GLFW_KEY_LEFT))  out.turn -= 1.0f;
    if (Down(window, GLFW_KEY_RIGHT)) out.turn += 1.0f;

    // ---- 한 번만 반응하는 입력 ----
    out.jumpPressed = JustPressed(Down(window, GLFW_KEY_SPACE), gPrevJump);
    out.punchPressed = JustPressed(Down(window, GLFW_KEY_J), gPrevPunch);
    out.kickPressed = JustPressed(Down(window, GLFW_KEY_L), gPrevKick);
    // Shift 는 수식키라 일부 환경(오버레이, 입력 도구)에서 삼켜진다.
    // 같은 동작을 C 에도 붙여 둔다.
    out.dodgePressed = JustPressed(
        Down(window, GLFW_KEY_LEFT_SHIFT) || Down(window, GLFW_KEY_C), gPrevDodge);
    out.specialPressed = JustPressed(Down(window, GLFW_KEY_K), gPrevSpecial);
    // I : 큰 휘두르기. 예전에 리셋이 쓰던 자리인데, 리셋을 P 로 옮기면서 비었다.
    // K 바로 왼쪽이라 "I 치고 바로 K" 를 한 손으로 굴릴 수 있다 (연타 필살기).
    out.heavySwingPressed = JustPressed(Down(window, GLFW_KEY_I), gPrevHeavy);
    // 리셋은 P. 예전에는 I 였는데 J / K / L 바로 위라 콤보를 치다가
    // 눌리면 아무 경고 없이 판이 통째로 초기화됐다.
    // P 는 이동(WASD)·공격(JKL) 어느 쪽에서도 멀다.
    out.resetPressed = JustPressed(Down(window, GLFW_KEY_P), gPrevReset);

    out.quitPressed = Down(window, GLFW_KEY_Q) || Down(window, GLFW_KEY_ESCAPE);

    out.screenshotPressed = JustPressed(Down(window, GLFW_KEY_F12), gPrevShot);
    out.hitboxDebugPressed = JustPressed(Down(window, GLFW_KEY_F1), gPrevHitbox);
}
