#pragma once

#include "Common.h"

// ============================================================
//  Hud.h  -  화면 고정 UI
//
//  폰트를 아직 쓰지 않으므로, 체력은 격투 게임처럼 좌우 체력 바로 보여 준다.
//  (왼쪽 = 플레이어, 오른쪽 = 적)
// ============================================================

struct Robot;
enum class SpecialKind;

// specialReady 가 None 이 아니면 플레이어 체력 바 아래에 "필살기 준비" 표시가 뜬다.
// 색으로 어떤 조건이 성립했는지 구분한다 (폰트가 없으므로).
void DrawHud(const Robot& player, const Robot& enemy,
    SpecialKind specialReady, int fbWidth, int fbHeight);
