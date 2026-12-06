#pragma once

#include "Common.h"

// ============================================================
//  Robot.h  -  다관절 육면체 계층 구조 로봇 (담당: 안세현)
//
//  플레이어와 적이 같은 구조를 공유한다. 치수는 같고 RobotPalette 로 색만 구분한다.
//
//  [다른 모듈과의 경계 - 이 약속을 깨면 상대 파일이 같이 깨진다]
//   - Camera 는 RobotRootMatrix / RobotForward / RobotEyePos / RobotHeadPos 만 읽는다.
//     로봇 상태를 고치지 않는다.
//   - 충돌 판정은 ComputeRobotParts 가 돌려주는 "관절 월드 행렬" 과 RobotSpec 의 치수,
//     그리고 isAttackActive / attackHitDealt 플래그만 본다.
//   => 그리기 코드와 판정 코드가 같은 행렬에서 갈라지므로 "판정 어긋남" 이 생기지 않는다.
//
//  로봇 내부(관절 수, 모션, 상태머신)는 얼마든지 바꿔도 좋다.
//  위 함수들의 시그니처와 의미만 유지하면 Camera / 충돌 코드는 고칠 필요가 없다.
//  실제로 1단계의 단일 관절에서 다관절로 통째로 바뀌었지만 Camera.cpp 는 한 줄도 안 바뀌었다.
// ============================================================

// ---- 로봇 치수와 색 (그리기와 히트박스가 함께 쓴다. 한쪽만 고치면 판정이 어긋난다) ----
namespace RobotSpec
{
    const glm::vec3 torsoCenter{ 0.0f, 1.4f, 0.0f };
    const glm::vec3 torsoSize{ 0.7f, 1.0f, 0.4f };
    const glm::vec3 torsoColor{ 0.85f, 0.85f, 0.90f };

    const glm::vec3 headCenter{ 0.0f, 2.15f, 0.0f };
    const glm::vec3 headSize{ 0.5f, 0.5f, 0.5f };
    const glm::vec3 headColor{ 0.95f, 0.80f, 0.65f };

    const glm::vec3 noseOffset{ 0.0f, -0.03f, 0.325f };
    const glm::vec3 noseSize{ 0.12f, 0.12f, 0.15f };
    const glm::vec3 noseColor{ 0.90f, 0.25f, 0.15f };

    // 기존 치수 유지 + 상완/하완/주먹 다관절 세부 치수 (합계 ≈ 0.8f)
    const float armLength = 0.8f;
    const float armThick = 0.18f;
    const float upperArmLen = 0.36f;
    const float lowerArmLen = 0.34f;
    const float fistSize = 0.20f;
    const glm::vec3 leftShoulder{ 0.47f, 1.85f, 0.0f };   // +X = 왼팔
    const glm::vec3 rightShoulder{ -0.47f, 1.85f, 0.0f }; // -X = 오른팔

    // 기존 치수 유지 + 허벅지/정강이/발 다관절 세부 치수 (0.4 + 0.4 + 0.1 = 0.9f)
    const float legLength = 0.9f;
    const float legThick = 0.24f;
    const float thighLen = 0.40f;
    const float calfLen = 0.40f;
    const float footHeight = 0.10f;
    const glm::vec3 footSize{ 0.24f, 0.10f, 0.36f };
    const glm::vec3 leftHip{ 0.18f, 0.9f, 0.0f };         // +X = 왼다리
    const glm::vec3 rightHip{ -0.18f, 0.9f, 0.0f };       // -X = 오른다리

    const glm::vec3 eyeOffset{ 0.0f, 0.08f, 0.26f };
    const float bodyRadius = 0.45f;
}

struct RobotPalette
{
    glm::vec3 torso, head, nose;
    glm::vec3 leftArm, rightArm;
    glm::vec3 leftLeg, rightLeg;
};

const RobotPalette& PlayerPalette();
const RobotPalette& EnemyPalette();

// 난투에서는 적이 여럿이라 **개체마다 색이 달라야 한다.**
// 전부 같은 색이면 누가 때렸고 누구를 때리고 있는지 화면에서 읽히지 않는다.
// 몸통/다리의 어두운 기본색은 공유하고 **머리·팔의 강조색만** 바꾼다
// (적 전체가 한 진영으로 보이면서 개체는 구분된다).
const RobotPalette& EnemyPalette(int index);
int EnemyPaletteCount();

// 로봇 액션 상태 머신
enum class RobotActionState
{
    IdleMove,   // 기본 가드 / 보행 / 점프
    Dodge,      // 회피 스텝 (Left Shift)
    Attack,     // 기본 공격 콤보 (J: 펀치 3단, L: 킥 2단)
    Hit,        // 피격 (추후 충돌 연동)
    Down,       // 쓰러짐 (필살기 조건 1) - 넘어졌다가 일어난다
    Grab,       // 잡고 있는 쪽 (필살기 조건 2, 3)
    Grabbed,    // 잡힌 쪽
    Ultimate,   // 필살기를 쓰는 쪽 (카메라 연출이 여기 붙는다)
    Suffer      // 필살기를 당하는 쪽
};

// 모든 필살기가 이 진행도에서 타격한다 (0~1 정규화 시간).
// 카메라 연출이 이 값을 기준으로 1인칭 -> 상대 얼굴 앞 으로 넘어간다.
const float specialImpactT = 0.55f;

// 카운터 더블만 타격이 둘이다. 첫 타(상대 주먹 쳐내기)는 여기,
// 마무리(턱 올려치기)는 다른 필살기와 같은 specialImpactT 에 들어간다.
// 마무리를 옮기지 않았기 때문에 Camera.cpp 는 손댈 필요가 없다.
const float counterFirstT = 0.38f;

// 연타 필살기(조건 6)는 타격이 **여섯 번**이다. 앞의 다섯 번은 빠른 연타,
// 마지막 한 번은 다른 필살기와 같은 specialImpactT 에 들어간다.
// 마지막을 옮기지 않았으므로 Camera.cpp 는 여기서도 손댈 필요가 없다.
const int   flurryHitCount = 6;
const float flurryHitT[flurryHitCount] = { 0.24f, 0.30f, 0.36f, 0.42f, 0.48f, specialImpactT };
// 창 폭은 타격 간격(0.06)보다 **확실히 좁아야** 한 타가 두 번 들어가지 않는다.
const float flurryHitWindow = 0.030f;

// 큰 휘두르기(I)가 **실제로 맞은 뒤** K 를 받아 주는 시간.
//
// 창을 "입력 뒤 몇 초" 로 재던 때는 두 번 다 빗나갔다. 0.18초는 자동 입력만
// 통과하는 창이었고(사람이 두 키를 이어 치면 150~300ms 가 걸린다), 0.42초로
// 넓힌 뒤에는 **헛친 휘두르기에서도 필살기가 나갔다.**
//
// 지금은 창을 여는 것이 **입력이 아니라 타격**이다. 피해가 실제로 들어간
// 순간(Combat.cpp)에 OpenFlurryWindow 가 이 시간을 채운다. 큰 휘두르기는
// 1.05초 중 0.48(=0.504초)에 맞으므로, 0.90 이면 남은 모션(0.55초)을 덮고
// 모션이 끝난 뒤로도 0.35초가 남는다 — "맞는 걸 보고 K" 가 된다.
const float flurryAfterHitSec = 0.90f;

// 필살기 종류 - 제안서의 발동 조건표와 1:1 로 대응한다
enum class SpecialKind
{
    None,
    Stomp,      // 조건 1 : 상대가 쓰러져 있을 때   -> 다리로 얼굴을 밟는다
    KneeStrike, // 조건 2 : 상대를 잡고 있을 때     -> 붙든 채 무릎으로 복부를 찍는다
    WallSlam,   // 조건 3 : 잡았고 + 벽이 가까울 때 -> 벽으로 밀어붙여 얼굴을 찍는다
    ArmBreak,   // 조건 4 : 상대 공격을 회피했을 때 -> 팔을 잡고 다리로 꺾는다
    CounterDouble,// 조건 5 : 상대가 공격을 내는 중일 때 -> 쳐내고 턱을 올려친다
    Flurry      // 조건 6 : 내가 큰 휘두르기를 막 냈을 때 -> 연타를 퍼붓는다 (I -> K)
};

struct Robot
{
    glm::vec3 pos{ 0.0f };          // 발바닥이 바닥(y=0)에 닿는 기준점
    float     yawDeg{ 0.0f };       // y축 회전 (0 = +z 를 바라봄)

    float velY{ 0.0f };
    bool  onGround{ true };

    float idlePhase{ 0.0f };        // 기본 가드 숨쉬기 위상
    float walkPhase{ 0.0f };        // 보행 스윙 위상
    float walkAmount{ 0.0f };       // 0 = 정지, 1 = 전속 보행

    int hp{ 100 };
    int maxHp{ 100 };

    // ---- 상태 머신 & 공격 콤보 상태 ----
    RobotActionState state{ RobotActionState::IdleMove };
    float stateTimer{ 0.0f };
    float stateDuration{ 0.0f };

    int   attackType{ 0 };          // 1: 펀치, 2: 킥, 3: 다운 추격타, 4: 피니쉬 블로우, 5: 큰 휘두르기
    int   comboStep{ 0 };           // 펀치 1~3, 킥 1~2
    bool  comboQueued{ false };     // 다음 콤보 선입력 예약
    bool  finishQueued{ false };    // 피니쉬 블로우 선입력 (펀치 3타 중에 L)
    float comboWindowTimer{ 0.0f }; // 콤보 유지 유예 시간

    // 큰 휘두르기가 **맞은** 뒤 연타 필살기(조건 6)를 받아 주는 남은 시간.
    // 0 보다 크면 K 가 연타로 이어진다. 빗나갔거나(스웨이로 피함 포함)
    // 다른 행동을 시작하면 열리지 않거나 닫힌다.
    float flurryWindowTimer{ 0.0f };

    // 필살기를 멀리서 걸 때 상대에게 "달려드는" 구간.
    // 조건 4(회피 카운터)는 스웨이로 2.0 이나 빠진 뒤에 성립하므로,
    // 그 자리에서 바로 붙여 버리면 순간이동으로 보인다.
    glm::vec3 specialFromPos{ 0.0f };   // 필살기를 걸 때 서 있던 자리
    glm::vec3 specialToPos{ 0.0f };     // 붙어야 할 자리
    float     specialApproachSec{ 0.0f }; // 달려드는 데 쓰는 시간 (0 이면 이미 붙어 있다)
    int       specialHitIndex{ 0 };       // 이번 필살기에서 몇 번째 타격인지 (카운터 더블은 2)
    bool  isAttackActive{ false };  // ★ 충돌 파트용: 실제 타격 판정 활성 구간
    bool  attackHitDealt{ false };  // ★ 충돌 파트용: 이번 타격 중복 판정 방지

    // ---- 다관절 각도 (ComputeRobotParts 에서 계층 행렬 계산에 사용) ----
    float bodyBobY{ 0.0f };
    float spinYawOffset{ 0.0f };    // 360도 회전 킥용
    float pelvisTwistY{ 0.0f };     // 하체(골반) 회전
    float torsoTwistY{ -20.0f };    // 허리(상체) 좌우 비틀기
    float torsoPitchX{ 0.0f };      // 허리 앞뒤 숙이기
    float torsoRollZ{ 0.0f };       // 허리 좌우 기울이기
    float headYaw{ 20.0f };
    float headPitch{ 0.0f };

    float lShoulderX{ -60.0f }, lShoulderZ{ 15.0f }, lElbowX{ -85.0f };
    float rShoulderX{ -45.0f }, rShoulderZ{ -15.0f }, rElbowX{ -100.0f };

    float lHipX{ -15.0f }, lHipZ{ 0.0f }, lKneeX{ 20.0f }, lAnkleX{ -5.0f };
    float rHipX{ 12.0f }, rHipZ{ 0.0f }, rKneeX{ 20.0f }, rAnkleX{ -8.0f };

    // 타격 피크 순간 크기 강조 (Squash & Stretch)
    float lFistScale{ 1.0f };
    float rFistScale{ 1.0f };
    float rFootScale{ 1.0f };

    // 이번 공격에서 "성큼 다가가는" 속도. 다운 추격타가 쓴다.
    // 넉백으로 멀어진 상대까지 거리를 좁혀 주지 않으면 발이 닿지 않는다.
    float lungeSpeed{ 0.0f };

    // 피격 넉백 속도 (Hit 상태에서 감쇠하며 밀려난다)
    glm::vec3 knockVel{ 0.0f };

    // ---- 잡은 채로 때리기 ----
    // 잡기는 "상태" 가 아니라 "남은 시간" 으로 관리한다.
    // 때리는 동안에는 상태가 Attack 으로 바뀌지만 잡기는 그대로 유지되어야 하기 때문이다.
    bool  attackFromGrab{ false };   // 지금 공격이 잡은 상태에서 나간 것인가
    float grabHoldRemain{ 0.0f };    // 더 붙잡고 있을 수 있는 시간
    float grabFlinch{ 0.0f };        // 잡힌 쪽이 맞은 직후 움찔하는 양 (1 -> 0 으로 감쇠)

    // ---- 필살기 / 잡기 ----
    SpecialKind special{ SpecialKind::None };   // 진행 중인 필살기 종류
    float downLieTimer{ 0.0f };                 // 이번 Down 에서 누워 있을 시간
    // 쓰러지는 방향. +1 = 등으로 눕는다(뒤로), -1 = 앞으로 엎어진다.
    // 맞은 모션이 몸을 앞으로 접었으면 -1 로 둬야 눕는 방향이 뒤집히지 않는다.
    float downDir{ 1.0f };
    bool  dodgeSucceeded{ false };              // 이번 회피가 상대 공격을 피했는가 (조건 4)
    float dodgeCreditTimer{ 0.0f };             // 회피 성공이 유효한 남은 시간

    // ---- 스웨이(회피) ----
    glm::vec3 dodgeDir{ 0.0f };                 // 빠지는 방향 (월드 수평 단위벡터)
    glm::vec2 dodgeLocal{ 0.0f, -1.0f };        // 로봇 기준 (x 좌우 / y 앞뒤) - 자세 기울기에 쓴다
    float     dodgeCooldown{ 0.0f };            // 연타 방지

    // 필살기 중 두 로봇의 상대 위치를 맞추기 위한 값 (잡은 쪽이 써 준다)
    glm::vec3 holdPos{ 0.0f };
    float     holdYawDeg{ 0.0f };

    // 체력이 0 이 됐을 때 **다시 일어나는가.**
    //
    // 플레이어는 true — 연습장이므로 혼자 남아도 계속 움직일 수 있어야 한다.
    // 적은 false 다. 쓰러지면 그대로 누워 있고, 다시 붙으려면 P 로 리셋한다.
    bool revivesOnDown{ true };

    bool IsAlive() const { return hp > 0; }

    // 쓰러져서 **다시 일어나지 않는** 상태. AI / 타겟 / 충돌에서 전부 제외된다.
    bool IsDefeated() const { return hp <= 0 && !revivesOnDown; }
};

// 로봇을 이루는 관절들의 "월드 행렬" (이동 + 회전까지만. 스케일은 들어있지 않다)
//
//   스케일이 없는 것이 핵심이다. 스케일이 섞여 있으면 이 행렬로 손끝/발끝 좌표를
//   계산할 수 없다. 예를 들어 팔에 S(0.18, 0.8, 0.18) 이 들어 있으면
//   leftHand * (0,0,0,1) 이 실제 주먹 위치가 아닌 엉뚱한 지점을 가리킨다.
//   큐브 크기는 DrawRobot 이 그릴 때 마지막에 곱한다.
//
// 관절 월드 행렬 (기존 필드 전부 유지 + 팔꿈치/주먹/무릎/발 행렬 추가)
struct RobotParts
{
    glm::mat4 root{ 1.0f };
    glm::mat4 pelvis{ 1.0f };
    glm::mat4 torso{ 1.0f };
    glm::mat4 head{ 1.0f };

    glm::mat4 leftArm{ 1.0f }, rightArm{ 1.0f };         // 어깨 -> 상완
    glm::mat4 leftForearm{ 1.0f }, rightForearm{ 1.0f }; // 팔꿈치 -> 하완
    glm::mat4 leftHand{ 1.0f }, rightHand{ 1.0f };       // 주먹 중심

    glm::mat4 leftLeg{ 1.0f }, rightLeg{ 1.0f };         // 골반 -> 허벅지
    glm::mat4 leftCalf{ 1.0f }, rightCalf{ 1.0f };       // 무릎 -> 정강이
    glm::mat4 leftFoot{ 1.0f }, rightFoot{ 1.0f };       // 발목 -> 발

    float lFistScale{ 1.0f };
    float rFistScale{ 1.0f };
    float rFootScale{ 1.0f };
};

void ResetRobot(Robot& r, const glm::vec3& pos, float yawDeg);

void UpdateRobotMotion(Robot& r, const glm::vec2& moveInput, float turnInput,
    bool jumpPressed, float dt);

// ---- 새로 추가된 액션 트리거 함수 (main.cpp 에서 키 입력 시 호출) ----
void StartRobotPunch(Robot& r);
void StartRobotKick(Robot& r);
// 스웨이(회피). moveInput 방향으로 몸을 뺀다. 입력이 없으면 뒤로 뺀다.
// 기본 상태에서, 그리고 공격 모션 후반부에서 캔슬로 나간다.
void StartRobotDodge(Robot& r, const glm::vec2& moveInput);

// 스웨이 무적 구간인가. 이 동안의 공격은 피해 없이 지나간다.
bool IsRobotInvulnerable(const Robot& r);

RobotParts ComputeRobotParts(const Robot& r);
void       DrawRobot(const RobotParts& parts, const RobotPalette& palette);

// ============================================================
//  히트박스 (3단계)
//
//  공격은 "때리는 부위 구 1개", 피격 대상은 "몸통 + 머리 구 2개" 로 본다.
//  구끼리의 거리 비교라 판정이 단순하고, 좌표가 전부 관절 월드 행렬에서 나오므로
//  화면에 보이는 자세와 판정이 어긋날 수 없다.
// ============================================================

struct HitSphere
{
    glm::vec3 center{ 0.0f };
    float     radius{ 0.0f };
};

// 한 방의 "무게". 예전에는 Combat 쪽에서 damage >= 12 로 짐작했는데,
// 피니쉬 블로우가 생기면서 "피해는 크지만 안 쓰러뜨리는 타(어퍼컷)" 와
// "쓰러뜨리는 타" 를 damage 만으로는 못 가른다. 표에 직접 적는다.
enum class HitWeight
{
    Light,       // 잽 / 스트레이트 / 돌려차기 — 가벼운 경직
    Heavy,       // 어퍼컷 — 묵직하지만 쓰러지지 않는다 (콤보가 이어져야 하므로)
    Knockdown,   // 하이킥 — 쓰러뜨린다
    Finisher,    // 피니쉬 블로우 — 쓰러뜨리고 연출도 가장 세다
};

struct AttackHit
{
    HitSphere sphere;
    int       damage{ 0 };
    float     knockSpeed{ 0.0f };
    HitWeight weight{ HitWeight::Light };
};

// 지금 타격 판정 구간(isAttackActive)이면 true 와 함께 때리는 부위의 구를 돌려준다.
// 어느 콤보가 어느 손/발로 때리는지는 모션을 가진 Robot 쪽이 안다.
bool GetActiveAttack(const Robot& r, const RobotParts& parts, AttackHit& out);

// 맞는 쪽의 몸 판정용 구 (0 = 몸통, 1 = 머리). 돌려주는 개수는 2.
int GetBodyHitSpheres(const RobotParts& parts, HitSphere out[2]);

// 피니쉬 블로우(L). 약공격(J) 3타를 낸 직후에만 나가는 마무리 한 방이다.
// 3타 모션 중이면 예약해 뒀다가 끝자락에 이어서 낸다 (용과 같이의 □□□△).
// 나갔거나 예약했으면 true. false 면 호출한 쪽이 평소 킥을 내면 된다.
bool TryFinishBlow(Robot& r);

// "큰 휘두르기". 예고 동작이 0.5초로 길어서 스웨이로 피할 수 있다.
// 적은 행동 트리가 없는 "회피를 시험할 상대" 이므로 이 기술 하나만 낸다.
// 플레이어도 **I** 로 같은 기술을 낸다 — 낸 직후 K 가 연타 필살기로 이어진다.
void StartRobotHeavySwing(Robot& r);

// 쓰러진 상대를 발로 찍는 추격타(L). 상대가 누워 있고 사거리 안일 때만 나간다.
// 나갔으면 true. false 면 호출한 쪽이 평소 킥을 내면 된다.
bool TryGroundKick(Robot& attacker, const Robot& victim);

// 쓰러진 상대를 또 때렸을 때. 상태를 바꾸지 않고(일어서지 않게) 누운 시간만 늘린다.
void HitRobotWhileDown(Robot& r, float extraLieSeconds);

// 피해가 실제로 들어간 순간 Combat 이 부른다 (어느 공격이든 상관없이 부르면 된다).
// 그 한 방이 **큰 휘두르기였을 때만** 연타 필살기(조건 6)의 창을 연다.
// 어느 기술이 창을 여는지는 모션 쪽 규칙이므로 여기(Robot)에 둔다.
void OpenFlurryWindow(Robot& r);

// 피격 처리 : 경직(Hit) 상태로 바꾸고 fromPos 반대 방향으로 넉백한다.
// 공격/회피 중이었다면 그 동작은 취소된다.
void StartRobotHit(Robot& r, const glm::vec3& fromPos, float knockSpeed);

// ---- 쓰러짐 / 잡기 / 필살기 (4단계) ----

// 강한 공격을 맞으면 경직 대신 쓰러진다. 일정 시간 누워 있다가 스스로 일어난다.
void StartRobotDown(Robot& r, const glm::vec3& fromPos, float knockSpeed);
bool IsRobotDown(const Robot& r);       // 필살기 조건 1 판정에 쓴다

// 잡힌 상태에서 맞았을 때. 잡힘은 유지한 채 움찔하기만 한다.
// (일반 피격처럼 Hit 상태로 보내면 잡기가 풀려 버린다)
void ApplyGrabbedFlinch(Robot& r);

// 잡기 : 잡은 쪽은 Grab, 잡힌 쪽은 Grabbed 가 된다.
// 잡은 채로 J / L 을 누르면 Attack 으로 갔다가 다시 Grab 으로 돌아온다.
void StartRobotGrab(Robot& attacker, Robot& victim);
void ReleaseRobotGrab(Robot& attacker, Robot& victim);
bool IsRobotGrabbing(const Robot& r);   // 필살기 조건 2, 3 판정에 쓴다

// 필살기 시작. 거는 쪽은 Ultimate, 당하는 쪽은 Suffer 가 된다.
void StartSpecial(Robot& attacker, Robot& victim, SpecialKind kind);

// 필살기 모션의 진행도 0~1. Ultimate 가 아니면 -1 을 돌려준다.
// 카메라 연출이 이 값을 읽어 1인칭 / 얼굴 앞 구간을 나눈다.
float SpecialProgress(const Robot& r);

void FaceTowards(Robot& r, const glm::vec3& targetPos, float turnSpeedDeg, float dt);
void ResolveBodyOverlap(Robot& a, Robot& b);
void ApplyDamage(Robot& r, int amount);

// ---- 다른 모듈(Camera, 충돌)이 쓰는 조회 함수 (시그니처 100% 유지) ----
glm::mat4 RobotRootMatrix(const Robot& r);      // 이동 + 회전 (스케일 없음)
glm::vec3 RobotForward(const Robot& r);         // 바라보는 방향 (단위벡터)
glm::vec3 RobotEyePos(const RobotParts& parts); // 1인칭 카메라가 놓일 눈 위치
glm::vec3 RobotHeadPos(const RobotParts& parts);// 머리 중심 (얼굴 앞 연출의 기준)

// 공격 히트박스의 중심이 될 지점. 팔꿈치/무릎이 꺾여 있어도 실제 주먹/발 중심을 돌려준다.
// isAttackActive 가 true 인 동안에만 판정하고, 맞으면 attackHitDealt 로 중복을 막는다.
glm::vec3 RobotHandPos(const RobotParts& parts, bool left);
glm::vec3 RobotFootPos(const RobotParts& parts, bool left);
