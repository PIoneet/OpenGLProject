#include "Robot.h"
#include "Renderer.h"
#include "Stage.h"

namespace
{
    const float moveSpeed = 4.0f;
    const float grabMoveScale = 0.75f;
    const float turnSpeedDeg = 160.0f;
    const float gravity = -22.0f;
    const float jumpSpeed = 7.5f;
    const float swingSpeed = 9.0f;

    float Lerp(float a, float b, float t)
    {
        t = glm::clamp(t, 0.0f, 1.0f);
        return a + (b - a) * t;
    }

    float EaseIn(float t)
    {
        t = glm::clamp(t, 0.0f, 1.0f);
        return t * t;
    }

    float EaseOut(float t)
    {
        t = glm::clamp(t, 0.0f, 1.0f);
        const float u = 1.0f - t;
        return 1.0f - u * u * u;
    }

    float EaseOutQuart(float t)
    {
        t = glm::clamp(t, 0.0f, 1.0f);
        const float u = 1.0f - t;
        return 1.0f - u * u * u * u;
    }

    float EaseOutBack(float t)
    {
        t = glm::clamp(t, 0.0f, 1.0f);
        const float c1 = 1.70158f;
        const float c3 = c1 + 1.0f;
        const float u = t - 1.0f;
        return 1.0f + c3 * u * u * u + c1 * u * u;
    }

    void StepForward(Robot& r, float speed, float dt)
    {
        r.pos += RobotForward(r) * speed * dt;
        ClampInsideRoom(r.pos, RobotSpec::bodyRadius);
    }

    void ResetCombatModifiers(Robot& r)
    {
        r.spinYawOffset = 0.0f;
        r.pelvisTwistY = 0.0f;
        r.torsoPitchX = 0.0f;
        r.torsoRollZ = 0.0f;
        r.headPitch = 0.0f;
        r.lShoulderZ = 15.0f;
        r.rShoulderZ = -15.0f;
        r.lHipZ = 0.0f;
        r.rHipZ = 0.0f;
        r.lAnkleX = -5.0f;
        r.rAnkleX = -8.0f;
        r.lFistScale = 1.0f;
        r.rFistScale = 1.0f;
        r.lFootScale = 1.0f;
        r.rFootScale = 1.0f;
        r.lungeSpeed = 0.0f;
    }

    // ---- 공격 1타의 판정 정보 (모션과 한 파일에 둔다) ----
    struct AttackDef
    {
        bool      useFoot;
        bool      left;
        float     radius;
        int       damage;
        float     knockSpeed;
        HitWeight weight;
    };

    AttackDef LookupAttack(int type, int step)
    {
        if (type == 1)                                  // 펀치 4단
        {
            if (step == 1) return { false, true,  0.22f,  4, 0.0f, HitWeight::Light };     // 1타 왼손 잽
            if (step == 2) return { false, false, 0.24f,  7, 0.4f, HitWeight::Light };     // 2타 오른손 스트레이트
            if (step == 3) return { false, false, 0.32f, 12, 1.5f, HitWeight::Heavy };     // 3타 오른손 어퍼컷 (피니쉬/4타 연결)
            return             { false, true,  0.30f, 15, 5.5f, HitWeight::Knockdown };    // 4타 360도 스피닝 백피스트
        }
        if (type == 2)                                  // 킥 3단
        {
            if (step == 1) return { true,  false, 0.28f, 10, 0.6f, HitWeight::Light };     // 1타 오른발 돌려차기
            if (step == 2) return { true,  false, 0.30f, 16, 1.0f, HitWeight::Heavy };     // 2타 360도 회전 하이킥 (3타 연결)
            return             { true,  true,  0.32f, 18, 6.5f, HitWeight::Knockdown };    // 3타 도약 왼발 내려찍기
        }
        if (type == 3)                                  // 다운 추격타
        {
            return             { true,  false, 0.45f,  9, 0.0f, HitWeight::Light };
        }
        if (type == 4)                                  // 피니쉬 블로우 (약 3타 뒤 앞차기)
        {
            return             { true,  false, 0.40f, 20, 7.0f, HitWeight::Finisher };
        }
        if (type == 5)                                  // 큰 휘두르기 (적 전용)
        {
            return             { false, false, 0.34f, 14, 3.0f, HitWeight::Heavy };
        }
        if (type == 6)                                  // 파생 강공격 : 도약 양손 해머 슬램
        {
            return             { false, false, 0.36f, 20, 7.0f, HitWeight::Knockdown };
        }
        // type == 7 : 스웨이(회피) 파생 공격
        if (step == 1) return  { false, false, 0.36f, 14, 4.5f, HitWeight::Heavy };        // 숄더 태클
        return                 { true,  false, 0.38f, 18, 6.8f, HitWeight::Knockdown };    // 점핑 드롭킥
    }

    // 맞는 순간 움츠렸다가 풀리는 자세
    void UpdateHitPose(Robot& r, float dt)
    {
        (void)dt;
        const float t = (r.stateDuration > 0.0f)
            ? glm::clamp(r.stateTimer / r.stateDuration, 0.0f, 1.0f) : 1.0f;

        const float s = (t < 0.25f) ? EaseOut(t / 0.25f)
            : 1.0f - EaseIn((t - 0.25f) / 0.75f);

        r.torsoPitchX = Lerp(0.0f, 18.0f, s);
        r.torsoRollZ = Lerp(0.0f, -8.0f, s);
        r.headPitch = Lerp(0.0f, 14.0f, s);
        r.bodyBobY = Lerp(0.0f, -0.06f, s);

        r.lShoulderX = Lerp(-60.0f, -35.0f, s);
        r.rShoulderX = Lerp(-45.0f, -25.0f, s);
        r.lElbowX = Lerp(-85.0f, -60.0f, s);
        r.rElbowX = Lerp(-100.0f, -70.0f, s);

        r.lHipX = Lerp(-15.0f, -25.0f, s);
        r.rHipX = Lerp(12.0f, 22.0f, s);
        r.lKneeX = Lerp(20.0f, 32.0f, s);
        r.rKneeX = Lerp(20.0f, 32.0f, s);
    }

    // 쓰러짐
    const float downFallSec = 0.45f;
    const float downLieSec = 1.30f;
    const float downRiseSec = 0.70f;
    const float downLieAfterSpecial = 0.40f;

    // 다운 추격타
    const float groundKickRange = 2.40f;
    const float groundKickStandoff = 1.00f;
    const float groundKickSec = 0.68f;
    const float groundKickWindup = 0.30f;

    // 피니쉬 블로우 / 적 큰 휘두르기
    const float finishBlowSec = 0.82f;
    const float heavySwingSec = 1.05f;

    void UpdateDownPose(Robot& r, float phase)
    {
        const float s = glm::clamp(phase, 0.0f, 1.0f);
        const float d = (r.downDir < 0.0f) ? -1.0f : 1.0f;

        r.torsoPitchX = Lerp(0.0f, -82.0f * d, s);
        r.headPitch = Lerp(0.0f, 20.0f * d, s);
        r.bodyBobY = Lerp(0.0f, -0.70f, s);

        r.lShoulderX = Lerp(-60.0f, 30.0f, s);
        r.rShoulderX = Lerp(-45.0f, 25.0f, s);
        r.lElbowX = Lerp(-85.0f, -15.0f, s);
        r.rElbowX = Lerp(-100.0f, -20.0f, s);
        r.lShoulderZ = Lerp(15.0f, 55.0f, s);
        r.rShoulderZ = Lerp(-15.0f, -55.0f, s);

        r.lHipX = Lerp(-15.0f, -90.0f * d, s);
        r.rHipX = Lerp(12.0f, -90.0f * d, s);
        r.lKneeX = Lerp(20.0f, 12.0f * d, s);
        r.rKneeX = Lerp(20.0f, 7.0f * d, s);
        r.lAnkleX = Lerp(-5.0f, -40.0f * d, s);
        r.rAnkleX = Lerp(-8.0f, -40.0f * d, s);
    }

    // ---- 잡기 자세 ----
    const float grabHoldArmX = -92.0f;
    const float grabHoldElbowX = -14.0f;
    const float grabHoldArmZ = 14.0f;

    void UpdateGrabbedPose(Robot& r, float t)
    {
        (void)t;
        const float f = glm::clamp(r.grabFlinch, 0.0f, 1.0f);

        r.torsoPitchX = 10.0f + 18.0f * f;
        r.torsoTwistY = 0.0f;
        r.torsoRollZ = 0.0f;
        r.headPitch = 14.0f + 20.0f * f;
        r.headYaw = 0.0f;
        r.bodyBobY = 0.05f - 0.13f * f;

        r.lShoulderX = -16.0f + 14.0f * f;
        r.rShoulderX = -12.0f + 14.0f * f;
        r.lElbowX = -30.0f - 18.0f * f;
        r.rElbowX = -26.0f - 18.0f * f;
        r.lShoulderZ = 9.0f;
        r.rShoulderZ = -9.0f;

        r.lHipX = -5.0f + 12.0f * f;
        r.rHipX = 5.0f + 12.0f * f;
        r.lKneeX = 10.0f + 20.0f * f;
        r.rKneeX = 12.0f + 20.0f * f;
        r.lAnkleX = -6.0f;
        r.rAnkleX = -6.0f;
    }

    void UpdateGrabPose(Robot& r, float t)
    {
        const float breathe = std::sin(t * 5.0f) * 1.2f;

        r.torsoPitchX = 6.0f;
        r.torsoTwistY = -14.0f;
        r.headYaw = 9.0f;
        r.headPitch = 4.0f;
        r.bodyBobY = -0.02f;

        r.lShoulderX = grabHoldArmX;
        r.lElbowX = grabHoldElbowX;
        r.lShoulderZ = grabHoldArmZ;

        r.rShoulderX = -34.0f + breathe;
        r.rElbowX = -96.0f;
        r.rShoulderZ = -14.0f;

        r.lHipX = -12.0f;
        r.rHipX = 10.0f;
        r.lKneeX = 22.0f;
        r.rKneeX = 22.0f;
    }

    // ---- 필살기 ----
    float SpecialDuration(SpecialKind kind)
    {
        switch (kind)
        {
        case SpecialKind::Stomp:      return 1.45f;
        case SpecialKind::KneeStrike: return 1.50f;
        case SpecialKind::WallSlam:   return 1.70f;
        case SpecialKind::ArmBreak:   return 1.55f;
        default:                      return 1.50f;
        }
    }

    void UpdateUltimatePose(Robot& r, float t)
    {
        const float windUp = glm::clamp(t / specialImpactT, 0.0f, 1.0f);
        const float strike = glm::clamp((t - specialImpactT) / 0.12f, 0.0f, 1.0f);
        const float recover = glm::clamp((t - 0.80f) / 0.20f, 0.0f, 1.0f);

        const float w = EaseOut(windUp);
        const float k = EaseIn(strike);
        const float back = EaseOut(recover);

        switch (r.special)
        {
        case SpecialKind::Stomp:
            r.torsoPitchX = Lerp(Lerp(0.0f, -14.0f, w), 26.0f, k);
            r.headPitch = Lerp(Lerp(0.0f, -6.0f, w), 30.0f, k);
            r.bodyBobY = Lerp(Lerp(0.0f, 0.10f, w), -0.14f, k);
            r.rHipX = Lerp(Lerp(12.0f, -98.0f, w), -34.0f, k);
            r.rKneeX = Lerp(Lerp(20.0f, 72.0f, w), 8.0f, k);
            r.rAnkleX = Lerp(-8.0f, 24.0f, k);
            r.lHipX = Lerp(-15.0f, 6.0f, w);
            r.lKneeX = Lerp(20.0f, 14.0f, w);
            r.lShoulderX = Lerp(-60.0f, -22.0f, w);
            r.rShoulderX = Lerp(-45.0f, -18.0f, w);
            r.rFootScale = 1.0f + 2.0f * (k - k * k);
            break;

        case SpecialKind::KneeStrike:
            r.torsoTwistY = 0.0f;
            r.torsoRollZ = 0.0f;
            r.torsoPitchX = Lerp(Lerp(0.0f, 4.0f, w), 12.0f, k);
            r.headPitch = Lerp(Lerp(0.0f, 6.0f, w), 16.0f, k);
            r.bodyBobY = Lerp(Lerp(0.0f, -0.05f, w), 0.08f, k);

            r.lShoulderX = Lerp(-95.0f, -78.0f, k);
            r.rShoulderX = Lerp(-95.0f, -78.0f, k);
            r.lElbowX = Lerp(-20.0f, -30.0f, k);
            r.rElbowX = Lerp(-20.0f, -30.0f, k);
            r.lShoulderZ = 18.0f;
            r.rShoulderZ = -18.0f;

            r.rHipX = Lerp(Lerp(12.0f, 34.0f, w), -124.0f, k);
            r.rKneeX = Lerp(Lerp(20.0f, 44.0f, w), 122.0f, k);
            r.rAnkleX = Lerp(-8.0f, 20.0f, k);

            r.lHipX = Lerp(Lerp(-15.0f, -8.0f, w), -2.0f, k);
            r.lKneeX = Lerp(Lerp(20.0f, 26.0f, w), 8.0f, k);
            r.lAnkleX = Lerp(-5.0f, -18.0f, k);
            break;

        case SpecialKind::WallSlam:
            r.torsoTwistY = 0.0f;
            r.torsoRollZ = 0.0f;
            r.torsoPitchX = Lerp(Lerp(0.0f, 8.0f, w), 16.0f, k);
            r.headPitch = Lerp(0.0f, 12.0f, k);
            r.bodyBobY = Lerp(Lerp(0.0f, -0.08f, w), 0.04f, k);

            r.lShoulderX = Lerp(-95.0f, -122.0f, k);
            r.rShoulderX = Lerp(-95.0f, -122.0f, k);
            r.lElbowX = Lerp(-20.0f, -12.0f, k);
            r.rElbowX = Lerp(-20.0f, -12.0f, k);
            r.lShoulderZ = 18.0f;
            r.rShoulderZ = -18.0f;

            r.lHipX = Lerp(Lerp(-15.0f, -58.0f, w), -34.0f, k);
            r.lKneeX = Lerp(Lerp(20.0f, 52.0f, w), 30.0f, k);
            r.rHipX = Lerp(Lerp(12.0f, 46.0f, w), -82.0f, k);
            r.rKneeX = Lerp(Lerp(20.0f, 16.0f, w), 106.0f, k);
            r.rAnkleX = Lerp(-8.0f, 16.0f, k);
            break;

        case SpecialKind::ArmBreak:
            r.torsoPitchX = Lerp(Lerp(0.0f, 16.0f, w), 52.0f, k);
            r.torsoTwistY = Lerp(-20.0f, -62.0f, w);
            r.pelvisTwistY = Lerp(0.0f, -34.0f, k);
            r.headPitch = Lerp(6.0f, 30.0f, k);
            r.bodyBobY = Lerp(Lerp(0.0f, -0.10f, w), -0.34f, k);
            r.lShoulderX = Lerp(Lerp(-60.0f, -112.0f, w), -26.0f, k);
            r.rShoulderX = Lerp(Lerp(-45.0f, -104.0f, w), -20.0f, k);
            r.lElbowX = Lerp(-85.0f, -46.0f, w);
            r.rElbowX = Lerp(-100.0f, -40.0f, w);
            r.rHipX = Lerp(Lerp(12.0f, -72.0f, w), -16.0f, k);
            r.rKneeX = Lerp(20.0f, 58.0f, w);
            r.lHipX = Lerp(-15.0f, 24.0f, k);
            r.lKneeX = Lerp(20.0f, 58.0f, k);
            break;

        default:
            break;
        }

        if (back > 0.0f)
        {
            r.torsoPitchX = Lerp(r.torsoPitchX, 0.0f, back);
            r.torsoRollZ = Lerp(r.torsoRollZ, 0.0f, back);
            r.torsoTwistY = Lerp(r.torsoTwistY, -20.0f, back);
            r.pelvisTwistY = Lerp(r.pelvisTwistY, 0.0f, back);
            r.headPitch = Lerp(r.headPitch, 0.0f, back);
            r.bodyBobY = Lerp(r.bodyBobY, 0.0f, back);
            r.lShoulderX = Lerp(r.lShoulderX, -60.0f, back);
            r.rShoulderX = Lerp(r.rShoulderX, -45.0f, back);
            r.lElbowX = Lerp(r.lElbowX, -85.0f, back);
            r.rElbowX = Lerp(r.rElbowX, -100.0f, back);
            r.lHipX = Lerp(r.lHipX, -15.0f, back);
            r.rHipX = Lerp(r.rHipX, 12.0f, back);
            r.lKneeX = Lerp(r.lKneeX, 20.0f, back);
            r.rKneeX = Lerp(r.rKneeX, 20.0f, back);
            r.rFootScale = Lerp(r.rFootScale, 1.0f, back);
        }
    }

    void UpdateSufferPose(Robot& r, float t)
    {
        const float k = glm::clamp((t - specialImpactT) / 0.14f, 0.0f, 1.0f);
        const float hit = EaseIn(k);

        switch (r.special)
        {
        case SpecialKind::Stomp:
            UpdateDownPose(r, 1.0f);
            r.headPitch = Lerp(20.0f, 48.0f, hit);
            r.bodyBobY = Lerp(-0.78f, -0.86f, hit);
            r.torsoRollZ = Lerp(0.0f, 10.0f, hit);
            break;

        case SpecialKind::KneeStrike:
        {
            const float pull = EaseOut(glm::clamp(t / specialImpactT, 0.0f, 1.0f));
            UpdateGrabbedPose(r, t);

            r.torsoPitchX = Lerp(Lerp(r.torsoPitchX, 20.0f, pull), 42.0f, hit);
            r.bodyBobY = Lerp(Lerp(r.bodyBobY, -0.06f, pull), 0.04f, hit);
            r.headPitch = Lerp(r.headPitch, 30.0f, hit);
            r.lShoulderX = Lerp(r.lShoulderX, -62.0f, hit);
            r.rShoulderX = Lerp(r.rShoulderX, -62.0f, hit);
            r.lHipX = Lerp(r.lHipX, 36.0f, hit);
            r.rHipX = Lerp(r.rHipX, 32.0f, hit);
            r.lKneeX = Lerp(r.lKneeX, 64.0f, hit);
            r.rKneeX = Lerp(r.rKneeX, 64.0f, hit);
            break;
        }

        case SpecialKind::WallSlam:
            UpdateGrabbedPose(r, t);
            r.torsoPitchX = Lerp(r.torsoPitchX, -26.0f, hit);
            r.headPitch = Lerp(r.headPitch, -30.0f, hit);
            r.bodyBobY = Lerp(r.bodyBobY, -0.20f, hit);
            r.lShoulderX = Lerp(r.lShoulderX, -54.0f, hit);
            r.rShoulderX = Lerp(r.rShoulderX, -54.0f, hit);
            r.lKneeX = Lerp(r.lKneeX, 58.0f, hit);
            r.rKneeX = Lerp(r.rKneeX, 58.0f, hit);
            break;

        case SpecialKind::ArmBreak:
            r.torsoPitchX = Lerp(0.0f, 58.0f, hit);
            r.torsoTwistY = Lerp(-20.0f, 44.0f, hit);
            r.headPitch = Lerp(0.0f, 34.0f, hit);
            r.bodyBobY = Lerp(0.0f, -0.46f, hit);
            r.lShoulderX = Lerp(-60.0f, -142.0f, hit);
            r.lElbowX = Lerp(-85.0f, -6.0f, hit);
            r.lShoulderZ = Lerp(15.0f, 52.0f, hit);
            r.rShoulderX = Lerp(-45.0f, -8.0f, hit);
            r.lHipX = Lerp(-15.0f, 42.0f, hit);
            r.rHipX = Lerp(12.0f, 48.0f, hit);
            r.lKneeX = Lerp(20.0f, 76.0f, hit);
            r.rKneeX = Lerp(20.0f, 76.0f, hit);
            break;

        default:
            break;
        }
    }

    void ChangeState(Robot& r, RobotActionState newState, float duration = 0.0f)
    {
        r.state = newState;
        r.stateTimer = 0.0f;
        r.stateDuration = duration;
    }

    void BeginAttackStep(Robot& r, int type, int step)
    {
        ResetCombatModifiers(r);
        r.attackType = type;
        r.comboStep = step;
        r.comboQueued = false;
        r.queuedAttackType = 0;
        r.queuedComboStep = 0;
        r.finishQueued = false;
        r.isAttackActive = false;
        r.attackHitDealt = false;

        if (type == 1)
        {
            if (step == 1)      ChangeState(r, RobotActionState::Attack, 0.30f); // 1타: 왼손 잽
            else if (step == 2) ChangeState(r, RobotActionState::Attack, 0.40f); // 2타: 오른손 스트레이트
            else if (step == 3) ChangeState(r, RobotActionState::Attack, 0.56f); // 3타: 오른손 어퍼컷
            else                ChangeState(r, RobotActionState::Attack, 0.58f); // 4타: 360도 스피닝 백피스트
        }
        else if (type == 2)
        {
            if (step == 1)      ChangeState(r, RobotActionState::Attack, 0.52f); // 1타: 오른발 돌려차기
            else if (step == 2) ChangeState(r, RobotActionState::Attack, 0.62f); // 2타: 360도 회전 하이킥
            else                ChangeState(r, RobotActionState::Attack, 0.68f); // 3타: 도약 왼발 내려찍기
        }
        else if (type == 3)
        {
            ChangeState(r, RobotActionState::Attack, groundKickSec);             // 다운 추격타
        }
        else if (type == 4)
        {
            ChangeState(r, RobotActionState::Attack, finishBlowSec);             // 피니쉬 블로우 앞차기
        }
        else if (type == 5)
        {
            ChangeState(r, RobotActionState::Attack, heavySwingSec);             // 큰 휘두르기 (적 전용)
        }
        else if (type == 6)
        {
            ChangeState(r, RobotActionState::Attack, 0.66f);                     // 파생 강공격: 도약 양손 해머 슬램
        }
        else
        {
            if (step == 1)      ChangeState(r, RobotActionState::Attack, 0.54f); // 스웨이 파생 1: 숄더 태클
            else                ChangeState(r, RobotActionState::Attack, 0.78f); // 스웨이 파생 2: 점핑 드롭킥
        }
    }

    void UpdateIdleAndWalkPose(Robot& r, const glm::vec2& moveInput, float dt)
    {
        ResetCombatModifiers(r);

        if (!r.onGround)
        {
            r.bodyBobY = 0.0f;
            r.torsoTwistY = -15.0f;
            r.torsoPitchX = 10.0f;
            r.headYaw = 15.0f;
            r.lShoulderX = -110.0f; r.lShoulderZ = 25.0f;  r.lElbowX = -65.0f;
            r.rShoulderX = -100.0f; r.rShoulderZ = -25.0f; r.rElbowX = -75.0f;
            r.lHipX = -45.0f; r.lKneeX = 70.0f; r.lAnkleX = 15.0f;
            r.rHipX = -25.0f; r.rKneeX = 55.0f; r.rAnkleX = 15.0f;
            return;
        }

        r.idlePhase += dt * 4.5f;
        const float bob = std::sin(r.idlePhase);

        const float idleBobY = bob * 0.02f;
        const float idleTorsoTwist = -20.0f;
        const float idleLShX = -60.0f - bob * 3.0f;
        const float idleLElbX = -85.0f + bob * 3.0f;
        const float idleRShX = -45.0f + bob * 3.0f;
        const float idleRElbX = -100.0f - bob * 3.0f;

        const float swing = std::sin(r.walkPhase);
        const float bounce = std::fabs(std::cos(r.walkPhase));
        const float w = glm::clamp(r.walkAmount, 0.0f, 1.0f);

        const float walkPitch = (moveInput.y < -0.1f) ? -5.0f : 8.0f;
        const float walkTorsoTwist = -10.0f + swing * 12.0f;

        r.bodyBobY = Lerp(idleBobY, bounce * 0.04f, w);
        r.torsoPitchX = Lerp(0.0f, walkPitch, w);
        r.torsoTwistY = Lerp(idleTorsoTwist, walkTorsoTwist, w);
        r.headYaw = -r.torsoTwistY;

        r.lShoulderX = Lerp(idleLShX, -55.0f + swing * 20.0f, w);
        r.lShoulderZ = 15.0f;
        r.lElbowX = Lerp(idleLElbX, -85.0f, w);

        r.rShoulderX = Lerp(idleRShX, -45.0f - swing * 20.0f, w);
        r.rShoulderZ = -15.0f;
        r.rElbowX = Lerp(idleRElbX, -95.0f, w);

        const float walkLHip = -swing * 35.0f;
        const float walkRHip = swing * 35.0f;
        const float walkLKnee = (swing < 0.0f) ? -swing * 35.0f : 10.0f;
        const float walkRKnee = (swing > 0.0f) ? swing * 35.0f : 10.0f;

        r.lHipX = Lerp(-15.0f, walkLHip, w);
        r.lKneeX = Lerp(20.0f, walkLKnee, w);
        r.lAnkleX = Lerp(-5.0f, 0.0f, w);

        r.rHipX = Lerp(12.0f, walkRHip, w);
        r.rKneeX = Lerp(20.0f, walkRKnee, w);
        r.rAnkleX = Lerp(-8.0f, 0.0f, w);
    }

    // ---- 스웨이(회피) ----
    const float swayDuration = 0.38f;
    const float swayDistance = 2.00f;
    const float swayInvulStart = 0.06f;
    const float swayInvulEnd = 0.62f;
    const float swayCooldown = 0.26f;

    void UpdateDodgePose(Robot& r, float t)
    {
        const float s = (t < 0.45f) ? EaseOut(t / 0.45f)
            : 1.0f - EaseIn((t - 0.45f) / 0.55f);

        const float fwd = r.dodgeLocal.y;
        const float side = r.dodgeLocal.x;
        const float sideAbs = std::fabs(side);

        r.bodyBobY = Lerp(0.0f, -0.16f, s);

        r.torsoPitchX = Lerp(0.0f, 26.0f * fwd + 8.0f * sideAbs, s);
        r.torsoRollZ = Lerp(0.0f, 26.0f * side, s);
        r.torsoTwistY = Lerp(-20.0f, -20.0f + 28.0f * side, s);
        r.headYaw = -r.torsoTwistY;
        r.headPitch = Lerp(0.0f, -10.0f * fwd, s);

        r.lShoulderX = Lerp(-60.0f, -90.0f, s);
        r.rShoulderX = Lerp(-45.0f, -80.0f, s);
        r.lElbowX = Lerp(-85.0f, -98.0f, s);
        r.rElbowX = Lerp(-100.0f, -108.0f, s);

        r.lHipX = Lerp(-15.0f, -15.0f - 36.0f * fwd, s);
        r.rHipX = Lerp(12.0f, 12.0f + 36.0f * fwd, s);
        r.lKneeX = Lerp(20.0f, 46.0f, s);
        r.rKneeX = Lerp(20.0f, 46.0f, s);
        r.lHipZ = Lerp(0.0f, 20.0f * side, s);
        r.rHipZ = Lerp(0.0f, 20.0f * side, s);
    }

    void UpdateAttackPose(Robot& r, float dt)
    {
        const float t = r.stateTimer / r.stateDuration;

        if (r.attackType == 1)
        {
            if (r.comboStep == 1)
            {
                // [펀치 1타: 빠른 왼손 잽]
                if (t < 0.20f)
                {
                    const float s = EaseIn(t / 0.20f);
                    r.isAttackActive = false;
                    r.torsoTwistY = Lerp(-20.0f, -5.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.lShoulderX = Lerp(-60.0f, -45.0f, s);
                    r.lElbowX = Lerp(-85.0f, -105.0f, s);
                }
                else if (t < 0.55f)
                {
                    const float s = EaseOutQuart((t - 0.20f) / 0.35f);
                    r.isAttackActive = true;
                    if (!r.attackFromGrab) StepForward(r, 2.5f * (1.0f - s), dt);
                    r.bodyBobY = Lerp(0.0f, -0.04f, s);
                    r.torsoTwistY = Lerp(-5.0f, -42.0f, s);
                    r.torsoPitchX = Lerp(0.0f, 8.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.lShoulderX = Lerp(-45.0f, -92.0f, s);
                    r.lShoulderZ = Lerp(15.0f, 0.0f, s);
                    r.lElbowX = Lerp(-105.0f, 0.0f, s);
                    r.lFistScale = Lerp(1.0f, 1.35f, std::sin(s * 3.14159f));
                    r.rShoulderX = Lerp(-45.0f, -55.0f, s);
                    r.lHipX = Lerp(-15.0f, -28.0f, s); r.lKneeX = Lerp(20.0f, 35.0f, s);
                }
                else
                {
                    const float s = EaseIn((t - 0.55f) / 0.45f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(-0.04f, 0.0f, s);
                    r.torsoTwistY = Lerp(-42.0f, -20.0f, s);
                    r.torsoPitchX = Lerp(8.0f, 0.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.lShoulderX = Lerp(-92.0f, -60.0f, s);
                    r.lShoulderZ = Lerp(0.0f, 15.0f, s);
                    r.lElbowX = Lerp(0.0f, -85.0f, s);
                    r.lFistScale = 1.0f;
                    r.lHipX = Lerp(-28.0f, -15.0f, s); r.lKneeX = Lerp(35.0f, 20.0f, s);
                }
            }
            else if (r.comboStep == 2)
            {
                // [펀치 2타: 허리 실은 오른손 스트레이트]
                if (t < 0.25f)
                {
                    const float s = EaseIn(t / 0.25f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(0.0f, -0.07f, s);
                    r.torsoTwistY = Lerp(-25.0f, -52.0f, s);
                    r.torsoRollZ = Lerp(0.0f, 8.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.rShoulderX = Lerp(-45.0f, 20.0f, s);
                    r.rElbowX = Lerp(-100.0f, -120.0f, s);
                    r.lShoulderX = Lerp(-60.0f, -75.0f, s);
                }
                else if (t < 0.58f)
                {
                    const float s = EaseOutQuart((t - 0.25f) / 0.33f);
                    r.isAttackActive = true;
                    if (!r.attackFromGrab) StepForward(r, 4.2f * (1.0f - s), dt);
                    r.bodyBobY = Lerp(-0.07f, -0.11f, s);
                    r.pelvisTwistY = Lerp(-10.0f, 20.0f, s);
                    r.torsoTwistY = Lerp(-52.0f, 42.0f, s);
                    r.torsoPitchX = Lerp(0.0f, 16.0f, s);
                    r.torsoRollZ = Lerp(8.0f, -10.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.rShoulderX = Lerp(20.0f, -95.0f, s);
                    r.rShoulderZ = Lerp(-15.0f, 5.0f, s);
                    r.rElbowX = Lerp(-120.0f, 0.0f, s);
                    r.rFistScale = Lerp(1.0f, 1.48f, std::sin(s * 3.14159f));
                    r.lShoulderX = Lerp(-75.0f, 10.0f, s);
                    r.lElbowX = Lerp(-85.0f, -110.0f, s);
                    r.lHipX = Lerp(-15.0f, -35.0f, s); r.lKneeX = Lerp(20.0f, 45.0f, s);
                    r.rHipX = Lerp(12.0f, 35.0f, s);   r.rKneeX = Lerp(20.0f, 15.0f, s);
                }
                else
                {
                    const float s = EaseIn((t - 0.58f) / 0.42f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(-0.11f, 0.0f, s);
                    r.pelvisTwistY = Lerp(20.0f, 0.0f, s);
                    r.torsoTwistY = Lerp(42.0f, -20.0f, s);
                    r.torsoPitchX = Lerp(16.0f, 0.0f, s);
                    r.torsoRollZ = Lerp(-10.0f, 0.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.rShoulderX = Lerp(-95.0f, -45.0f, s);
                    r.rShoulderZ = Lerp(5.0f, -15.0f, s);
                    r.rElbowX = Lerp(0.0f, -100.0f, s);
                    r.rFistScale = 1.0f;
                    r.lShoulderX = Lerp(10.0f, -60.0f, s);
                    r.lElbowX = Lerp(-110.0f, -85.0f, s);
                    r.lHipX = Lerp(-35.0f, -15.0f, s); r.lKneeX = Lerp(45.0f, 20.0f, s);
                    r.rHipX = Lerp(35.0f, 12.0f, s);   r.rKneeX = Lerp(15.0f, 20.0f, s);
                }
            }
            else if (r.comboStep == 3)
            {
                // [펀치 3타: 웅크렸다 솟구치는 오른손 어퍼컷]
                if (t < 0.30f)
                {
                    const float s = EaseIn(t / 0.30f);
                    r.isAttackActive = false;
                    if (!r.attackFromGrab) StepForward(r, 3.0f, dt);
                    r.bodyBobY = Lerp(0.0f, -0.22f, s);
                    r.torsoPitchX = Lerp(0.0f, 28.0f, s);
                    r.torsoTwistY = Lerp(-20.0f, -55.0f, s);
                    r.torsoRollZ = Lerp(0.0f, 18.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.rShoulderX = Lerp(-45.0f, 35.0f, s);
                    r.rShoulderZ = Lerp(-15.0f, -24.0f, s);
                    r.rElbowX = Lerp(-100.0f, -75.0f, s);
                    r.lShoulderX = Lerp(-60.0f, -35.0f, s);
                    r.rHipX = Lerp(12.0f, -42.0f, s);  r.rKneeX = Lerp(20.0f, 78.0f, s);
                    r.lHipX = Lerp(-15.0f, -45.0f, s); r.lKneeX = Lerp(20.0f, 78.0f, s);
                }
                else if (t < 0.62f)
                {
                    const float raw = glm::clamp((t - 0.30f) / 0.20f, 0.0f, 1.0f);
                    const float s = EaseOutBack(raw);
                    const float sClamp = glm::clamp(s, 0.0f, 1.0f);
                    const float hold = glm::clamp((t - 0.50f) / 0.12f, 0.0f, 1.0f);
                    r.isAttackActive = true;
                    if (!r.attackFromGrab) StepForward(r, 3.8f * (1.0f - sClamp) + 1.6f * hold, dt);
                    r.bodyBobY = Lerp(-0.22f, 0.14f, s);
                    r.pelvisTwistY = Lerp(-10.0f, 10.0f, sClamp);
                    r.torsoPitchX = Lerp(28.0f, -7.0f, s);
                    r.torsoTwistY = Lerp(-55.0f, 5.0f, sClamp);
                    r.torsoRollZ = Lerp(18.0f, -15.0f, sClamp);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.headPitch = Lerp(10.0f, -18.0f, sClamp);
                    r.rShoulderX = Lerp(35.0f, -95.0f, s);
                    r.rShoulderZ = Lerp(-24.0f, 20.0f, sClamp);
                    r.rElbowX = Lerp(-75.0f, -2.0f, sClamp);
                    r.rFistScale = Lerp(1.0f, 1.60f, std::sin(sClamp * 3.14159f));
                    r.lShoulderX = Lerp(-35.0f, 25.0f, sClamp);
                    r.rHipX = Lerp(-42.0f, 15.0f, sClamp);  r.rKneeX = Lerp(78.0f, 5.0f, sClamp);
                    r.lHipX = Lerp(-45.0f, -10.0f, sClamp); r.lKneeX = Lerp(78.0f, 5.0f, sClamp);
                }
                else
                {
                    const float s = EaseIn((t - 0.62f) / 0.38f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(0.14f, 0.0f, s);
                    r.pelvisTwistY = Lerp(10.0f, 0.0f, s);
                    r.torsoPitchX = Lerp(-7.0f, 0.0f, s);
                    r.torsoTwistY = Lerp(5.0f, -20.0f, s);
                    r.torsoRollZ = Lerp(-15.0f, 0.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.headPitch = Lerp(-18.0f, 0.0f, s);
                    r.rShoulderX = Lerp(-95.0f, -45.0f, s);
                    r.rShoulderZ = Lerp(20.0f, -15.0f, s);
                    r.rElbowX = Lerp(-2.0f, -100.0f, s);
                    r.rFistScale = 1.0f;
                    r.lShoulderX = Lerp(25.0f, -60.0f, s);
                    r.rHipX = Lerp(15.0f, 12.0f, s);   r.rKneeX = Lerp(5.0f, 20.0f, s);
                    r.lHipX = Lerp(-10.0f, -15.0f, s); r.lKneeX = Lerp(5.0f, 20.0f, s);
                }
            }
            else
            {
                // [펀치 4타: 360도 스피닝 백피스트 (왼손 회전 뒷주먹)]
                if (t < 0.24f)
                {
                    const float s = EaseIn(t / 0.24f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(0.0f, -0.10f, s);
                    r.spinYawOffset = Lerp(0.0f, -25.0f, s);
                    r.torsoTwistY = Lerp(-20.0f, -40.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.lShoulderX = Lerp(-60.0f, -70.0f, s);
                    r.lShoulderZ = Lerp(15.0f, -10.0f, s);
                    r.lElbowX = Lerp(-85.0f, -110.0f, s);
                    r.rShoulderX = Lerp(-45.0f, -50.0f, s);
                    r.rElbowX = Lerp(-100.0f, -115.0f, s);
                }
                else if (t < 0.68f)
                {
                    const float s = EaseOutQuart((t - 0.24f) / 0.44f);
                    const float arc = std::sin(s * 3.14159f);
                    r.isAttackActive = (t >= 0.30f && t < 0.62f);
                    StepForward(r, 4.5f * (1.0f - s), dt);
                    r.bodyBobY = Lerp(-0.10f, -0.04f, s);
                    r.spinYawOffset = Lerp(-25.0f, 360.0f, s);
                    r.torsoTwistY = Lerp(-40.0f, -30.0f, s);
                    r.torsoPitchX = Lerp(0.0f, 12.0f, s);
                    r.torsoRollZ = Lerp(0.0f, 15.0f, s);
                    r.headYaw = 0.0f;
                    r.lShoulderX = Lerp(-70.0f, -20.0f, s);
                    r.lShoulderZ = Lerp(-10.0f, 88.0f, s);
                    r.lElbowX = Lerp(-110.0f, -5.0f, s);
                    r.lFistScale = Lerp(1.0f, 1.65f, arc);
                    r.lHipX = Lerp(-15.0f, -22.0f, s); r.lKneeX = Lerp(20.0f, 32.0f, s);
                    r.rHipX = Lerp(12.0f, 25.0f, s);   r.rKneeX = Lerp(20.0f, 28.0f, s);
                }
                else
                {
                    const float s = EaseIn((t - 0.68f) / 0.32f);
                    r.isAttackActive = false;
                    r.spinYawOffset = 360.0f;
                    r.bodyBobY = Lerp(-0.04f, 0.0f, s);
                    r.torsoTwistY = Lerp(-30.0f, -20.0f, s);
                    r.torsoPitchX = Lerp(12.0f, 0.0f, s);
                    r.torsoRollZ = Lerp(15.0f, 0.0f, s);
                    r.headYaw = Lerp(0.0f, 20.0f, s);
                    r.lShoulderX = Lerp(-20.0f, -60.0f, s);
                    r.lShoulderZ = Lerp(88.0f, 15.0f, s);
                    r.lElbowX = Lerp(-5.0f, -85.0f, s);
                    r.lFistScale = 1.0f;
                    r.rShoulderX = Lerp(-50.0f, -45.0f, s);
                    r.rElbowX = Lerp(-115.0f, -100.0f, s);
                    r.lHipX = Lerp(-22.0f, -15.0f, s); r.lKneeX = Lerp(32.0f, 20.0f, s);
                    r.rHipX = Lerp(25.0f, 12.0f, s);   r.rKneeX = Lerp(28.0f, 20.0f, s);
                }
            }
        }
        else if (r.attackType == 2)
        {
            if (r.comboStep == 1)
            {
                // [킥 1타: 오른발 돌려차기]
                if (t < 0.26f)
                {
                    const float s = EaseIn(t / 0.26f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(0.0f, -0.07f, s);
                    r.pelvisTwistY = Lerp(0.0f, -26.0f, s);
                    r.torsoTwistY = Lerp(-20.0f, -25.0f, s);
                    r.torsoRollZ = Lerp(0.0f, -28.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.rHipZ = Lerp(0.0f, -68.0f, s);
                    r.rHipX = Lerp(12.0f, -38.0f, s);
                    r.rKneeX = Lerp(20.0f, 112.0f, s);
                    r.lHipX = Lerp(-15.0f, -10.0f, s); r.lKneeX = Lerp(20.0f, 35.0f, s);
                }
                else if (t < 0.58f)
                {
                    const float s = EaseOutQuart((t - 0.26f) / 0.32f);
                    r.isAttackActive = true;
                    if (!r.attackFromGrab) StepForward(r, 2.8f * (1.0f - s), dt);
                    r.bodyBobY = Lerp(-0.07f, -0.02f, s);
                    r.pelvisTwistY = Lerp(-26.0f, 52.0f, s);
                    r.torsoTwistY = Lerp(-25.0f, 10.0f, s);
                    r.torsoPitchX = Lerp(0.0f, -12.0f, s);
                    r.torsoRollZ = Lerp(-28.0f, -36.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY) * 0.85f;
                    r.rHipZ = Lerp(-68.0f, -92.0f, s);
                    r.rHipX = Lerp(-38.0f, -35.0f, s);
                    r.rKneeX = Lerp(112.0f, 0.0f, s);
                    r.rAnkleX = Lerp(-8.0f, 35.0f, s);
                    r.rFootScale = Lerp(1.0f, 1.55f, std::sin(s * 3.14159f));
                    r.rShoulderZ = Lerp(-15.0f, -55.0f, s); r.rShoulderX = Lerp(-45.0f, 15.0f, s);
                    r.lShoulderZ = Lerp(15.0f, 45.0f, s);   r.lShoulderX = Lerp(-60.0f, -20.0f, s);
                    r.lKneeX = Lerp(35.0f, 18.0f, s);
                }
                else
                {
                    const float s = EaseIn((t - 0.58f) / 0.42f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(-0.02f, 0.0f, s);
                    r.pelvisTwistY = Lerp(52.0f, 0.0f, s);
                    r.torsoTwistY = Lerp(10.0f, -20.0f, s);
                    r.torsoPitchX = Lerp(-12.0f, 0.0f, s);
                    r.torsoRollZ = Lerp(-36.0f, 0.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.rHipZ = Lerp(-92.0f, 0.0f, s);
                    r.rHipX = Lerp(-35.0f, 12.0f, s);
                    r.rKneeX = Lerp(0.0f, 20.0f, s);
                    r.rAnkleX = Lerp(35.0f, -8.0f, s);
                    r.rFootScale = 1.0f;
                    r.rShoulderZ = Lerp(-55.0f, -15.0f, s); r.rShoulderX = Lerp(15.0f, -45.0f, s);
                    r.lShoulderZ = Lerp(45.0f, 15.0f, s);   r.lShoulderX = Lerp(-20.0f, -60.0f, s);
                    r.lHipX = Lerp(-10.0f, -15.0f, s); r.lKneeX = Lerp(18.0f, 20.0f, s);
                }
            }
            else if (r.comboStep == 2)
            {
                // [킥 2타: 360도 회전 하이킥]
                if (t < 0.22f)
                {
                    const float s = EaseIn(t / 0.22f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(0.0f, -0.11f, s);
                    r.spinYawOffset = Lerp(0.0f, -25.0f, s);
                    r.torsoTwistY = Lerp(-20.0f, -40.0f, s);
                    r.lKneeX = Lerp(20.0f, 45.0f, s);
                    r.rKneeX = Lerp(20.0f, 70.0f, s);
                }
                else if (t < 0.68f)
                {
                    const float s = EaseOutQuart((t - 0.22f) / 0.46f);
                    const float arc = std::sin(s * 3.14159f);
                    r.isAttackActive = true;
                    StepForward(r, 3.5f * (1.0f - s), dt);
                    r.bodyBobY = Lerp(-0.11f, 0.08f, arc);
                    r.spinYawOffset = Lerp(-25.0f, 360.0f, std::pow(s, 2.36f));
                    r.torsoTwistY = Lerp(-40.0f, 20.0f, s);
                    r.torsoRollZ = Lerp(0.0f, -40.0f, arc);
                    r.torsoPitchX = Lerp(0.0f, -14.0f, arc);
                    r.headYaw = 0.0f;
                    r.rHipZ = Lerp(-20.0f, -98.0f, arc);
                    r.rHipX = Lerp(-20.0f, -42.0f, arc);
                    r.rKneeX = Lerp(70.0f, 0.0f, EaseOut(s));
                    r.rAnkleX = Lerp(0.0f, 35.0f, s);
                    r.rFootScale = Lerp(1.0f, 1.65f, arc);
                    r.rShoulderZ = Lerp(-15.0f, -70.0f, arc);
                    r.lShoulderZ = Lerp(15.0f, 70.0f, arc);
                    r.rElbowX = Lerp(-100.0f, -30.0f, arc);
                    r.lElbowX = Lerp(-85.0f, -30.0f, arc);
                }
                else
                {
                    const float s = EaseIn((t - 0.68f) / 0.32f);
                    r.isAttackActive = false;
                    r.spinYawOffset = 360.0f;
                    r.bodyBobY = Lerp(r.bodyBobY, 0.0f, s);
                    r.torsoTwistY = Lerp(20.0f, -20.0f, s);
                    r.torsoRollZ = Lerp(r.torsoRollZ, 0.0f, s);
                    r.torsoPitchX = Lerp(r.torsoPitchX, 0.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.rHipZ = Lerp(r.rHipZ, 0.0f, s);
                    r.rHipX = Lerp(r.rHipX, 12.0f, s);
                    r.rKneeX = Lerp(r.rKneeX, 20.0f, s);
                    r.rAnkleX = Lerp(35.0f, -8.0f, s);
                    r.rFootScale = 1.0f;
                    r.rShoulderZ = Lerp(r.rShoulderZ, -15.0f, s);
                    r.lShoulderZ = Lerp(r.lShoulderZ, 15.0f, s);
                    r.rElbowX = Lerp(r.rElbowX, -100.0f, s);
                    r.lElbowX = Lerp(r.lElbowX, -85.0f, s);
                    r.lKneeX = Lerp(45.0f, 20.0f, s);
                }
            }
            else
            {
                // [킥 3타: 도약 왼발 내려찍기 (Jumping Axe Kick)]
                if (t < 0.22f)
                {
                    const float s = EaseIn(t / 0.22f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(0.0f, -0.22f, s);
                    r.torsoPitchX = Lerp(0.0f, 20.0f, s);
                    r.torsoTwistY = -20.0f;
                    r.headYaw = 20.0f;
                    r.lHipX = Lerp(-15.0f, -45.0f, s); r.lKneeX = Lerp(20.0f, 80.0f, s);
                    r.rHipX = Lerp(12.0f, -35.0f, s);  r.rKneeX = Lerp(20.0f, 75.0f, s);
                    r.lShoulderX = Lerp(-60.0f, 25.0f, s); r.lElbowX = Lerp(-85.0f, -60.0f, s);
                    r.rShoulderX = Lerp(-45.0f, 25.0f, s); r.rElbowX = Lerp(-100.0f, -60.0f, s);
                }
                else if (t < 0.50f)
                {
                    const float s = EaseOut((t - 0.22f) / 0.28f);
                    r.isAttackActive = false;
                    StepForward(r, 3.2f * (1.0f - s), dt);
                    r.bodyBobY = Lerp(-0.22f, 0.40f, s);
                    r.torsoPitchX = Lerp(20.0f, -24.0f, s);
                    r.torsoTwistY = Lerp(-20.0f, -10.0f, s);
                    r.torsoRollZ = Lerp(0.0f, 16.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.lHipX = Lerp(-45.0f, -148.0f, s);
                    r.lHipZ = Lerp(0.0f, 14.0f, s);
                    r.lKneeX = Lerp(80.0f, 8.0f, s);
                    r.lAnkleX = Lerp(-5.0f, 25.0f, s);
                    r.rHipX = Lerp(-35.0f, 15.0f, s); r.rKneeX = Lerp(75.0f, 60.0f, s);
                    r.lShoulderX = Lerp(25.0f, -95.0f, s); r.lShoulderZ = Lerp(15.0f, 58.0f, s);  r.lElbowX = Lerp(-60.0f, -40.0f, s);
                    r.rShoulderX = Lerp(25.0f, -95.0f, s); r.rShoulderZ = Lerp(-15.0f, -58.0f, s); r.rElbowX = Lerp(-60.0f, -40.0f, s);
                }
                else if (t < 0.72f)
                {
                    const float s = EaseOutQuart((t - 0.50f) / 0.22f);
                    r.isAttackActive = true;
                    r.bodyBobY = Lerp(0.40f, -0.14f, s);
                    r.torsoPitchX = Lerp(-24.0f, 26.0f, s);
                    r.torsoTwistY = Lerp(-10.0f, -25.0f, s);
                    r.torsoRollZ = Lerp(16.0f, -6.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.lHipX = Lerp(-148.0f, -20.0f, s);
                    r.lHipZ = Lerp(14.0f, 0.0f, s);
                    r.lKneeX = Lerp(8.0f, 12.0f, s);
                    r.lAnkleX = Lerp(25.0f, -25.0f, s);
                    r.lFootScale = Lerp(1.0f, 1.70f, std::sin(s * 3.14159f));
                    r.rHipX = Lerp(15.0f, 22.0f, s); r.rKneeX = Lerp(60.0f, 35.0f, s);
                    r.lShoulderX = Lerp(-95.0f, 30.0f, s); r.lShoulderZ = Lerp(58.0f, 25.0f, s);  r.lElbowX = Lerp(-40.0f, -30.0f, s);
                    r.rShoulderX = Lerp(-95.0f, 30.0f, s); r.rShoulderZ = Lerp(-58.0f, -25.0f, s); r.rElbowX = Lerp(-40.0f, -30.0f, s);
                }
                else
                {
                    const float s = EaseIn((t - 0.72f) / 0.28f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(-0.14f, 0.0f, s);
                    r.torsoPitchX = Lerp(26.0f, 0.0f, s);
                    r.torsoTwistY = Lerp(-25.0f, -20.0f, s);
                    r.torsoRollZ = Lerp(-6.0f, 0.0f, s);
                    r.headYaw = -r.torsoTwistY;
                    r.lHipX = Lerp(-20.0f, -15.0f, s); r.lKneeX = Lerp(12.0f, 20.0f, s); r.lAnkleX = Lerp(-25.0f, -5.0f, s);
                    r.lFootScale = 1.0f;
                    r.rHipX = Lerp(22.0f, 12.0f, s);   r.rKneeX = Lerp(35.0f, 20.0f, s);
                    r.lShoulderX = Lerp(30.0f, -60.0f, s); r.lShoulderZ = Lerp(25.0f, 15.0f, s);  r.lElbowX = Lerp(-30.0f, -85.0f, s);
                    r.rShoulderX = Lerp(30.0f, -45.0f, s); r.rShoulderZ = Lerp(-25.0f, -15.0f, s); r.rElbowX = Lerp(-30.0f, -100.0f, s);
                }
            }
        }
        else if (r.attackType == 3)
        {
            // [다운 추격타] 누워 있는 상대를 오른발로 낮게 찬다.
            if (t < 0.30f)
            {
                const float s = EaseOut(t / 0.30f);
                r.isAttackActive = false;
                StepForward(r, r.lungeSpeed, dt);

                r.bodyBobY = Lerp(0.0f, -0.04f, s);
                r.torsoPitchX = Lerp(0.0f, 12.0f, s);
                r.torsoTwistY = Lerp(-20.0f, -34.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(0.0f, 18.0f, s);
                r.rHipX = Lerp(12.0f, 46.0f, s);
                r.rKneeX = Lerp(20.0f, 78.0f, s);
                r.rAnkleX = Lerp(-8.0f, -18.0f, s);
                r.lHipX = Lerp(-15.0f, -6.0f, s);
                r.lKneeX = Lerp(20.0f, 14.0f, s);
                r.lShoulderX = Lerp(-60.0f, -74.0f, s);
                r.rShoulderX = Lerp(-45.0f, -16.0f, s);
            }
            else if (t < 0.50f)
            {
                const float s = EaseOutQuart((t - 0.30f) / 0.20f);
                r.isAttackActive = true;
                StepForward(r, 1.6f * (1.0f - s), dt);

                r.bodyBobY = Lerp(-0.04f, -0.10f, s);
                r.torsoPitchX = Lerp(12.0f, -10.0f, s);
                r.torsoTwistY = Lerp(-34.0f, 6.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(18.0f, 26.0f, s);
                r.rHipX = Lerp(46.0f, -68.0f, s);
                r.rKneeX = Lerp(78.0f, 4.0f, s);
                r.rAnkleX = Lerp(-18.0f, 30.0f, s);
                r.lHipX = Lerp(-6.0f, 16.0f, s);
                r.lKneeX = Lerp(14.0f, 22.0f, s);
                r.lShoulderX = Lerp(-74.0f, -30.0f, s);
                r.rShoulderX = Lerp(-16.0f, -62.0f, s);
                r.rFootScale = 1.0f + 1.8f * (s - s * s);
            }
            else if (t < 0.62f)
            {
                const float s = EaseOut((t - 0.50f) / 0.12f);
                r.isAttackActive = true;

                r.bodyBobY = -0.10f;
                r.torsoPitchX = Lerp(-10.0f, -14.0f, s);
                r.torsoTwistY = Lerp(6.0f, 10.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = 26.0f;
                r.rHipX = Lerp(-68.0f, -76.0f, s);
                r.rKneeX = Lerp(4.0f, 0.0f, s);
                r.rAnkleX = 30.0f;
                r.lHipX = Lerp(16.0f, 20.0f, s);
                r.lKneeX = 22.0f;
                r.lShoulderX = -30.0f;
                r.rShoulderX = -62.0f;
                r.rFootScale = Lerp(1.45f, 1.15f, s);
            }
            else
            {
                const float s = EaseIn((t - 0.62f) / 0.38f);
                r.isAttackActive = false;
                r.bodyBobY = Lerp(-0.10f, 0.0f, s);
                r.torsoPitchX = Lerp(-14.0f, 0.0f, s);
                r.torsoTwistY = Lerp(10.0f, -20.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(26.0f, 0.0f, s);
                r.rHipX = Lerp(-76.0f, 12.0f, s);
                r.rKneeX = Lerp(0.0f, 20.0f, s);
                r.rAnkleX = Lerp(30.0f, -8.0f, s);
                r.lHipX = Lerp(20.0f, -15.0f, s);
                r.lKneeX = Lerp(22.0f, 20.0f, s);
                r.lShoulderX = Lerp(-30.0f, -60.0f, s);
                r.rShoulderX = Lerp(-62.0f, -45.0f, s);
                r.rFootScale = Lerp(r.rFootScale, 1.0f, s);
            }
        }
        else if (r.attackType == 4)
        {
            // [피니쉬 블로우] 약공격(J) 3타 뒤에만 나가는 마무리 앞차기
            if (t < 0.30f)
            {
                const float s = EaseOut(t / 0.30f);
                r.isAttackActive = false;
                StepForward(r, 2.6f, dt);

                r.bodyBobY = Lerp(0.0f, 0.08f, s);
                r.torsoPitchX = Lerp(0.0f, -18.0f, s);
                r.torsoTwistY = Lerp(-20.0f, -10.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(0.0f, -6.0f, s);
                r.rHipX = Lerp(12.0f, -100.0f, s);
                r.rKneeX = Lerp(20.0f, 100.0f, s);
                r.rAnkleX = Lerp(-8.0f, -28.0f, s);
                r.lHipX = Lerp(-15.0f, -2.0f, s);
                r.lKneeX = Lerp(20.0f, 14.0f, s);
                r.lShoulderX = Lerp(-60.0f, -86.0f, s);
                r.lElbowX = Lerp(-85.0f, -104.0f, s);
                r.rShoulderX = Lerp(-45.0f, -18.0f, s);
                r.rElbowX = Lerp(-75.0f, -112.0f, s);
            }
            else if (t < 0.52f)
            {
                const float s = EaseOutQuart((t - 0.30f) / 0.22f);
                r.isAttackActive = true;
                StepForward(r, 2.0f * (1.0f - s), dt);

                r.bodyBobY = Lerp(0.08f, -0.02f, s);
                r.torsoPitchX = Lerp(-18.0f, 8.0f, s);
                r.torsoTwistY = Lerp(-10.0f, 4.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(-6.0f, 10.0f, s);
                r.rHipX = Lerp(-100.0f, -95.0f, s);
                r.rKneeX = Lerp(100.0f, 2.0f, s);
                r.rAnkleX = Lerp(-28.0f, 10.0f, s);
                r.lHipX = Lerp(-2.0f, 16.0f, s);
                r.lKneeX = Lerp(14.0f, 24.0f, s);
                r.lShoulderX = Lerp(-86.0f, -40.0f, s);
                r.lElbowX = Lerp(-104.0f, -70.0f, s);
                r.rShoulderX = Lerp(-18.0f, -74.0f, s);
                r.rElbowX = Lerp(-112.0f, -38.0f, s);
                r.rFootScale = 1.0f + 2.2f * (s - s * s);
            }
            else if (t < 0.64f)
            {
                const float s = EaseOut((t - 0.52f) / 0.12f);
                r.isAttackActive = true;

                r.bodyBobY = -0.02f;
                r.torsoPitchX = Lerp(8.0f, 14.0f, s);
                r.torsoTwistY = 4.0f;
                r.headYaw = -4.0f;
                r.headPitch = 10.0f;
                r.rHipX = Lerp(-95.0f, -102.0f, s);
                r.rKneeX = Lerp(2.0f, 0.0f, s);
                r.rAnkleX = 10.0f;
                r.lHipX = Lerp(16.0f, 20.0f, s);
                r.lKneeX = 24.0f;
                r.lShoulderX = -40.0f;
                r.lElbowX = -70.0f;
                r.rShoulderX = -74.0f;
                r.rElbowX = -38.0f;
                r.rFootScale = Lerp(1.55f, 1.20f, s);
            }
            else
            {
                const float s = EaseIn((t - 0.64f) / 0.36f);
                r.isAttackActive = false;

                r.bodyBobY = Lerp(-0.02f, 0.0f, s);
                r.torsoPitchX = Lerp(14.0f, 0.0f, s);
                r.torsoTwistY = Lerp(4.0f, -20.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(10.0f, 0.0f, s);
                r.rHipX = Lerp(-102.0f, 12.0f, s);
                r.rKneeX = Lerp(0.0f, 20.0f, s);
                r.rAnkleX = Lerp(10.0f, -8.0f, s);
                r.lHipX = Lerp(20.0f, -15.0f, s);
                r.lKneeX = Lerp(24.0f, 20.0f, s);
                r.lShoulderX = Lerp(-40.0f, -60.0f, s);
                r.lElbowX = Lerp(-70.0f, -85.0f, s);
                r.rShoulderX = Lerp(-74.0f, -45.0f, s);
                r.rElbowX = Lerp(-38.0f, -75.0f, s);
                r.rFootScale = Lerp(r.rFootScale, 1.0f, s);
            }
        }
        else if (r.attackType == 5)
        {
            // [큰 휘두르기] 적 전용 - 예고 동작이 큰 공격
            if (t < 0.48f)
            {
                const float s = EaseOut(t / 0.48f);
                r.isAttackActive = false;
                r.bodyBobY = Lerp(0.0f, -0.10f, s);
                r.pelvisTwistY = Lerp(0.0f, -22.0f, s);
                r.torsoTwistY = Lerp(-20.0f, -72.0f, s);
                r.torsoPitchX = Lerp(0.0f, -10.0f, s);
                r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                r.rShoulderX = Lerp(-45.0f, 58.0f, s);
                r.rShoulderZ = Lerp(-15.0f, -58.0f, s);
                r.rElbowX = Lerp(-100.0f, -18.0f, s);
                r.lShoulderX = Lerp(-60.0f, -96.0f, s);
                r.lElbowX = Lerp(-85.0f, -104.0f, s);
                r.rHipX = Lerp(12.0f, 26.0f, s);   r.rKneeX = Lerp(20.0f, 42.0f, s);
                r.lHipX = Lerp(-15.0f, -26.0f, s); r.lKneeX = Lerp(20.0f, 42.0f, s);
            }
            else if (t < 0.64f)
            {
                const float s = EaseOutQuart((t - 0.48f) / 0.16f);
                r.isAttackActive = true;
                StepForward(r, 2.4f * (1.0f - s), dt);
                r.bodyBobY = Lerp(-0.10f, -0.06f, s);
                r.pelvisTwistY = Lerp(-22.0f, 26.0f, s);
                r.torsoTwistY = Lerp(-72.0f, 46.0f, s);
                r.torsoPitchX = Lerp(-10.0f, 18.0f, s);
                r.torsoRollZ = Lerp(0.0f, -12.0f, s);
                r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                r.rShoulderX = Lerp(58.0f, -100.0f, s);
                r.rShoulderZ = Lerp(-58.0f, 8.0f, s);
                r.rElbowX = Lerp(-18.0f, -4.0f, s);
                r.rFistScale = Lerp(1.0f, 1.70f, std::sin(s * 3.14159f));
                r.lShoulderX = Lerp(-96.0f, -20.0f, s);
                r.rHipX = Lerp(26.0f, -14.0f, s);  r.rKneeX = Lerp(42.0f, 16.0f, s);
                r.lHipX = Lerp(-26.0f, 10.0f, s);  r.lKneeX = Lerp(42.0f, 16.0f, s);
            }
            else if (t < 0.76f)
            {
                const float s = (t - 0.64f) / 0.12f;
                r.isAttackActive = true;
                StepForward(r, 1.0f, dt);
                r.bodyBobY = -0.06f;
                r.pelvisTwistY = 26.0f;
                r.torsoTwistY = Lerp(46.0f, 52.0f, s);
                r.torsoPitchX = 18.0f;
                r.torsoRollZ = -12.0f;
                r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                r.rShoulderX = Lerp(-100.0f, -106.0f, s);
                r.rShoulderZ = Lerp(8.0f, 14.0f, s);
                r.rElbowX = -4.0f;
                r.rFistScale = Lerp(1.70f, 1.35f, s);
                r.lShoulderX = -20.0f;
                r.rHipX = -14.0f; r.rKneeX = 16.0f;
                r.lHipX = 10.0f;  r.lKneeX = 16.0f;
            }
            else
            {
                const float s = EaseIn((t - 0.76f) / 0.24f);
                r.isAttackActive = false;
                r.bodyBobY = Lerp(-0.06f, 0.0f, s);
                r.pelvisTwistY = Lerp(26.0f, 0.0f, s);
                r.torsoTwistY = Lerp(52.0f, -20.0f, s);
                r.torsoPitchX = Lerp(18.0f, 0.0f, s);
                r.torsoRollZ = Lerp(-12.0f, 0.0f, s);
                r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                r.rShoulderX = Lerp(-106.0f, -45.0f, s);
                r.rShoulderZ = Lerp(14.0f, -15.0f, s);
                r.rElbowX = Lerp(-4.0f, -100.0f, s);
                r.rFistScale = Lerp(1.35f, 1.0f, s);
                r.lShoulderX = Lerp(-20.0f, -60.0f, s);
                r.lElbowX = Lerp(-104.0f, -85.0f, s);
                r.rHipX = Lerp(-14.0f, 12.0f, s); r.rKneeX = Lerp(16.0f, 20.0f, s);
                r.lHipX = Lerp(10.0f, -15.0f, s); r.lKneeX = Lerp(16.0f, 20.0f, s);
            }
        }
        else if (r.attackType == 6)
        {
            // [파생 강공격: 도약 양손 해머 슬램 (Jump Double Hammer Slam)]
            if (t < 0.34f)
            {
                const float s = EaseOut(t / 0.34f);
                r.isAttackActive = false;
                StepForward(r, 4.0f * (1.0f - s), dt);
                r.bodyBobY = Lerp(0.0f, 0.36f, s);
                r.torsoPitchX = Lerp(0.0f, -28.0f, s);
                r.torsoTwistY = Lerp(-20.0f, 0.0f, s);
                r.headYaw = Lerp(20.0f, 0.0f, s);
                r.headPitch = Lerp(0.0f, -18.0f, s);
                r.lShoulderX = Lerp(-60.0f, -155.0f, s); r.lShoulderZ = Lerp(15.0f, -12.0f, s); r.lElbowX = Lerp(-85.0f, -25.0f, s);
                r.rShoulderX = Lerp(-45.0f, -155.0f, s); r.rShoulderZ = Lerp(-15.0f, 12.0f, s); r.rElbowX = Lerp(-100.0f, -25.0f, s);
                r.lHipX = Lerp(-15.0f, -35.0f, s); r.lKneeX = Lerp(20.0f, 75.0f, s);
                r.rHipX = Lerp(12.0f, -25.0f, s);  r.rKneeX = Lerp(20.0f, 70.0f, s);
            }
            else if (t < 0.62f)
            {
                const float s = EaseOutQuart((t - 0.34f) / 0.28f);
                const float impact = std::sin(s * 3.14159f);
                r.isAttackActive = true;
                StepForward(r, 2.5f * (1.0f - s), dt);
                r.bodyBobY = Lerp(0.36f, -0.24f, s);
                r.torsoPitchX = Lerp(-28.0f, 38.0f, s);
                r.torsoTwistY = 0.0f;
                r.headYaw = 0.0f;
                r.headPitch = Lerp(-18.0f, 15.0f, s);
                r.lShoulderX = Lerp(-155.0f, -82.0f, s); r.lShoulderZ = Lerp(-12.0f, -10.0f, s); r.lElbowX = Lerp(-25.0f, -15.0f, s);
                r.rShoulderX = Lerp(-155.0f, -82.0f, s); r.rShoulderZ = Lerp(12.0f, 10.0f, s);   r.rElbowX = Lerp(-25.0f, -15.0f, s);
                r.lFistScale = Lerp(1.0f, 1.65f, impact);
                r.rFistScale = Lerp(1.0f, 1.65f, impact);
                r.lHipX = Lerp(-35.0f, -42.0f, s); r.lKneeX = Lerp(75.0f, 65.0f, s);
                r.rHipX = Lerp(-25.0f, 25.0f, s);  r.rKneeX = Lerp(70.0f, 45.0f, s);
            }
            else
            {
                const float s = EaseIn((t - 0.62f) / 0.38f);
                r.isAttackActive = false;
                r.bodyBobY = Lerp(-0.24f, 0.0f, s);
                r.torsoPitchX = Lerp(38.0f, 0.0f, s);
                r.torsoTwistY = Lerp(0.0f, -20.0f, s);
                r.headYaw = Lerp(0.0f, 20.0f, s);
                r.headPitch = Lerp(15.0f, 0.0f, s);
                r.lShoulderX = Lerp(-82.0f, -60.0f, s); r.lShoulderZ = Lerp(-10.0f, 15.0f, s); r.lElbowX = Lerp(-15.0f, -85.0f, s);
                r.rShoulderX = Lerp(-82.0f, -45.0f, s); r.rShoulderZ = Lerp(10.0f, -15.0f, s); r.rElbowX = Lerp(-15.0f, -100.0f, s);
                r.lFistScale = 1.0f;
                r.rFistScale = 1.0f;
                r.lHipX = Lerp(-42.0f, -15.0f, s); r.lKneeX = Lerp(65.0f, 20.0f, s);
                r.rHipX = Lerp(25.0f, 12.0f, s);   r.rKneeX = Lerp(45.0f, 20.0f, s);
            }
        }
        else if (r.attackType == 7)
        {
            if (r.comboStep == 1)
            {
                // [스웨이 파생 J: 숄더 태클 (Shoulder Tackle)]
                if (t < 0.20f)
                {
                    const float s = EaseIn(t / 0.20f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(0.0f, -0.22f, s);
                    r.pelvisTwistY = Lerp(0.0f, -12.0f, s);
                    r.torsoTwistY = Lerp(-20.0f, -25.0f, s);
                    r.torsoPitchX = Lerp(0.0f, 22.0f, s);
                    r.torsoRollZ = Lerp(0.0f, 10.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.headPitch = Lerp(0.0f, -10.0f, s);
                    r.rShoulderX = Lerp(-45.0f, -55.0f, s); r.rShoulderZ = Lerp(-15.0f, 15.0f, s); r.rElbowX = Lerp(-100.0f, -118.0f, s);
                    r.lShoulderX = Lerp(-60.0f, 20.0f, s);  r.lShoulderZ = Lerp(15.0f, 28.0f, s);  r.lElbowX = Lerp(-85.0f, -55.0f, s);
                    r.lHipX = Lerp(-15.0f, -40.0f, s); r.lKneeX = Lerp(20.0f, 68.0f, s);
                    r.rHipX = Lerp(12.0f, -25.0f, s);  r.rKneeX = Lerp(20.0f, 65.0f, s);
                }
                else if (t < 0.62f)
                {
                    const float s = EaseOutQuart((t - 0.20f) / 0.42f);
                    r.isAttackActive = (t >= 0.22f && t < 0.56f);
                    StepForward(r, 8.2f * (1.0f - s), dt);
                    r.bodyBobY = Lerp(-0.22f, -0.14f, s);
                    r.pelvisTwistY = Lerp(-12.0f, 24.0f, s);
                    r.torsoTwistY = Lerp(-25.0f, 62.0f, s);
                    r.torsoPitchX = Lerp(22.0f, 30.0f, s);
                    r.torsoRollZ = Lerp(10.0f, 16.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY) * 0.85f;
                    r.headPitch = Lerp(-10.0f, -18.0f, s);
                    r.rShoulderX = Lerp(-55.0f, -40.0f, s); r.rShoulderZ = Lerp(15.0f, 18.0f, s); r.rElbowX = Lerp(-118.0f, -125.0f, s);
                    r.lShoulderX = Lerp(20.0f, 48.0f, s);   r.lShoulderZ = Lerp(28.0f, 38.0f, s); r.lElbowX = Lerp(-55.0f, -35.0f, s);
                    r.lHipX = Lerp(-40.0f, 32.0f, s);  r.lKneeX = Lerp(68.0f, 24.0f, s);
                    r.rHipX = Lerp(-25.0f, -44.0f, s); r.rKneeX = Lerp(65.0f, 56.0f, s);
                }
                else
                {
                    const float s = EaseIn((t - 0.62f) / 0.38f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(-0.14f, 0.0f, s);
                    r.pelvisTwistY = Lerp(24.0f, 0.0f, s);
                    r.torsoTwistY = Lerp(62.0f, -20.0f, s);
                    r.torsoPitchX = Lerp(30.0f, 0.0f, s);
                    r.torsoRollZ = Lerp(16.0f, 0.0f, s);
                    r.headYaw = Lerp(-73.1f, 20.0f, s);
                    r.headPitch = Lerp(-18.0f, 0.0f, s);
                    r.rShoulderX = Lerp(-40.0f, -45.0f, s); r.rShoulderZ = Lerp(18.0f, -15.0f, s); r.rElbowX = Lerp(-125.0f, -100.0f, s);
                    r.lShoulderX = Lerp(48.0f, -60.0f, s);  r.lShoulderZ = Lerp(38.0f, 15.0f, s);  r.lElbowX = Lerp(-35.0f, -85.0f, s);
                    r.lHipX = Lerp(32.0f, -15.0f, s);  r.lKneeX = Lerp(24.0f, 20.0f, s);
                    r.rHipX = Lerp(-44.0f, 12.0f, s);  r.rKneeX = Lerp(56.0f, 20.0f, s);
                }
            }
            else
            {
                // [스웨이 파생 L: 점핑 드롭킥 (Jumping Dropkick)]
                if (t < 0.16f)
                {
                    const float s = EaseIn(t / 0.16f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(0.0f, -0.24f, s);
                    r.torsoPitchX = Lerp(0.0f, 22.0f, s);
                    r.torsoTwistY = Lerp(-20.0f, 0.0f, s);
                    r.headYaw = Lerp(20.0f, 0.0f, s);
                    r.headPitch = Lerp(0.0f, -10.0f, s);
                    r.lShoulderX = Lerp(-60.0f, 25.0f, s); r.lShoulderZ = Lerp(15.0f, 30.0f, s);  r.lElbowX = Lerp(-85.0f, -50.0f, s);
                    r.rShoulderX = Lerp(-45.0f, 25.0f, s); r.rShoulderZ = Lerp(-15.0f, -30.0f, s); r.rElbowX = Lerp(-100.0f, -50.0f, s);
                    r.lHipX = Lerp(-15.0f, -48.0f, s); r.lKneeX = Lerp(20.0f, 85.0f, s); r.lAnkleX = Lerp(-5.0f, -15.0f, s);
                    r.rHipX = Lerp(12.0f, -48.0f, s);  r.rKneeX = Lerp(20.0f, 85.0f, s); r.rAnkleX = Lerp(-8.0f, -15.0f, s);
                }
                else if (t < 0.56f)
                {
                    const float s = EaseOutQuart((t - 0.16f) / 0.40f);
                    const float arc = std::sin(s * 3.14159f);
                    r.isAttackActive = (t >= 0.22f && t < 0.54f);
                    StepForward(r, 7.6f * (1.0f - s * 0.45f), dt);
                    r.bodyBobY = Lerp(-0.24f, 0.36f, s);
                    r.torsoPitchX = Lerp(22.0f, -66.0f, s);
                    r.torsoTwistY = 0.0f;
                    r.headYaw = 0.0f;
                    r.headPitch = Lerp(-10.0f, 36.0f, s);
                    r.lShoulderX = Lerp(25.0f, 15.0f, s); r.lShoulderZ = Lerp(30.0f, 68.0f, s);   r.lElbowX = Lerp(-50.0f, -35.0f, s);
                    r.rShoulderX = Lerp(25.0f, 15.0f, s); r.rShoulderZ = Lerp(-30.0f, -68.0f, s); r.rElbowX = Lerp(-50.0f, -35.0f, s);
                    r.lHipX = Lerp(-48.0f, -88.0f, s); r.lKneeX = Lerp(85.0f, 4.0f, s); r.lAnkleX = Lerp(-15.0f, -25.0f, s);
                    r.rHipX = Lerp(-48.0f, -88.0f, s); r.rKneeX = Lerp(85.0f, 4.0f, s); r.rAnkleX = Lerp(-15.0f, -25.0f, s);
                    r.lFootScale = Lerp(1.0f, 1.65f, arc);
                    r.rFootScale = Lerp(1.0f, 1.65f, arc);
                }
                else if (t < 0.78f)
                {
                    const float s = EaseIn((t - 0.56f) / 0.22f);
                    r.isAttackActive = false;
                    r.lFootScale = 1.0f;
                    r.rFootScale = 1.0f;
                    r.bodyBobY = Lerp(0.36f, -0.26f, s);
                    r.torsoPitchX = Lerp(-66.0f, 24.0f, s);
                    r.headPitch = Lerp(36.0f, -8.0f, s);
                    r.lShoulderX = Lerp(15.0f, -40.0f, s); r.lShoulderZ = Lerp(68.0f, 32.0f, s);   r.lElbowX = Lerp(-35.0f, -70.0f, s);
                    r.rShoulderX = Lerp(15.0f, -35.0f, s); r.rShoulderZ = Lerp(-68.0f, -32.0f, s); r.rElbowX = Lerp(-35.0f, -75.0f, s);
                    r.lHipX = Lerp(-88.0f, -45.0f, s); r.lKneeX = Lerp(4.0f, 78.0f, s); r.lAnkleX = Lerp(-25.0f, -10.0f, s);
                    r.rHipX = Lerp(-88.0f, -35.0f, s); r.rKneeX = Lerp(4.0f, 72.0f, s); r.rAnkleX = Lerp(-25.0f, -10.0f, s);
                }
                else
                {
                    const float s = EaseOut((t - 0.78f) / 0.22f);
                    r.isAttackActive = false;
                    r.bodyBobY = Lerp(-0.26f, 0.0f, s);
                    r.torsoPitchX = Lerp(24.0f, 0.0f, s);
                    r.torsoTwistY = Lerp(0.0f, -20.0f, s);
                    r.headYaw = Lerp(0.0f, 20.0f, s);
                    r.headPitch = Lerp(-8.0f, 0.0f, s);
                    r.lShoulderX = Lerp(-40.0f, -60.0f, s); r.lShoulderZ = Lerp(32.0f, 15.0f, s);   r.lElbowX = Lerp(-70.0f, -85.0f, s);
                    r.rShoulderX = Lerp(-35.0f, -45.0f, s); r.rShoulderZ = Lerp(-32.0f, -15.0f, s); r.rElbowX = Lerp(-75.0f, -100.0f, s);
                    r.lHipX = Lerp(-45.0f, -15.0f, s); r.lKneeX = Lerp(78.0f, 20.0f, s); r.lAnkleX = Lerp(-10.0f, -5.0f, s);
                    r.rHipX = Lerp(-35.0f, 12.0f, s);  r.rKneeX = Lerp(72.0f, 20.0f, s); r.rAnkleX = Lerp(-10.0f, -8.0f, s);
                }
            }
        }
    }
}

const RobotPalette& PlayerPalette()
{
    static const RobotPalette p{
        glm::vec3(0.85f, 0.85f, 0.90f),
        glm::vec3(0.95f, 0.80f, 0.65f),
        glm::vec3(0.90f, 0.25f, 0.15f),
        glm::vec3(0.90f, 0.20f, 0.20f),
        glm::vec3(0.20f, 0.30f, 0.90f),
        glm::vec3(0.95f, 0.60f, 0.10f),
        glm::vec3(0.20f, 0.70f, 0.80f),
    };
    return p;
}

const RobotPalette& EnemyPalette()
{
    static const RobotPalette p{
        glm::vec3(0.30f, 0.28f, 0.36f),
        glm::vec3(0.42f, 0.36f, 0.44f),
        glm::vec3(0.95f, 0.85f, 0.20f),
        glm::vec3(0.55f, 0.16f, 0.42f),
        glm::vec3(0.30f, 0.14f, 0.50f),
        glm::vec3(0.24f, 0.22f, 0.30f),
        glm::vec3(0.18f, 0.17f, 0.24f),
    };
    return p;
}

void ResetRobot(Robot& r, const glm::vec3& pos, float yawDeg)
{
    r = Robot{};
    r.pos = pos;
    r.yawDeg = yawDeg;
}

glm::mat4 RobotRootMatrix(const Robot& r)
{
    glm::mat4 m{ 1.0f };
    m = glm::translate(m, r.pos);
    m = glm::rotate(m, glm::radians(r.yawDeg), glm::vec3(0.0f, 1.0f, 0.0f));
    return m;
}

glm::vec3 RobotForward(const Robot& r)
{
    const float yaw = glm::radians(r.yawDeg);
    return glm::vec3(std::sin(yaw), 0.0f, std::cos(yaw));
}

void StartRobotPunch(Robot& r)
{
    if (!r.onGround) return;

    // 스웨이(회피) 도중 펀치(J) 입력 -> 숄더 태클(type 7, step 1)로 즉시 파생
    if (r.state == RobotActionState::Dodge && r.stateDuration > 0.0f
        && (r.stateTimer / r.stateDuration >= 0.12f))
    {
        r.dodgeCooldown = swayCooldown;
        BeginAttackStep(r, 7, 1);
        return;
    }

    // 잡은 채로 때리기 : 왼팔로 붙들고 있으므로 오른손 2타(스트레이트) <-> 3타(어퍼컷) 순환
    if (r.state == RobotActionState::Grab && r.grabHoldRemain > 0.0f)
    {
        const int nextStep = (r.attackType == 1 && r.comboStep == 2) ? 3 : 2;
        r.attackFromGrab = true;
        BeginAttackStep(r, 1, nextStep);
        return;
    }

    if (r.state == RobotActionState::IdleMove)
    {
        const int nextStep = (r.attackType == 1 && r.comboWindowTimer > 0.0f) ? (r.comboStep % 4) + 1 : 1;
        BeginAttackStep(r, 1, nextStep);
    }
    else if (r.state == RobotActionState::Attack && r.attackType == 1)
    {
        const int maxStep = r.attackFromGrab ? 3 : 4;
        if (r.comboStep < maxStep && (r.stateTimer / r.stateDuration >= 0.38f))
        {
            r.comboQueued = true;
            r.queuedAttackType = 1;
            r.queuedComboStep = r.comboStep + 1;
        }
    }
}

void StartRobotHeavySwing(Robot& r)
{
    if (!r.onGround) return;
    if (r.state != RobotActionState::IdleMove) return;

    BeginAttackStep(r, 5, 1);
}

void StartRobotKick(Robot& r)
{
    if (!r.onGround) return;

    // 스웨이(회피) 도중 킥(L) 입력 -> 점핑 드롭킥(type 7, step 2)으로 즉시 파생
    if (r.state == RobotActionState::Dodge && r.stateDuration > 0.0f
        && (r.stateTimer / r.stateDuration >= 0.12f))
    {
        r.dodgeCooldown = swayCooldown;
        BeginAttackStep(r, 7, 2);
        return;
    }

    // 잡은 채로 차기 : 회전/도약 킥은 제외하고 1타(돌려차기)만 나간다
    if (r.state == RobotActionState::Grab && r.grabHoldRemain > 0.0f)
    {
        r.attackFromGrab = true;
        BeginAttackStep(r, 2, 1);
        return;
    }

    if (r.state == RobotActionState::IdleMove)
    {
        const int nextStep = (r.attackType == 2 && r.comboWindowTimer > 0.0f) ? (r.comboStep % 3) + 1 : 1;
        BeginAttackStep(r, 2, nextStep);
    }
    else if (r.state == RobotActionState::Attack && r.attackType == 2 && !r.attackFromGrab && r.comboStep < 3)
    {
        if (r.stateTimer / r.stateDuration >= 0.42f)
        {
            r.comboQueued = true;
            r.queuedAttackType = 2;
            r.queuedComboStep = r.comboStep + 1;
        }
    }
    // 펀치(J) 1~2타 도중 킥(L) 입력 -> 도약 양손 해머 슬램(type 6)으로 파생
    // (펀치 3타 뒤 L 은 TryFinishBlow 가 피니쉬 블로우(type 4)로 처리)
    else if (r.state == RobotActionState::Attack && r.attackType == 1
        && !r.attackFromGrab && !r.finishQueued && r.comboStep < 3)
    {
        if (r.stateTimer / r.stateDuration >= 0.35f)
        {
            r.comboQueued = true;
            r.queuedAttackType = 6;
            r.queuedComboStep = 1;
        }
    }
}

void StartRobotHeavySlam(Robot& r)
{
    if (!r.onGround || r.attackFromGrab) return;

    if (r.state == RobotActionState::IdleMove)
    {
        BeginAttackStep(r, 6, 1);
    }
    else if (r.state == RobotActionState::Attack && r.attackType == 1
        && (r.stateTimer / r.stateDuration >= 0.35f))
    {
        r.comboQueued = true;
        r.queuedAttackType = 6;
        r.queuedComboStep = 1;
    }
}

bool TryFinishBlow(Robot& r)
{
    if (!r.onGround) return false;

    const bool onThirdHit =
        (r.comboStep == 3) ||
        (r.comboStep == 2 && r.comboQueued && r.queuedAttackType == 1 && r.state == RobotActionState::Attack);

    if (r.attackType != 1 || !onThirdHit) return false;
    if (r.attackFromGrab || IsRobotGrabbing(r)) return false;

    if (r.state == RobotActionState::Attack && r.stateDuration > 0.0f)
    {
        if (r.stateTimer / r.stateDuration < 0.25f) return false;
        r.finishQueued = true;
        return true;
    }

    if (r.state == RobotActionState::IdleMove && r.comboWindowTimer > 0.0f)
    {
        BeginAttackStep(r, 4, 1);
        return true;
    }

    return false;
}

bool TryGroundKick(Robot& attacker, const Robot& victim)
{
    if (!attacker.onGround) return false;
    if (attacker.state != RobotActionState::IdleMove) return false;
    if (!IsRobotDown(victim) || !victim.IsAlive()) return false;

    glm::vec3 d = victim.pos - attacker.pos;
    d.y = 0.0f;

    const float dist = std::sqrt(d.x * d.x + d.z * d.z);
    if (dist > groundKickRange) return false;

    BeginAttackStep(attacker, 3, 1);

    if (dist > 1e-4f)
        attacker.yawDeg = glm::degrees(std::atan2(d.x, d.z));

    const float need = glm::max(0.0f, dist - groundKickStandoff);
    attacker.lungeSpeed = need / (groundKickSec * groundKickWindup);

    return true;
}

void HitRobotWhileDown(Robot& r, float extraLieSeconds)
{
    if (r.state != RobotActionState::Down) return;
    r.stateTimer = glm::max(downFallSec, r.stateTimer - extraLieSeconds);
}

void StartRobotDodge(Robot& r, const glm::vec2& moveInput)
{
    if (!r.onGround) return;
    if (r.dodgeCooldown > 0.0f) return;

    const bool fromIdle = (r.state == RobotActionState::IdleMove);
    const bool cancelFromAttack =
        r.state == RobotActionState::Attack && !r.attackFromGrab &&
        r.stateDuration > 0.0f && (r.stateTimer / r.stateDuration) >= 0.62f;

    if (!fromIdle && !cancelFromAttack) return;

    glm::vec2 dir = moveInput;
    if (glm::dot(dir, dir) < 0.04f) dir = glm::vec2(0.0f, -1.0f);
    else                            dir = glm::normalize(dir);

    r.dodgeLocal = dir;

    const float yaw = glm::radians(r.yawDeg);
    const glm::vec3 forward{ std::sin(yaw), 0.0f, std::cos(yaw) };
    const glm::vec3 right{ -std::cos(yaw), 0.0f, std::sin(yaw) };
    r.dodgeDir = glm::normalize(forward * dir.y + right * dir.x);

    r.isAttackActive = false;
    r.attackFromGrab = false;
    r.comboQueued = false;
    r.queuedAttackType = 0;
    r.queuedComboStep = 0;
    r.finishQueued = false;
    r.comboStep = 0;
    r.comboWindowTimer = 0.0f;

    ResetCombatModifiers(r);
    ChangeState(r, RobotActionState::Dodge, swayDuration);
}

bool IsRobotInvulnerable(const Robot& r)
{
    if (r.state != RobotActionState::Dodge || r.stateDuration <= 0.0f)
        return false;

    const float t = r.stateTimer / r.stateDuration;
    return t >= swayInvulStart && t <= swayInvulEnd;
}

void UpdateRobotMotion(Robot& r, const glm::vec2& moveInput, float turnInput,
    bool jumpPressed, float dt)
{
    r.stateTimer += dt;

    if (IsRobotGrabbing(r) && r.grabHoldRemain > 0.0f)
        r.grabHoldRemain -= dt;

    if (r.grabFlinch > 0.0f)
    {
        r.grabFlinch -= dt * 4.0f;
        if (r.grabFlinch < 0.0f) r.grabFlinch = 0.0f;
    }

    if (r.dodgeCooldown > 0.0f)
    {
        r.dodgeCooldown -= dt;
        if (r.dodgeCooldown < 0.0f) r.dodgeCooldown = 0.0f;
    }

    if (r.dodgeCreditTimer > 0.0f)
    {
        r.dodgeCreditTimer -= dt;
        if (r.dodgeCreditTimer <= 0.0f)
            r.dodgeSucceeded = false;
    }

    if (r.state != RobotActionState::Attack && r.comboWindowTimer > 0.0f)
    {
        r.comboWindowTimer -= dt;
        if (r.comboWindowTimer <= 0.0f)
            r.comboStep = 0;
    }

    // ---- 중력 / 착지 처리 ----
    if (r.state == RobotActionState::IdleMove && jumpPressed && r.onGround)
    {
        r.velY = jumpSpeed;
        r.onGround = false;
    }

    r.velY += gravity * dt;
    r.pos.y += r.velY * dt;
    if (r.pos.y <= 0.0f)
    {
        r.pos.y = 0.0f;
        r.velY = 0.0f;
        r.onGround = true;
    }

    // ---- 상태별 이동 및 관절 애니메이션 분기 ----
    switch (r.state)
    {
    case RobotActionState::IdleMove:
    {
        r.yawDeg -= turnInput * turnSpeedDeg * dt;

        const glm::vec3 forward = RobotForward(r);
        const glm::vec3 right{ -std::cos(glm::radians(r.yawDeg)), 0.0f,
                                std::sin(glm::radians(r.yawDeg)) };

        r.pos += (forward * moveInput.y + right * moveInput.x) * moveSpeed * dt;
        ClampInsideRoom(r.pos, RobotSpec::bodyRadius);

        const float target = glm::length(moveInput);
        r.walkAmount += (target - r.walkAmount) * SmoothFactor(10.0f, dt);

        const float walkDirSign = (moveInput.y < -0.1f) ? -1.0f : 1.0f;
        r.walkPhase += dt * swingSpeed * r.walkAmount * walkDirSign;

        UpdateIdleAndWalkPose(r, moveInput, dt);
        break;
    }

    case RobotActionState::Dodge:
    {
        const float t = glm::clamp(r.stateTimer / r.stateDuration, 0.0f, 1.0f);

        const float speed = swayDistance * 3.0f * (1.0f - t) * (1.0f - t) / swayDuration;
        r.pos += r.dodgeDir * speed * dt;
        ClampInsideRoom(r.pos, RobotSpec::bodyRadius);

        UpdateDodgePose(r, t);

        if (r.stateTimer >= r.stateDuration)
        {
            r.dodgeCooldown = swayCooldown;
            ResetCombatModifiers(r);
            ChangeState(r, RobotActionState::IdleMove);
        }
        break;
    }

    case RobotActionState::Attack:
        r.yawDeg -= turnInput * (turnSpeedDeg * 0.25f) * dt;
        UpdateAttackPose(r, dt);

        if (r.attackFromGrab)
        {
            const AttackDef d = LookupAttack(r.attackType, r.comboStep);
            const bool leftStrikes = (!d.useFoot && d.left);

            if (!leftStrikes)
            {
                r.lShoulderX = grabHoldArmX;
                r.lElbowX = grabHoldElbowX;
                r.lShoulderZ = grabHoldArmZ;
            }
            else
            {
                r.rShoulderX = grabHoldArmX;
                r.rElbowX = grabHoldElbowX;
                r.rShoulderZ = -grabHoldArmZ;
            }
        }

        // 피니쉬 블로우 예약 우선 (약 3타 끝자락 -> 앞차기)
        if (r.finishQueued && r.comboStep >= 3 &&
            (r.stateTimer / r.stateDuration >= 0.76f))
        {
            BeginAttackStep(r, 4, 1);
        }
        else if (r.comboQueued && r.queuedAttackType != 0 &&
            (r.stateTimer / r.stateDuration >= 0.80f))
        {
            const bool keepFinish = r.finishQueued;
            BeginAttackStep(r, r.queuedAttackType, r.queuedComboStep);
            if (r.attackType == 1)
                r.finishQueued = keepFinish;
        }
        else if (r.stateTimer >= r.stateDuration)
        {
            r.isAttackActive = false;
            ResetCombatModifiers(r);
            r.comboWindowTimer = 0.45f;

            if (r.attackFromGrab && r.grabHoldRemain > 0.0f)
            {
                ChangeState(r, RobotActionState::Grab);
            }
            else
            {
                r.attackFromGrab = false;
                ChangeState(r, RobotActionState::IdleMove);
            }
        }
        break;

    case RobotActionState::Hit:
    {
        r.pos += r.knockVel * dt;
        r.knockVel -= r.knockVel * SmoothFactor(6.0f, dt);
        ClampInsideRoom(r.pos, RobotSpec::bodyRadius);

        UpdateHitPose(r, dt);

        if (r.stateTimer >= r.stateDuration)
        {
            r.knockVel = glm::vec3(0.0f);
            ResetCombatModifiers(r);
            ChangeState(r, RobotActionState::IdleMove);
        }
        break;
    }

    case RobotActionState::Down:
    {
        r.pos += r.knockVel * dt;
        r.knockVel -= r.knockVel * SmoothFactor(5.0f, dt);
        ClampInsideRoom(r.pos, RobotSpec::bodyRadius);

        const float lie = r.downLieTimer;
        const float tt = r.stateTimer;

        if (tt < downFallSec)
            UpdateDownPose(r, EaseIn(tt / downFallSec));
        else if (tt < downFallSec + lie)
            UpdateDownPose(r, 1.0f);
        else
            UpdateDownPose(r, 1.0f - EaseOut((tt - downFallSec - lie) / downRiseSec));

        if (r.stateTimer >= r.stateDuration)
        {
            if (!r.IsAlive())
                r.hp = r.maxHp;

            r.knockVel = glm::vec3(0.0f);
            ResetCombatModifiers(r);
            ChangeState(r, RobotActionState::IdleMove);
        }
        break;
    }

    case RobotActionState::Grab:
    {
        r.yawDeg -= turnInput * (turnSpeedDeg * 0.7f) * dt;

        const glm::vec3 forward = RobotForward(r);
        const glm::vec3 right{ -std::cos(glm::radians(r.yawDeg)), 0.0f,
                                std::sin(glm::radians(r.yawDeg)) };

        r.pos += (forward * moveInput.y + right * moveInput.x) * (moveSpeed * grabMoveScale) * dt;
        ClampInsideRoom(r.pos, RobotSpec::bodyRadius);

        const float target = glm::length(moveInput);
        r.walkAmount += (target - r.walkAmount) * SmoothFactor(10.0f, dt);
        r.walkPhase += dt * swingSpeed * r.walkAmount * ((moveInput.y < -0.1f) ? -1.0f : 1.0f);

        UpdateGrabPose(r, r.stateTimer);

        const float swing = std::sin(r.walkPhase) * 16.0f * r.walkAmount;
        r.lHipX += swing;
        r.rHipX -= swing;

        if (r.grabHoldRemain <= 0.0f)
        {
            r.attackFromGrab = false;
            r.walkAmount = 0.0f;
            ResetCombatModifiers(r);
            ChangeState(r, RobotActionState::IdleMove);
        }
        break;
    }

    case RobotActionState::Grabbed:
        UpdateGrabbedPose(r, r.stateTimer);
        if (r.stateTimer >= r.stateDuration)
        {
            ResetCombatModifiers(r);
            ChangeState(r, RobotActionState::IdleMove);
        }
        break;

    case RobotActionState::Ultimate:
    {
        const float t = (r.stateDuration > 0.0f)
            ? glm::clamp(r.stateTimer / r.stateDuration, 0.0f, 1.0f) : 1.0f;

        if (r.specialApproachSec > 0.0f)
        {
            const float a = glm::clamp(r.stateTimer / r.specialApproachSec, 0.0f, 1.0f);
            const glm::vec3 p = glm::mix(r.specialFromPos, r.specialToPos, EaseOut(a));
            r.pos.x = p.x;
            r.pos.z = p.z;
            if (a >= 1.0f) r.specialApproachSec = 0.0f;
        }

        UpdateUltimatePose(r, t);
        r.isAttackActive = (t >= specialImpactT && t <= specialImpactT + 0.10f);

        if (r.stateTimer >= r.stateDuration)
        {
            r.isAttackActive = false;
            r.special = SpecialKind::None;
            ResetCombatModifiers(r);
            ChangeState(r, RobotActionState::IdleMove);
        }
        break;
    }

    case RobotActionState::Suffer:
    {
        const float t = (r.stateDuration > 0.0f)
            ? glm::clamp(r.stateTimer / r.stateDuration, 0.0f, 1.0f) : 1.0f;

        UpdateSufferPose(r, t);

        if (r.stateTimer >= r.stateDuration)
        {
            const SpecialKind kind = r.special;
            r.special = SpecialKind::None;
            ResetCombatModifiers(r);

            if (kind == SpecialKind::WallSlam)   r.downDir = 1.0f;
            else if (kind != SpecialKind::Stomp) r.downDir = -1.0f;

            r.downLieTimer = downLieAfterSpecial;

            ChangeState(r, RobotActionState::Down,
                downFallSec + downLieAfterSpecial + downRiseSec);

            const float resumeAt = 0.55f;
            r.stateTimer = (kind == SpecialKind::Stomp)
                ? downFallSec
                : downFallSec * resumeAt;

            UpdateDownPose(r, (kind == SpecialKind::Stomp) ? 1.0f : EaseIn(resumeAt));
        }
        break;
    }

    default:
        if (r.stateDuration <= 0.0f || r.stateTimer >= r.stateDuration)
        {
            ResetCombatModifiers(r);
            ChangeState(r, RobotActionState::IdleMove);
        }
        break;
    }
}

RobotParts ComputeRobotParts(const Robot& r)
{
    using namespace RobotSpec;

    const glm::vec3 xAxis{ 1.0f, 0.0f, 0.0f };
    const glm::vec3 yAxis{ 0.0f, 1.0f, 0.0f };
    const glm::vec3 zAxis{ 0.0f, 0.0f, 1.0f };

    RobotParts p;
    p.root = RobotRootMatrix(r);
    p.lFistScale = r.lFistScale;
    p.rFistScale = r.rFistScale;
    p.lFootScale = r.lFootScale;
    p.rFootScale = r.rFootScale;

    p.pelvis = glm::translate(p.root, glm::vec3(0.0f, legLength + r.bodyBobY, 0.0f));
    p.pelvis = glm::rotate(p.pelvis, glm::radians(r.spinYawOffset + r.pelvisTwistY), yAxis);

    glm::mat4 waist = glm::rotate(p.pelvis, glm::radians(r.torsoTwistY), yAxis);
    waist = glm::rotate(waist, glm::radians(r.torsoPitchX), xAxis);
    waist = glm::rotate(waist, glm::radians(r.torsoRollZ), zAxis);
    p.torso = glm::translate(waist, glm::vec3(0.0f, torsoCenter.y - legLength, 0.0f));

    const float neckY = torsoCenter.y - legLength + torsoSize.y * 0.5f;
    glm::mat4 neck = glm::translate(waist, glm::vec3(0.0f, neckY, 0.0f));
    neck = glm::rotate(neck, glm::radians(r.headYaw), yAxis);
    neck = glm::rotate(neck, glm::radians(r.headPitch), xAxis);
    p.head = glm::translate(neck, glm::vec3(0.0f, headSize.y * 0.5f, 0.0f));

    const glm::vec3 lShLocal{ leftShoulder.x, leftShoulder.y - legLength, leftShoulder.z };
    p.leftArm = glm::translate(waist, lShLocal);
    p.leftArm = glm::rotate(p.leftArm, glm::radians(r.lShoulderX), xAxis);
    p.leftArm = glm::rotate(p.leftArm, glm::radians(r.lShoulderZ), zAxis);

    p.leftForearm = glm::translate(p.leftArm, glm::vec3(0.0f, -upperArmLen, 0.0f));
    p.leftForearm = glm::rotate(p.leftForearm, glm::radians(r.lElbowX), xAxis);

    p.leftHand = glm::translate(p.leftForearm, glm::vec3(0.0f, -(lowerArmLen + fistSize * 0.4f), 0.0f));

    const glm::vec3 rShLocal{ rightShoulder.x, rightShoulder.y - legLength, rightShoulder.z };
    p.rightArm = glm::translate(waist, rShLocal);
    p.rightArm = glm::rotate(p.rightArm, glm::radians(r.rShoulderX), xAxis);
    p.rightArm = glm::rotate(p.rightArm, glm::radians(r.rShoulderZ), zAxis);

    p.rightForearm = glm::translate(p.rightArm, glm::vec3(0.0f, -upperArmLen, 0.0f));
    p.rightForearm = glm::rotate(p.rightForearm, glm::radians(r.rElbowX), xAxis);

    p.rightHand = glm::translate(p.rightForearm, glm::vec3(0.0f, -(lowerArmLen + fistSize * 0.4f), 0.0f));

    p.leftLeg = glm::translate(p.pelvis, glm::vec3(leftHip.x, 0.0f, leftHip.z));
    p.leftLeg = glm::rotate(p.leftLeg, glm::radians(r.lHipZ), zAxis);
    p.leftLeg = glm::rotate(p.leftLeg, glm::radians(r.lHipX), xAxis);

    p.leftCalf = glm::translate(p.leftLeg, glm::vec3(0.0f, -thighLen, 0.0f));
    p.leftCalf = glm::rotate(p.leftCalf, glm::radians(r.lKneeX), xAxis);

    p.leftFoot = glm::translate(p.leftCalf, glm::vec3(0.0f, -calfLen, 0.0f));
    p.leftFoot = glm::rotate(p.leftFoot, glm::radians(r.lAnkleX), xAxis);

    p.rightLeg = glm::translate(p.pelvis, glm::vec3(rightHip.x, 0.0f, rightHip.z));
    p.rightLeg = glm::rotate(p.rightLeg, glm::radians(r.rHipZ), zAxis);
    p.rightLeg = glm::rotate(p.rightLeg, glm::radians(r.rHipX), xAxis);

    p.rightCalf = glm::translate(p.rightLeg, glm::vec3(0.0f, -thighLen, 0.0f));
    p.rightCalf = glm::rotate(p.rightCalf, glm::radians(r.rKneeX), xAxis);

    p.rightFoot = glm::translate(p.rightCalf, glm::vec3(0.0f, -calfLen, 0.0f));
    p.rightFoot = glm::rotate(p.rightFoot, glm::radians(r.rAnkleX), xAxis);

    return p;
}

void DrawRobot(const RobotParts& parts, const RobotPalette& palette)
{
    using namespace RobotSpec;

    DrawCube(glm::scale(parts.torso, torsoSize), palette.torso);
    DrawCube(glm::scale(parts.head, headSize), palette.head);
    DrawCube(glm::scale(glm::translate(parts.head, noseOffset), noseSize), palette.nose);

    auto drawSegment = [](const glm::mat4& joint, float length, float thick, const glm::vec3& color)
    {
        glm::mat4 m = glm::translate(joint, glm::vec3(0.0f, -length * 0.5f, 0.0f));
        m = glm::scale(m, glm::vec3(thick, length, thick));
        DrawCube(m, color);
    };

    const glm::vec3 lForearmCol = palette.leftArm * 0.80f;
    const glm::vec3 rForearmCol = palette.rightArm * 0.80f;
    const glm::vec3 fistCol = palette.nose;
    const glm::vec3 lCalfCol = palette.leftLeg * 0.82f;
    const glm::vec3 rCalfCol = palette.rightLeg * 0.82f;

    drawSegment(parts.leftArm, upperArmLen, armThick, palette.leftArm);
    drawSegment(parts.leftForearm, lowerArmLen, armThick * 0.88f, lForearmCol);
    DrawCube(glm::scale(parts.leftHand, glm::vec3(fistSize * parts.lFistScale)), fistCol);

    drawSegment(parts.rightArm, upperArmLen, armThick, palette.rightArm);
    drawSegment(parts.rightForearm, lowerArmLen, armThick * 0.88f, rForearmCol);
    DrawCube(glm::scale(parts.rightHand, glm::vec3(fistSize * parts.rFistScale)), fistCol);

    drawSegment(parts.leftLeg, thighLen, legThick, palette.leftLeg);
    drawSegment(parts.leftCalf, calfLen, legThick * 0.88f, lCalfCol);
    DrawCube(glm::scale(glm::translate(parts.leftFoot, glm::vec3(0.0f, -footHeight * 0.5f, 0.06f)), footSize * parts.lFootScale), fistCol);

    drawSegment(parts.rightLeg, thighLen, legThick, palette.rightLeg);
    drawSegment(parts.rightCalf, calfLen, legThick * 0.88f, rCalfCol);
    DrawCube(glm::scale(glm::translate(parts.rightFoot, glm::vec3(0.0f, -footHeight * 0.5f, 0.06f)), footSize * parts.rFootScale), fistCol);
}

void FaceTowards(Robot& r, const glm::vec3& targetPos, float turnSpeedDeg, float dt)
{
    const glm::vec3 d = targetPos - r.pos;
    if (d.x * d.x + d.z * d.z < 1e-6f) return;

    const float wantDeg = glm::degrees(std::atan2(d.x, d.z));
    float diff = wantDeg - r.yawDeg;
    while (diff > 180.0f)  diff -= 360.0f;
    while (diff < -180.0f) diff += 360.0f;

    const float step = turnSpeedDeg * dt;
    r.yawDeg += glm::clamp(diff, -step, step);
}

void ResolveBodyOverlap(Robot& a, Robot& b)
{
    glm::vec3 d = b.pos - a.pos;
    d.y = 0.0f;

    const float minDist = RobotSpec::bodyRadius * 2.0f;
    const float dist = std::sqrt(d.x * d.x + d.z * d.z);
    if (dist >= minDist) return;

    const glm::vec3 dir = (dist > 1e-4f) ? (d / dist) : glm::vec3(0.0f, 0.0f, 1.0f);
    const float push = (minDist - dist) * 0.5f;

    a.pos -= dir * push;
    b.pos += dir * push;

    ClampInsideRoom(a.pos, RobotSpec::bodyRadius);
    ClampInsideRoom(b.pos, RobotSpec::bodyRadius);
}

void ApplyDamage(Robot& r, int amount)
{
    r.hp = glm::max(r.hp - amount, 0);
}

void StartRobotDown(Robot& r, const glm::vec3& fromPos, float knockSpeed)
{
    glm::vec3 d = r.pos - fromPos;
    d.y = 0.0f;

    const float len = std::sqrt(d.x * d.x + d.z * d.z);
    r.knockVel = (len > 1e-4f) ? (d / len) * knockSpeed
        : RobotForward(r) * -knockSpeed;

    r.isAttackActive = false;
    r.comboQueued = false;
    r.queuedAttackType = 0;
    r.queuedComboStep = 0;
    r.finishQueued = false;
    r.comboStep = 0;
    r.comboWindowTimer = 0.0f;
    r.attackFromGrab = false;

    r.downDir = 1.0f;
    r.downLieTimer = downLieSec;

    ResetCombatModifiers(r);
    ChangeState(r, RobotActionState::Down, downFallSec + downLieSec + downRiseSec);
}

bool IsRobotDown(const Robot& r)
{
    return r.state == RobotActionState::Down && r.stateTimer >= downFallSec;
}

void StartRobotGrab(Robot& attacker, Robot& victim)
{
    ResetCombatModifiers(attacker);
    ResetCombatModifiers(victim);

    attacker.isAttackActive = false;
    attacker.attackFromGrab = false;
    attacker.grabHoldRemain = 3.2f;

    victim.knockVel = glm::vec3(0.0f);
    victim.grabFlinch = 0.0f;

    ChangeState(attacker, RobotActionState::Grab);
    ChangeState(victim, RobotActionState::Grabbed, 999.0f);
}

void ApplyGrabbedFlinch(Robot& r)
{
    r.grabFlinch = 1.0f;
}

void ReleaseRobotGrab(Robot& attacker, Robot& victim)
{
    attacker.grabHoldRemain = 0.0f;
    attacker.attackFromGrab = false;
    victim.grabFlinch = 0.0f;

    if (attacker.state == RobotActionState::Grab)
    {
        ResetCombatModifiers(attacker);
        ChangeState(attacker, RobotActionState::IdleMove);
    }
    if (victim.state == RobotActionState::Grabbed)
    {
        ResetCombatModifiers(victim);
        ChangeState(victim, RobotActionState::IdleMove);
    }
}

bool IsRobotGrabbing(const Robot& r)
{
    return r.state == RobotActionState::Grab
        || (r.state == RobotActionState::Attack && r.attackFromGrab);
}

void StartSpecial(Robot& attacker, Robot& victim, SpecialKind kind)
{
    if (kind == SpecialKind::None) return;

    glm::vec3 d = victim.pos - attacker.pos;
    d.y = 0.0f;

    const float len = std::sqrt(d.x * d.x + d.z * d.z);
    const glm::vec3 dir = (len > 1e-4f) ? (d / len) : RobotForward(attacker);

    attacker.yawDeg = glm::degrees(std::atan2(dir.x, dir.z));
    victim.yawDeg = attacker.yawDeg + 180.0f;

    const glm::vec3 standPos = attacker.pos;
    const float gap = (kind == SpecialKind::Stomp) ? 0.80f : 1.00f;
    attacker.pos = victim.pos - dir * gap;
    ClampInsideRoom(attacker.pos, RobotSpec::bodyRadius);

    attacker.specialFromPos = standPos;
    attacker.specialToPos = attacker.pos;
    {
        const glm::vec3 run = attacker.specialToPos - standPos;
        const float runLen = std::sqrt(run.x * run.x + run.z * run.z);
        attacker.specialApproachSec = (runLen > 0.35f) ? 0.34f : 0.0f;
        if (attacker.specialApproachSec > 0.0f)
            attacker.pos = standPos;
    }

    attacker.knockVel = glm::vec3(0.0f);
    victim.knockVel = glm::vec3(0.0f);

    attacker.special = kind;
    victim.special = kind;
    attacker.attackHitDealt = false;
    attacker.isAttackActive = false;
    attacker.comboStep = 0;
    attacker.comboQueued = false;
    attacker.queuedAttackType = 0;
    attacker.queuedComboStep = 0;
    attacker.finishQueued = false;
    attacker.comboWindowTimer = 0.0f;
    attacker.dodgeSucceeded = false;
    attacker.dodgeCreditTimer = 0.0f;
    attacker.attackFromGrab = false;
    attacker.grabHoldRemain = 0.0f;
    victim.grabFlinch = 0.0f;

    const float duration = SpecialDuration(kind);
    ResetCombatModifiers(attacker);
    ResetCombatModifiers(victim);

    ChangeState(attacker, RobotActionState::Ultimate, duration);
    ChangeState(victim, RobotActionState::Suffer, duration);
}

float SpecialProgress(const Robot& r)
{
    if (r.state != RobotActionState::Ultimate || r.stateDuration <= 0.0f)
        return -1.0f;

    return glm::clamp(r.stateTimer / r.stateDuration, 0.0f, 1.0f);
}

bool GetActiveAttack(const Robot& r, const RobotParts& parts, AttackHit& out)
{
    if (r.state != RobotActionState::Attack || !r.isAttackActive)
        return false;

    const AttackDef d = LookupAttack(r.attackType, r.comboStep);

    if (r.attackType == 6)
    {
        // 도약 양손 해머 슬램: 양주먹 중앙
        out.sphere.center = (RobotHandPos(parts, true) + RobotHandPos(parts, false)) * 0.5f;
    }
    else if (r.attackType == 7 && r.comboStep == 1)
    {
        // 숄더 태클: 정면으로 돌출된 오른어깨~상완 중심
        out.sphere.center = glm::vec3(parts.rightArm * glm::vec4(0.0f, -RobotSpec::upperArmLen * 0.35f, 0.0f, 1.0f));
    }
    else if (r.attackType == 7 && r.comboStep == 2)
    {
        // 점핑 드롭킥: 정면으로 뻗은 양발 중앙
        out.sphere.center = (RobotFootPos(parts, true) + RobotFootPos(parts, false)) * 0.5f;
    }
    else
    {
        out.sphere.center = d.useFoot ? RobotFootPos(parts, d.left)
            : RobotHandPos(parts, d.left);
    }
    out.sphere.radius = d.radius;
    out.damage = d.damage;
    out.knockSpeed = d.knockSpeed;
    out.weight = d.weight;
    return true;
}

int GetBodyHitSpheres(const RobotParts& parts, HitSphere out[2])
{
    out[0].center = glm::vec3(parts.torso[3]);
    out[0].radius = 0.42f;

    out[1].center = RobotHeadPos(parts);
    out[1].radius = 0.28f;

    return 2;
}

void StartRobotHit(Robot& r, const glm::vec3& fromPos, float knockSpeed)
{
    glm::vec3 d = r.pos - fromPos;
    d.y = 0.0f;

    const float len = std::sqrt(d.x * d.x + d.z * d.z);
    r.knockVel = (len > 1e-4f) ? (d / len) * knockSpeed
        : RobotForward(r) * -knockSpeed;

    r.isAttackActive = false;
    r.comboQueued = false;
    r.queuedAttackType = 0;
    r.queuedComboStep = 0;
    r.finishQueued = false;
    r.comboStep = 0;
    r.comboWindowTimer = 0.0f;
    r.attackFromGrab = false;

    ResetCombatModifiers(r);
    ChangeState(r, RobotActionState::Hit, 0.34f);
}

glm::vec3 RobotEyePos(const RobotParts& parts)
{
    return glm::vec3(parts.head * glm::vec4(RobotSpec::eyeOffset, 1.0f));
}

glm::vec3 RobotHeadPos(const RobotParts& parts)
{
    return glm::vec3(parts.head[3]);
}

glm::vec3 RobotHandPos(const RobotParts& parts, bool left)
{
    return glm::vec3((left ? parts.leftHand : parts.rightHand)[3]);
}

glm::vec3 RobotFootPos(const RobotParts& parts, bool left)
{
    const glm::mat4& foot = left ? parts.leftFoot : parts.rightFoot;
    return glm::vec3(foot * glm::vec4(0.0f, -RobotSpec::footHeight * 0.5f, 0.06f, 1.0f));
}