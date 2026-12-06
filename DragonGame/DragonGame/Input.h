#pragma once

#include "Common.h"

// ============================================================
//  Input.h  -  키 입력 폴링
//
//  이동처럼 "누르고 있는 동안 계속" 동작해야 하는 입력은 매 프레임 상태를 읽는다.
//  (glfwSetCharCallback 같은 이벤트 방식은 OS 의 키 반복에 의존해서
//   첫 입력 후 잠깐 끊기고, 두 키를 동시에 누르는 대각선 이동도 안 된다)
//
//  점프/필살기/리셋처럼 한 번만 반응해야 하는 입력은
//  "이번 프레임에 새로 눌렸는가"(엣지)로 따로 구분한다.
// ============================================================

struct InputState
{
    glm::vec2 move{ 0.0f };     // x : 좌(-1) / 우(+1),  y : 뒤(-1) / 앞(+1)
    float     turn{ 0.0f };     // 좌(-1) / 우(+1) 회전

    bool jumpPressed{ false };      // Space
    bool punchPressed{ false };     // J : 3단 펀치 콤보
    bool kickPressed{ false };      // L : 2단 킥 콤보
    bool dodgePressed{ false };     // Left Shift 또는 C : 스웨이(회피)
    bool specialPressed{ false };   // K   (필살기 - 아직 비어 있음)
    bool heavySwingPressed{ false };// I : 큰 휘두르기 (예고가 큰 한 방)
    bool resetPressed{ false };     // P : 초기 상태로 되돌리기
    bool quitPressed{ false };      // Q / ESC

    bool screenshotPressed{ false };         // F12 : 화면을 BMP 로 저장
    bool hitboxDebugPressed{ false };        // F1  : 히트박스 표시 토글
};

void PollInput(GLFWwindow* window, InputState& out);
