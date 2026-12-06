#pragma once

#include "Common.h"
#include "Robot.h"

// ============================================================
//  Special.h  -  필살기 발동 조건 판정과 진행 (공동 영역)
//
//  제안서의 발동 조건표를 그대로 코드로 옮긴 곳이다.
//
//    1. 상대가 땅에 쓰러져 있을 때            -> Stomp     (다리로 얼굴 밟기)
//    2. 상대를 잡고 있을 때                   -> Throw     (땅으로 엎어치기)
//    3. 상대를 잡고 && 인근에 벽이 있을 때    -> WallSlam  (머리를 벽에 내리꽂기)
//    4. 상대 공격을 회피했을 때               -> ArmBreak  (팔 잡고 다리로 꺾기)
//    5. 상대가 공격을 내는 중일 때            -> CounterDouble (쳐내고 어퍼컷)
//    6. 내가 큰 휘두르기를 막 냈을 때(I -> K) -> Flurry    (연타 퍼붓기)
//
//  조건이 여러 개 동시에 맞으면 더 구체적인 쪽(6 > 3 > 2)을 고른다.
//
//  [역할 나눔]
//   - Robot  : 자세와 타이밍 (StartSpecial, SpecialProgress, isAttackActive)
//   - Camera : 연출 (Robot 을 읽기만 한다)
//   - 여기   : 둘을 잇는 조건 판정과 피해 적용
// ============================================================

struct Camera;

// 지금 K 를 누르면 어떤 필살기가 나가는가. 조건이 맞지 않으면 None.
SpecialKind EvaluateSpecial(const Robot& attacker, const Robot& victim);

// K 입력 처리. 조건이 맞으면 필살기를, 아니면 사거리 안에서 잡기를 시도한다.
// 무엇을 시작했는지 돌려준다 (None = 아무것도 못 했다).
SpecialKind TrySpecialOrGrab(Robot& attacker, Robot& victim);

// 매 프레임 호출. 잡고 있는 동안 상대를 앞에 붙들어 두고,
// 필살기 타격 시점에 피해와 사운드를 넣는다.
void UpdateSpecial(Robot& attacker, Robot& victim, float dt);

// 지금 화면에 필살기 연출이 걸려 있는가 (카메라가 묻는다)
bool IsSpecialPlaying(const Robot& attacker);

// 디버그 표시용 - 지금 어떤 조건이 성립해 있는지 사람이 읽을 이름
const char* SpecialName(SpecialKind kind);
