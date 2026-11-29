#include "Combat.h"
#include "Robot.h"
#include "Renderer.h"

namespace
{
    const glm::vec3 bodyBoxColor{ 0.25f, 0.95f, 0.45f };    // 피격 판정 구 (초록)
    const glm::vec3 attackBoxColor{ 1.00f, 0.25f, 0.20f };  // 공격 판정 구 (빨강)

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
        StartRobotHit(victim, attacker.pos, attack.knockSpeed);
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
