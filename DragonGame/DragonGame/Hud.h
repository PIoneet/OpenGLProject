#pragma once

#include "Common.h"

// ============================================================
//  Hud.h  -  화면 고정 UI
//
//  폰트를 아직 쓰지 않으므로, 체력은 격투 게임처럼 좌우 체력 바로 보여 준다.
//  (왼쪽 = 플레이어, 오른쪽 = 적)
//
//  난투가 되면서 적이 여럿이다. 오른쪽 **큰 바 하나**는 지금 상대(target)이고,
//  그 아래 **작은 바들**이 나머지 적이다. 지금 상대의 작은 바에는 테두리를 둘러
//  어느 것이 큰 바와 같은 적인지 알 수 있게 했다.
// ============================================================

struct Robot;
enum class SpecialKind;

// specialReady 가 None 이 아니면 플레이어 체력 바 아래에 "필살기 준비" 표시가 뜬다.
// 색으로 어떤 조건이 성립했는지 구분한다 (폰트가 없으므로).
//
// enemies / enemyCount : 적 전체. targetIndex 가 지금 상대(큰 바).
void DrawHud(const Robot& player,
    const Robot* enemies, int enemyCount, int targetIndex,
    SpecialKind specialReady, int fbWidth, int fbHeight);
