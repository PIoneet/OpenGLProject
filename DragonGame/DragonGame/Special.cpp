#include "Special.h"
#include "Stage.h"
#include "Sound.h"
#include "Impact.h"

namespace
{
    const float grabRange = 1.55f;      // 잡기가 닿는 거리 (중심 간)
    const float stompRange = 2.20f;     // 쓰러진 상대에게 다가가 밟을 수 있는 거리
    // "인근에 벽" 으로 볼 거리.
    // 2.40 이면 22 짜리 방에서 |z| >= 8.6 까지 끌고 가야 하는데,
    // 잡기 제한시간(3.2초)을 거의 다 써야 닿아서 조건 3 을 띄우기가 빡빡했다.
    const float wallMargin = 3.20f;

    // 조건 4(회피 카운터)가 닿는 거리. 스웨이가 2.0 이나 빠지므로
    // 잡기 사거리(1.55)로 재면 "피하고 나면 늘 멀어서" 조건이 열리지 않았다.
    // 멀리서 성립해도 StartSpecial 이 달려드는 구간을 넣어 준다.
    const float armBreakRange = 3.60f;

    float PlanarDistance(const glm::vec3& a, const glm::vec3& b)
    {
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        return std::sqrt(dx * dx + dz * dz);
    }

    const float holdGap = 0.95f;   // 붙들고 있을 때 두 로봇 중심 사이 거리

    // 상대를 내 정면 holdGap 거리에 붙들어 둔다.
    //
    // 상대가 벽에 막혀 더 앞으로 못 가는 경우가 문제다. 그대로 두면
    // 잡은 쪽이 계속 파고들어 두 로봇이 "완전히 겹친다"(벽꽂기에서 실제로 그랬다).
    // 그래서 간격이 무너지면 상대를 미는 대신 잡은 쪽을 뒤로 물린다.
    void HoldVictimInFront(Robot& attacker, Robot& victim)
    {
        const glm::vec3 forward = RobotForward(attacker);

        victim.pos = attacker.pos + forward * holdGap;
        victim.pos.y = 0.0f;
        victim.yawDeg = attacker.yawDeg + 180.0f;
        ClampInsideRoom(victim.pos, RobotSpec::bodyRadius);

        if (PlanarDistance(attacker.pos, victim.pos) < holdGap - 0.01f)
        {
            const glm::vec3 pulled = victim.pos - forward * holdGap;
            attacker.pos.x = pulled.x;
            attacker.pos.z = pulled.z;
            ClampInsideRoom(attacker.pos, RobotSpec::bodyRadius);
        }
    }

    int SpecialDamage(SpecialKind kind)
    {
        switch (kind)
        {
        case SpecialKind::Stomp:    return 22;
        case SpecialKind::KneeStrike:    return 28;
        case SpecialKind::WallSlam: return 35;
        case SpecialKind::ArmBreak: return 30;
        default:                    return 0;
        }
    }

    SoundId SpecialSound(SpecialKind kind)
    {
        switch (kind)
        {
        case SpecialKind::WallSlam:
            return SoundId::Slam;       // 벽에 처박는 묵직한 소리
        default:
            return SoundId::HitHeavy;
        }
    }
}

SpecialKind EvaluateSpecial(const Robot& attacker, const Robot& victim)
{
    if (!victim.IsAlive())
        return SpecialKind::None;

    // 이미 뭔가 진행 중이면 새로 걸 수 없다
    if (attacker.state == RobotActionState::Ultimate ||
        attacker.state == RobotActionState::Suffer ||
        attacker.state == RobotActionState::Down ||
        attacker.state == RobotActionState::Hit)
        return SpecialKind::None;

    const float dist = PlanarDistance(attacker.pos, victim.pos);

    // 조건 3 : 잡은 상태 + 벽이 가까움  (조건 2 보다 구체적이므로 먼저 본다)
    if (IsRobotGrabbing(attacker) && victim.state == RobotActionState::Grabbed)
    {
        if (IsNearWall(victim.pos, wallMargin))
            return SpecialKind::WallSlam;

        // 조건 2 : 잡은 상태
        return SpecialKind::KneeStrike;
    }

    // 조건 4 : 직전에 상대 공격을 회피했음
    if (attacker.dodgeSucceeded && dist <= armBreakRange)
        return SpecialKind::ArmBreak;

    // 조건 1 : 상대가 쓰러져 있음
    if (IsRobotDown(victim) && dist <= stompRange)
        return SpecialKind::Stomp;

    return SpecialKind::None;
}

SpecialKind TrySpecialOrGrab(Robot& attacker, Robot& victim)
{
    const SpecialKind kind = EvaluateSpecial(attacker, victim);

    if (kind != SpecialKind::None)
    {
        StartSpecial(attacker, victim, kind);
        PlayGameSound(SoundId::Whoosh);
        return kind;
    }

    // 조건이 안 맞으면 "잡기" 를 시도한다. 잡으면 다음 K 에서 조건 2/3 이 성립한다.
    const bool victimGrabbable =
        victim.state == RobotActionState::IdleMove ||
        victim.state == RobotActionState::Hit ||
        victim.state == RobotActionState::Attack ||    // 공격을 파고들어 잡는다
        victim.state == RobotActionState::Dodge;

    const bool canGrab =
        attacker.state == RobotActionState::IdleMove &&
        victimGrabbable &&
        victim.IsAlive() &&
        PlanarDistance(attacker.pos, victim.pos) <= grabRange;

    if (canGrab)
    {
        StartRobotGrab(attacker, victim);
        PlayGameSound(SoundId::HitLight);
    }

    return SpecialKind::None;
}

void UpdateSpecial(Robot& attacker, Robot& victim, float dt)
{
    (void)dt;

    // ---- 잡고 있는 동안 : 상대를 내 정면에 붙들어 둔다 ----
    if (IsRobotGrabbing(attacker) && victim.state == RobotActionState::Grabbed)
    {
        HoldVictimInFront(attacker, victim);
    }
    // 한쪽만 풀렸으면 양쪽 다 정리한다
    else if (IsRobotGrabbing(attacker) || victim.state == RobotActionState::Grabbed)
    {
        ReleaseRobotGrab(attacker, victim);
    }

    // ---- 필살기 진행 중 : 상대를 연출 위치에 고정 ----
    if (attacker.state == RobotActionState::Ultimate &&
        victim.state == RobotActionState::Suffer)
    {
        // 밟기는 상대가 누운 자리를 그대로 두고, 나머지는 정면에 붙여 둔다.
        // 달려드는 중에는 붙들지 않는다 - 그러면 상대가 끌려온다.
        if (attacker.special != SpecialKind::Stomp && attacker.specialApproachSec <= 0.0f)
            HoldVictimInFront(attacker, victim);

        // ---- 타격 시점 : 피해 + 사운드 (한 번만) ----
        if (attacker.isAttackActive && !attacker.attackHitDealt)
        {
            attacker.attackHitDealt = true;

            ApplyDamage(victim, SpecialDamage(attacker.special));
            PlayGameSound(SpecialSound(attacker.special));

            // 필살기는 가장 길게 멈추고 가장 크게 흔든다.
            // 카메라가 막 상대 얼굴 앞으로 넘어가는 순간이라 효과가 가장 잘 산다.
            RequestImpact(0.14f, 1.0f);
        }
    }
}

bool IsSpecialPlaying(const Robot& attacker)
{
    return attacker.state == RobotActionState::Ultimate;
}

const char* SpecialName(SpecialKind kind)
{
    switch (kind)
    {
    case SpecialKind::Stomp:    return "밟기 (상대가 쓰러짐)";
    case SpecialKind::KneeStrike: return "무릎차기 (잡은 상태)";
    case SpecialKind::WallSlam:   return "벽에 밀어붙여 무릎 (잡은 상태 + 벽)";
    case SpecialKind::ArmBreak: return "팔 꺾기 (회피 성공)";
    default:                    return "없음";
    }
}
