#include "Combat.h"
#include "Robot.h"
#include "Renderer.h"
#include "Sound.h"
#include "Impact.h"

namespace
{
    const glm::vec3 bodyBoxColor{ 0.25f, 0.95f, 0.45f };    // 피격 판정 구 (초록)
    const glm::vec3 attackBoxColor{ 1.00f, 0.25f, 0.20f };  // 공격 판정 구 (빨강)
    const glm::vec3 invulBoxColor{ 0.30f, 0.85f, 1.00f };   // 스웨이 무적 중 (하늘)

    bool heavyEnough(const AttackHit& a)
    {
        return a.weight != HitWeight::Light;
    }

    bool SpheresOverlap(const HitSphere& a, const HitSphere& b)
    {
        const glm::vec3 d = a.center - b.center;
        const float sum = a.radius + b.radius;

        // 제곱끼리 비교해서 sqrt 를 피한다
        return glm::dot(d, d) <= sum * sum;
    }

    // 구에 외접하는 와이어 상자 (한 변 = 지름)
    void DrawSphereBox(const HitSphere& s, const glm::vec3& color)
    {
        glm::mat4 m{ 1.0f };
        m = glm::translate(m, s.center);
        m = glm::scale(m, glm::vec3(s.radius * 2.0f));

        DrawWireCube(m, color);
    }
}

bool ResolveAttack(Robot& attacker, const RobotParts& attackerParts,
    Robot& victim, const RobotParts& victimParts)
{
    if (!victim.IsAlive())
        return false;

    // 이번 타격에서 이미 한 번 맞혔으면 끝 (한 모션에 여러 번 들어가는 것 방지)
    if (attacker.attackHitDealt)
        return false;

    AttackHit attack;
    if (!GetActiveAttack(attacker, attackerParts, attack))
        return false;

    // ---- 회피 성공 판정 (필살기 조건 4) ----
    // 상대가 때리는 구간에 내가 회피 중이고 가까이 있었다면 "피했다" 로 친다.
    // 실제로 맞았는지는 아래 겹침 검사가 따로 가린다.
    {
        glm::vec3 d = victim.pos - attacker.pos;
        d.y = 0.0f;

        // 단순히 회피 중이 아니라 "무적 구간" 이었을 때만 인정한다.
        // 몸을 뺀 타이밍이 맞아야 카운터(조건 4)가 열린다.
        //
        // 거리를 2.4 로 재면 뒤로 뺀 스웨이(2.0)가 그 밖으로 나가 버려
        // 제대로 피했는데도 카운터가 안 열렸다. 조건 4 사거리와 맞춘다.
        if (IsRobotInvulnerable(victim) && glm::dot(d, d) < 3.6f * 3.6f)
        {
            victim.dodgeSucceeded = true;
            victim.dodgeCreditTimer = 1.5f;
        }
    }

    HitSphere body[2];
    const int count = GetBodyHitSpheres(victimParts, body);

    for (int i = 0; i < count; ++i)
    {
        if (!SpheresOverlap(attack.sphere, body[i]))
            continue;

        // 스웨이 무적 : 맞을 자리였는데 몸을 뺐다.
        // 이번 모션은 헛친 것으로 확정하고(attackHitDealt) 피해는 주지 않는다.
        if (IsRobotInvulnerable(victim))
        {
            victim.dodgeSucceeded = true;
            victim.dodgeCreditTimer = 1.5f;
            attacker.attackHitDealt = true;
            PlayGameSound(SoundId::Whoosh);
            return false;
        }

        // 머리에 맞으면 추가 피해 (i == 1 이 머리)
        const int damage = (i == 1) ? attack.damage + attack.damage / 2 : attack.damage;

        attacker.attackHitDealt = true;
        ApplyDamage(victim, damage);

        // 잡은 채로 때린 경우 : 잡힘을 유지하고 움찔하기만 한다.
        // 일반 피격처럼 Hit / Down 으로 보내면 잡기가 풀려 콤보가 끊긴다.
        if (attacker.attackFromGrab && victim.state == RobotActionState::Grabbed)
        {
            ApplyGrabbedFlinch(victim);

            const bool hv = heavyEnough(attack);
            PlayGameSound(hv ? SoundId::HitHeavy : SoundId::HitLight);
            RequestImpact(hv ? 0.07f : 0.045f, hv ? 0.45f : 0.28f);
            return true;
        }

        // 이미 쓰러져 있으면 일으켜 세우지 않는다. 누운 채로 맞고 더 누워 있는다.
        if (victim.state == RobotActionState::Down)
        {
            HitRobotWhileDown(victim, 0.40f);
            PlayGameSound(SoundId::HitHeavy);
            RequestImpact(0.07f, 0.45f);
            return true;
        }

        // 한 방의 무게(HitWeight)가 반응을 정한다.
        // 쓰러뜨리는 타는 필살기 조건 1(밟기)을 열어 준다.
        //
        // ⚠️ 어퍼컷은 Heavy 라 쓰러뜨리지 않는다. 쓰러뜨리면 이어지는 L 이
        //    다운 추격타로 빠져 피니쉬 블로우가 영영 안 나간다.
        if (attack.weight == HitWeight::Finisher)
        {
            StartRobotDown(victim, attacker.pos, attack.knockSpeed * 1.4f);
            PlayGameSound(SoundId::Slam);
            RequestImpact(0.12f, 0.85f);     // 필살기(0.14 / 1.0) 바로 아래
        }
        else if (attack.weight == HitWeight::Knockdown || !victim.IsAlive())
        {
            StartRobotDown(victim, attacker.pos, attack.knockSpeed * 1.4f);
            PlayGameSound(SoundId::HitHeavy);
            RequestImpact(0.085f, 0.55f);
        }
        else if (attack.weight == HitWeight::Heavy)
        {
            StartRobotHit(victim, attacker.pos, attack.knockSpeed);
            PlayGameSound(SoundId::HitHeavy);
            RequestImpact(0.07f, 0.45f);
        }
        else
        {
            StartRobotHit(victim, attacker.pos, attack.knockSpeed);
            PlayGameSound(SoundId::HitLight);
            RequestImpact(0.045f, 0.30f);
        }

        return true;
    }

    return false;
}

void DrawHitboxDebug(const Robot& r, const RobotParts& parts)
{
    HitSphere body[2];
    const int count = GetBodyHitSpheres(parts, body);

    // 스웨이 무적 구간에는 색을 바꿔서 몇 프레임이나 무적인지 눈으로 볼 수 있게 한다
    const glm::vec3 color = IsRobotInvulnerable(r) ? invulBoxColor : bodyBoxColor;
    for (int i = 0; i < count; ++i)
        DrawSphereBox(body[i], color);

    AttackHit attack;
    if (GetActiveAttack(r, parts, attack))
        DrawSphereBox(attack.sphere, attackBoxColor);
}
