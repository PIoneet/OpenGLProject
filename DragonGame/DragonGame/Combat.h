#pragma once

#include "Common.h"

// ============================================================
//  Combat.h  -  공격 히트박스 판정 (담당: 선홍재)
//
//  Robot 의 내부 구조는 모른다. Robot.h 가 공개한 것만 본다.
//    - GetActiveAttack  : 지금 때리는 부위의 구 + 피해량
//    - GetBodyHitSpheres: 맞는 쪽의 몸통/머리 구
//    - StartRobotHit    : 피격 반응
//  => 안세현님이 모션을 바꿔도 이 파일은 고칠 필요가 없다.
// ============================================================

struct Robot;
struct RobotParts;

// attacker 가 타격 판정 구간이고 victim 의 몸에 닿았으면 피해를 입히고 true.
// 한 번의 공격(콤보 1타)당 최대 한 번만 맞는다 (Robot::attackHitDealt).
bool ResolveAttack(Robot& attacker, const RobotParts& attackerParts,
    Robot& victim, const RobotParts& victimParts);

// 히트박스를 와이어프레임 상자로 표시한다 (F1 토글).
// 상자는 판정에 쓰는 구에 외접한다 - 실제 판정은 구끼리의 거리 비교다.
void DrawHitboxDebug(const Robot& r, const RobotParts& parts);
