#include "Combat.h"
#include "Robot.h"
#include "Renderer.h"
#include "Sound.h"
#include "Impact.h"

namespace
{
    const glm::vec3 bodyBoxColor{ 0.25f, 0.95f, 0.45f };    // 피격 판정 구 (초록)
    const glm::vec3 attackBoxColor{ 1.00f, 0.25f, 0.20f };  // 공격 판정 구 (빨강)

    bool heavyEnough(const AttackHit& a)
    {
        return a.damage >= 12;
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

        if (victim.state == RobotActionState::Dodge && glm::dot(d, d) < 2.2f * 2.2f)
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

        // 묵직한 공격(어퍼컷 / 킥)은 경직이 아니라 쓰러뜨린다.
        // 쓰러진 상대에게는 필살기 조건 1(밟기)이 성립한다.
        const bool heavy = (attack.damage >= 12);

        if (heavy || !victim.IsAlive())
        {
            StartRobotDown(victim, attacker.pos, attack.knockSpeed * 1.4f);
            PlayGameSound(SoundId::HitHeavy);
            RequestImpact(0.085f, 0.55f);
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
    for (int i = 0; i < count; ++i)
        DrawSphereBox(body[i], bodyBoxColor);

    AttackHit attack;
    if (GetActiveAttack(r, parts, attack))
        DrawSphereBox(attack.sphere, attackBoxColor);
}
