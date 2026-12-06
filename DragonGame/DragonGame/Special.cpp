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

    // 조건 5(카운터 더블) : 상대가 공격을 내는 중일 때 맞받아치는 거리.
    // 회피하지 않고 그대로 받아치는 기술이라 잡기보다 조금 넓다.
    const float counterRange = 2.60f;

    // 연타(조건 6) 가 닿는 거리. 큰 휘두르기는 파고들며 치는 기술이라
    // 그 사거리(2.40)보다 조금 넓게 둔다 - 내려다보고 거는 기술이 아니다.
    const float flurryRange = 3.00f;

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
    // 필살기마다 둘 사이를 얼마나 띄워 둘 것인가.
    //
    // 연타는 **주먹이 오가는** 기술이라 붙여 두면 1인칭 화면이 상대 몸으로 막힌다.
    // 실측에서 카메라~상대 머리가 한 대마다 0.54 까지 좁혀져(minViewDist 는 1.30)
    // 화면이 통째로 가려졌다. 잡고 거는 기술과 달리 붙어 있을 이유도 없다.
    float SpecialHoldGap(SpecialKind kind)
    {
        return (kind == SpecialKind::Flurry) ? 1.35f : holdGap;
    }

    void HoldVictimInFront(Robot& attacker, Robot& victim, float gap)
    {
        const glm::vec3 forward = RobotForward(attacker);

        victim.pos = attacker.pos + forward * gap;
        victim.pos.y = 0.0f;
        victim.yawDeg = attacker.yawDeg + 180.0f;
        ClampInsideRoom(victim.pos, RobotSpec::bodyRadius);

        if (PlanarDistance(attacker.pos, victim.pos) < gap - 0.01f)
        {
            const glm::vec3 pulled = victim.pos - forward * gap;
            attacker.pos.x = pulled.x;
            attacker.pos.z = pulled.z;
            ClampInsideRoom(attacker.pos, RobotSpec::bodyRadius);
        }
    }

    // 벽꽂기 전용 고정.
    //
    // 다른 필살기와 **기준이 반대다.** 보통은 거는 쪽을 기준으로 상대를 앞에 붙이는데,
    // 벽꽂기에서 그러면 상대가 벽에 막혀 버티는 순간 HoldVictimInFront 의
    // "간격이 무너지면 잡은 쪽을 뒤로 물린다" 가 발동해, 얼굴을 찍는 바로 그 순간
    // **거는 쪽이 뒤로 물러나는** 그림이 된다.
    // 그래서 벽에 붙은 뒤로는 **상대를 기준으로** 거는 쪽을 뒤에 세운다.
    //
    // 돌려세우기도 여기서 한다. 뒤통수를 잡아야 얼굴을 벽에 찍을 수 있는데
    // 잡기는 마주 본 자세라, 준비 구간 동안 180도 돌린다.
    // 한 프레임에 돌리면 순간이동으로 보인다.
    // 벽에서 상대 중심까지의 거리.
    //
    // 처음엔 연출 내내 벽에 붙여 뒀는데, 그러면 **머리가 이미 벽에 가 있어서**
    // 찍히는 순간이 그냥 지나간다("찍히는 느낌이 전혀 없다").
    // 때리는 맛은 **이동 거리와 가속**에서 나온다 — 반대쪽으로 끌어냈다가
    // 가속하며 처박아야 한 방으로 읽힌다.
    const float wallSettleT = 0.20f;    // 달려드는 구간이 끝나는 지점 (0.34초 / 1.70초)
    const float wallStandGap = 0.45f;   // 벽에 붙였을 때의 중심 ~ 벽 (StartSpecial 과 같은 값)
    const float wallPullT = 0.42f;      // 여기까지 당기고, 여기서 specialImpactT 까지 찍는다
    const float wallBackGap = 1.75f;    // 가장 멀리 당겼을 때 중심 ~ 벽
    const float wallPressGap = 0.39f;   // 찍은 뒤. 실제 접촉은 ResolveWallCollision 이 맞춘다

    float WallSlamStandoff(float t)
    {
        // [중요] 달려드는 구간(specialApproachSec 0.34초 = t 0.20)이 끝나는 **그 자리에서**
        // 당기기를 시작해야 한다. t=0 부터 당기게 두면, 달려드는 동안 상대를
        // 벽까지 밀고 간 자리(0.45)와 이 곡선의 값(약 1.07)이 어긋나서
        // 구간이 바뀌는 한 프레임에 상대가 0.44 뒤로 튄다 (실측).
        if (t < wallSettleT) return wallStandGap;

        if (t < wallPullT)
        {
            // 끌어낸다 — smoothstep 이라 처음과 끝에서 멎는다
            const float u = glm::clamp((t - wallSettleT) / (wallPullT - wallSettleT), 0.0f, 1.0f);
            return glm::mix(wallStandGap, wallBackGap, u * u * (3.0f - 2.0f * u));
        }
        if (t < specialImpactT)
        {
            // 찍는다 — **EaseIn(u*u) 이라 벽에 가까울수록 빨라진다.**
            // 여기가 타격감의 전부다. 등속으로 두면 "미는" 것처럼 보인다.
            const float u = glm::clamp((t - wallPullT) / (specialImpactT - wallPullT), 0.0f, 1.0f);
            return glm::mix(wallBackGap, wallPressGap, u * u);
        }
        return wallPressGap;
    }

    void HoldVictimAtWall(Robot& attacker, Robot& victim, float t)
    {
        const float u = glm::clamp((t - 0.06f) / 0.34f, 0.0f, 1.0f);
        const float spin = u * u * (3.0f - 2.0f * u);

        victim.yawDeg = attacker.yawDeg + 180.0f * (1.0f - spin);
        victim.pos.y = 0.0f;

        const glm::vec3 forward = RobotForward(attacker);

        if (attacker.specialApproachSec > 0.0f)
        {
            // 벽까지 밀고 가는 동안은 상대가 끌려온다
            victim.pos = attacker.pos + forward * holdGap;
            victim.pos.y = 0.0f;
            ClampInsideRoom(victim.pos, RobotSpec::bodyRadius);
        }
        else
        {
            // 벽에 **매 프레임 다시 붙인다.**
            // ResolveWallCollision 은 파고든 만큼 물려 줄 뿐, 떨어진 것을 붙여 주지는
            // 않는다(한 방향 밀어내기). 여기서 붙이지 않으면 연출 중에 팔이 한 번
            // 밀어낸 자리에 그대로 남아, 얼굴이 벽에서 0.44 떨어진 채 멈춘다(실측).
            const glm::vec3 n = NearestWallNormal(victim.pos);
            victim.pos += n * (DistanceToWall(victim.pos, n) - WallSlamStandoff(t));
            ClampInsideRoom(victim.pos, RobotSpec::bodyRadius);

            // 찍는 동안 팔이 펴지는 만큼 거는 쪽은 **덜 따라간다.**
            // 간격을 고정해 두면 상대와 똑같이 움직여서 "팔을 뻗었다" 가 안 보인다.
            const float reach = glm::clamp((t - wallPullT) / (specialImpactT - wallPullT), 0.0f, 1.0f);
            const float gap = holdGap + 0.30f * reach * reach;

            attacker.pos.x = victim.pos.x - forward.x * gap;
            attacker.pos.z = victim.pos.z - forward.z * gap;
            ClampInsideRoom(attacker.pos, RobotSpec::bodyRadius);
        }
    }

    // hitIndex 는 이번 필살기에서 몇 번째 타격인지(1 부터).
    // 카운터 더블만 두 번 들어간다 - 쳐내기 10 + 턱 올려치기 20.
    int SpecialDamage(SpecialKind kind, int hitIndex)
    {
        switch (kind)
        {
        case SpecialKind::Stomp:    return 22;
        case SpecialKind::KneeStrike:    return 28;
        case SpecialKind::WallSlam: return 35;
        case SpecialKind::ArmBreak: return 30;
        case SpecialKind::CounterDouble: return (hitIndex <= 1) ? 10 : 20;
            // 연타 : 앞의 다섯 대는 가볍게(5), 마지막 한 방이 크다(17). 합 42.
            // 입력 창이 0.18초뿐이라 가장 어렵고, 그래서 가장 세다.
        case SpecialKind::Flurry: return (hitIndex >= flurryHitCount) ? 17 : 5;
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

    // 조건 6 : 내 **큰 휘두르기가 맞았다** (I 로 때리고 이어서 K)
    //
    // 다른 다섯 조건은 전부 "상대가 어떤 상태인가" 를 보는데 이것만 **내 공격의 결과**를 본다.
    // 그래서 가장 먼저 검사한다 - 휘두르기를 맞히고 K 를 쳤으면 의심할 여지 없이 이것이다.
    //
    // 창을 여는 것은 **입력이 아니라 타격**이다. Combat.cpp 가 피해를 실제로 준
    // 순간에만 OpenFlurryWindow 로 flurryWindowTimer 를 채운다. 빗나갔거나
    // 스웨이로 피해졌으면 창이 아예 열리지 않아 K 는 평소대로 잡기로 간다.
    //
    // 쓰러진 상대는 뺀다. 휘두르기가 누운 상대에게 닿는 경우가 드물게 있는데,
    // 조건 6 이 가장 먼저 검사되므로 그대로 두면 **밟기(조건 1)를 가로챈다.**
    // 연타는 서 있는 상대를 전제로 한 자세라 누운 몸에는 맞지 않는다.
    if (attacker.flurryWindowTimer > 0.0f &&
        !IsRobotDown(victim) &&
        dist <= flurryRange)
        return SpecialKind::Flurry;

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

    // 조건 5 : 상대가 공격을 내는 중이다 (맞받아치는 카운터)
    //
    // 조건 4 와 달리 몸을 빼지 않는다. 적의 큰 휘두르기는 예고가 0.5초라
    // 그 사이에 파고들어 받아칠 수 있다. 이미 맞은 공격(attackHitDealt)이나
    // 다 끝나가는 모션(82% 이후)은 "받아친다" 고 보기 어려우므로 뺀다.
    if (victim.state == RobotActionState::Attack &&
        !victim.attackHitDealt &&
        victim.stateDuration > 0.0f &&
        victim.stateTimer / victim.stateDuration <= 0.82f &&
        dist <= counterRange)
        return SpecialKind::CounterDouble;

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
        HoldVictimInFront(attacker, victim, holdGap);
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
        // 다만 벽꽂기는 **밀고 가는 기술**이라 달려드는 동안에도 끌고 가야 한다.
        if (attacker.special == SpecialKind::WallSlam)
            HoldVictimAtWall(attacker, victim, SpecialProgress(attacker));
        else if (attacker.special != SpecialKind::Stomp && attacker.specialApproachSec <= 0.0f)
            HoldVictimInFront(attacker, victim, SpecialHoldGap(attacker.special));

        // ---- 타격 시점 : 피해 + 사운드 (한 번만) ----
        if (attacker.isAttackActive && !attacker.attackHitDealt)
        {
            attacker.attackHitDealt = true;
            attacker.specialHitIndex += 1;

            ApplyDamage(victim, SpecialDamage(attacker.special, attacker.specialHitIndex));

            // 카운터 더블의 첫 타(쳐내기)는 "가벼운 한 수" 다.
            // 여기서까지 크게 멈추면 마무리가 묻힌다.
            // 타격이 여러 번인 필살기는 **마지막 타만** 크게 연출한다.
            // 중간 타에서까지 크게 멈추면 마무리가 묻히고, 연타는 여섯 번이라
            // 매번 0.14초씩 멈추면 모션이 기어간다.
            const bool finishing =
                (attacker.special == SpecialKind::CounterDouble) ? (attacker.specialHitIndex >= 2)
              : (attacker.special == SpecialKind::Flurry)        ? (attacker.specialHitIndex >= flurryHitCount)
              : true;

            PlayGameSound(finishing ? SpecialSound(attacker.special) : SoundId::HitLight);

            // 필살기는 가장 길게 멈추고 가장 크게 흔든다.
            // 카메라가 막 상대 얼굴 앞으로 넘어가는 순간이라 효과가 가장 잘 산다.
            if (finishing)                                   RequestImpact(0.14f, 1.0f);
            else if (attacker.special == SpecialKind::Flurry) RequestImpact(0.02f, 0.26f);
            else                                              RequestImpact(0.05f, 0.40f);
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
    case SpecialKind::WallSlam:   return "벽에 얼굴 찍기 (잡은 상태 + 벽)";
    case SpecialKind::ArmBreak: return "팔 꺾기 (회피 성공)";
    case SpecialKind::CounterDouble: return "카운터 더블 (상대 공격을 맞받아침)";
    case SpecialKind::Flurry: return "연타 퍼붓기 (큰 휘두르기 직후 K)";
    default:                    return "없음";
    }
}
