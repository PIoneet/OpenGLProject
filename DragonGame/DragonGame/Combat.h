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

// 로봇이 벽을 파고들었으면 뿌리를 밀어내 벽 앞에 세운다.
//
// 뿌리만 원으로 막는 ClampInsideRoom 으로는 부족하다. 팔다리는 뿌리에서
// 멀리 뻗으므로 **중심이 방 안이어도 주먹이 벽을 뚫고 나간다**
// (실측: 붙든 상대를 벽으로 밀면 오른주먹이 0.64 나갔다).
// 그리기와 같은 관절 행렬을 쓰므로 "보이는 곳" 과 "막히는 곳" 이 어긋나지 않는다.
//
// 자세가 벽 쪽으로 기울면 그만큼 뿌리가 물러나므로, 머리를 벽에 대는 연출은
// **저절로 얼굴이 벽면에 닿은 상태로** 멈춘다 (벽꽂기가 이 성질을 쓴다).
// 밀어냈으면 true - 호출한 쪽은 관절 행렬을 다시 계산해야 한다.
bool ResolveWallCollision(Robot& r, const RobotParts& parts);

// 히트박스를 와이어프레임 상자로 표시한다 (F1 토글).
// 상자는 판정에 쓰는 구에 외접한다 - 실제 판정은 구끼리의 거리 비교다.
void DrawHitboxDebug(const Robot& r, const RobotParts& parts);
