#include "Robot.h"
#include "Renderer.h"
#include "Stage.h"

namespace
{
    const float moveSpeed = 4.0f;

    // 상대를 붙든 채 걸을 때의 속도 배율. 사람 하나를 끌고 가는 만큼 느리다.
    // 0 으로 두면(= 못 움직이면) 조건 3(벽꽂기)을 띄울 방법이 아예 없다.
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
        r.lHipZ = 0.0f;
        r.rHipZ = 0.0f;
        r.lFistScale = 1.0f;
        r.rFistScale = 1.0f;
        r.rFootScale = 1.0f;
        r.lungeSpeed = 0.0f;
    }

    // ---- 공격 1타의 판정 정보 (모션과 한 파일에 둔다) ----
    // 어느 손/발로 때리는지, 구 반지름, 피해량, 넉백 속도.
    // 모션을 바꾸면 이 표도 같이 고쳐야 판정이 맞는다.
    struct AttackDef
    {
        bool      useFoot;      // false = 주먹, true = 발
        bool      left;         // 왼쪽 부위인가
        float     radius;
        int       damage;
        float     knockSpeed;
        HitWeight weight;       // 경직 / 다운 / 마무리 — Combat 이 이것만 보면 된다
    };

    AttackDef LookupAttack(int type, int step)
    {
        if (type == 1)                                  // 펀치 3단
        {
            // 넉백은 "마지막 타만 크게". 중간 타가 세게 밀면 상대가 사거리 밖으로
            // 나가서 다음 타가 빗나간다 (돌려차기 4.0 이 그래서 하이킥을 빗나가게 했다).
            // 공격 중에는 이동 입력이 막혀 있어서, 중간 타가 밀어내면 따라붙을 방법이
            // StepForward 밖에 없다. 그래서 중간 타의 넉백은 사실상 0 으로 둔다.
            if (step == 1) return { false, true,  0.22f,  4, 0.0f, HitWeight::Light };
            if (step == 2) return { false, false, 0.24f,  7, 0.4f, HitWeight::Light };

            // 3타 어퍼컷은 더 이상 쓰러뜨리지 않는다(Heavy).
            // 피니쉬 블로우가 뒤에 붙으면서 어퍼컷이 "마지막 타" 가 아니라
            // "중간 타" 가 됐기 때문이다. 쓰러뜨리면 L 이 다운 추격타로 가 버려
            // 마무리가 영영 안 나가고, 넉백도 4.5 면 상대를 사거리 밖으로 밀어낸다.
            // 반지름 0.26 은 주먹만 덮는다. 닿는 부위는 주먹+전완이고,
            // 겹치는 시간이 한 프레임도 안 되던 문제가 있어 0.32 로 키웠다.
            return { false, false, 0.32f, 12, 1.5f, HitWeight::Heavy };
        }
                                                        // 킥 2단
        if (type == 2)
        {
            if (step == 1) return { true, false, 0.28f, 10, 0.6f, HitWeight::Light };
            return         { true, false, 0.30f, 16, 6.0f, HitWeight::Knockdown };
        }

        // 피니쉬 블로우 : 약 3타 뒤에만 나가는 마무리 앞차기
        if (type == 4)
            return { true, false, 0.40f, 20, 7.0f, HitWeight::Finisher };

        // 큰 휘두르기 (적 전용) : 예고가 큰 만큼 피해도 크다.
        // 쓰러뜨리지는 않는다(Heavy) - 연습 상대라 바로 다시 서 있어야 한다.
        if (type == 5)
            return { false, false, 0.34f, 14, 3.0f, HitWeight::Heavy };

        // 다운 추격타 : 누운 상대를 낮게 찬다. 넉백은 없다(이미 바닥이다).
        // 반지름이 크다 — 발끝만이 아니라 정강이까지가 닿는 부위이고,
        // 발이 빠르게 지나가서 0.32 로는 한 프레임도 안 겹치고 스쳐 지나갔다.
        return { true, false, 0.45f, 9, 0.0f, HitWeight::Light };
    }

    // 맞는 순간 움츠렸다가 풀리는 자세
    void UpdateHitPose(Robot& r, float dt)
    {
        (void)dt;
        const float t = (r.stateDuration > 0.0f)
            ? glm::clamp(r.stateTimer / r.stateDuration, 0.0f, 1.0f) : 1.0f;

        // 앞 25% 에 확 움츠리고, 나머지 75% 동안 천천히 돌아온다
        const float s = (t < 0.25f) ? EaseOut(t / 0.25f)
                                    : 1.0f - EaseIn((t - 0.25f) / 0.75f);

        r.torsoPitchX = Lerp(0.0f, 18.0f, s);     // 허리를 접는다
        r.torsoRollZ = Lerp(0.0f, -8.0f, s);
        r.headPitch = Lerp(0.0f, 14.0f, s);       // 고개가 꺾인다
        r.bodyBobY = Lerp(0.0f, -0.06f, s);       // 살짝 주저앉는다

        r.lShoulderX = Lerp(-60.0f, -35.0f, s);   // 팔 가드가 풀린다
        r.rShoulderX = Lerp(-45.0f, -25.0f, s);
        r.lElbowX = Lerp(-85.0f, -60.0f, s);
        r.rElbowX = Lerp(-100.0f, -70.0f, s);

        r.lHipX = Lerp(-15.0f, -25.0f, s);
        r.rHipX = Lerp(12.0f, 22.0f, s);
        r.lKneeX = Lerp(20.0f, 32.0f, s);
        r.rKneeX = Lerp(20.0f, 32.0f, s);
    }

    // 쓰러짐 : 뒤로 넘어가 눕고, 시간이 지나면 일어난다.
    // Down 은 "넘어지는 구간 -> 누워 있는 구간 -> 일어나는 구간" 셋으로 나뉜다.
    const float downFallSec = 0.45f;
    const float downLieSec = 1.30f;
    const float downRiseSec = 0.70f;

    // 필살기를 맞은 뒤에는 더 빨리 일어난다.
    // 연출이 이미 길어서(1.5~1.8초) 거기에 2초를 더 누워 있으면 흐름이 끊긴다.
    const float downLieAfterSpecial = 0.40f;

    // 쓰러진 상대를 발로 차는 추격타
    //
    // 어퍼컷/하이킥 넉백(4.5 ~ 6.0)으로 상대가 1.0 ~ 2.2 까지 흩어지므로
    // 사거리를 넓게 잡고, 모자란 거리는 백스윙 동안 걸어 들어가 메운다.
    // 그렇지 않으면 "조건이 맞는데도 L 이 평소 킥으로 나가는" 일이 생긴다.
    const float groundKickRange = 2.40f;      // 이 안이면 추격타로 바뀐다
    const float groundKickStandoff = 1.00f;   // 차기 좋은 거리 (여기까지 다가간다)
    const float groundKickSec = 0.68f;
    const float groundKickWindup = 0.30f;     // 백스윙이 차지하는 비율

    // 피니쉬 블로우 : 약공격(J) 3타 뒤에만 나가는 마무리 앞차기.
    // 기술 하나가 길다 — 크게 당겼다가(차징) 밀어 차고 잠깐 버틴다.
    const float finishBlowSec = 0.82f;

    // 적의 큰 휘두르기. 0.48 까지가 예고(당기기)라 0.5초쯤 읽을 시간이 있다.
    const float heavySwingSec = 1.05f;

    void UpdateDownPose(Robot& r, float phase)   // phase : 0 넘어짐 ~ 1 완전히 누움
    {
        const float s = glm::clamp(phase, 0.0f, 1.0f);

        // d = +1 이면 등으로(뒤로), -1 이면 앞으로 엎어진다.
        // 무릎차기처럼 몸을 앞으로 접는 기술에 맞고 뒤로 눕히면
        // "나를 향해 쓰러지다가 마지막에 반대로 누워 있는" 꼴이 된다.
        const float d = (r.downDir < 0.0f) ? -1.0f : 1.0f;

        r.torsoPitchX = Lerp(0.0f, -82.0f * d, s);
        r.headPitch = Lerp(0.0f, 20.0f * d, s);
        // 골반이 바닥 가까이 내려온다. 다리 두께(legThick 0.24)의 절반은 띄워야
        // 바닥을 뚫지 않는다.
        r.bodyBobY = Lerp(0.0f, -0.70f, s);

        r.lShoulderX = Lerp(-60.0f, 30.0f, s);   // 팔이 널브러진다
        r.rShoulderX = Lerp(-45.0f, 25.0f, s);
        r.lElbowX = Lerp(-85.0f, -15.0f, s);
        r.rElbowX = Lerp(-100.0f, -20.0f, s);
        r.lShoulderZ = Lerp(15.0f, 55.0f, s);
        r.rShoulderZ = Lerp(-15.0f, -55.0f, s);

        // [중요] torsoPitchX 는 허리 위만 돌린다. 골반과 다리는 그대로 서 있는 방향이다.
        // 그래서 hipX 를 양수로 두면 다리가 "아래로" 접혀 바닥 밑으로 들어가 안 보였다.
        // 누운 몸은 머리가 -z 로 가므로, 다리는 +z 로 뻗어야 한다 -> hipX 는 -90 근처.
        r.lHipX = Lerp(-15.0f, -90.0f * d, s);   // 허벅지를 바닥과 나란히
        r.rHipX = Lerp(12.0f, -90.0f * d, s);
        r.lKneeX = Lerp(20.0f, 12.0f * d, s);    // 무릎을 거의 편 채로 눕는다
        r.rKneeX = Lerp(20.0f, 7.0f * d, s);
        r.lAnkleX = Lerp(-5.0f, -40.0f * d, s);
        r.rAnkleX = Lerp(-8.0f, -40.0f * d, s);
    }

    // ---- 잡기 자세 ----
    //
    // 잡는 쪽은 "왼팔 하나로" 멱살을 붙들고, 오른팔은 언제든 때릴 수 있게 비워 둔다.
    // 두 팔로 붙들면 J 를 눌렀을 때 때릴 팔이 없어, 치는 순간 한 팔을 놓는 것처럼 보였다.
    //
    // 잡힌 쪽은 "꼼짝없이" 붙들려 있어야 한다. 예전에는 두 팔을 머리 위로 들고
    // sin 으로 팔다리를 계속 흔들었는데(wobble), 붙들린 게 아니라
    // 만세를 부르며 춤추는 것처럼 보여서 전부 걷어냈다.
    // 움직임은 맞은 순간의 움찔(grabFlinch)뿐이다.
    const float grabHoldArmX = -92.0f;   // 붙드는 팔의 어깨 각도
    const float grabHoldElbowX = -14.0f;
    const float grabHoldArmZ = 14.0f;

    // 잡힌 쪽 : 멱살을 잡혀 발이 반쯤 들린 채 늘어져 있다.
    void UpdateGrabbedPose(Robot& r, float t)
    {
        (void)t;   // 시간에 따라 움직이지 않는다 - 그게 "꼼짝없이" 의 핵심이다

        const float f = glm::clamp(r.grabFlinch, 0.0f, 1.0f);

        // 맞으면 몸이 앞으로 접히고 주저앉는다 (떨림이 아니라 한 번의 반응)
        r.torsoPitchX = 10.0f + 18.0f * f;
        r.torsoTwistY = 0.0f;
        r.torsoRollZ = 0.0f;
        r.headPitch = 14.0f + 20.0f * f;
        r.headYaw = 0.0f;
        r.bodyBobY = 0.05f - 0.13f * f;      // 들려 있다가 맞으면 꺾인다

        // 두 팔은 힘없이 늘어져 있다. 들어 올리면 저항하는 것처럼 보인다.
        r.lShoulderX = -16.0f + 14.0f * f;
        r.rShoulderX = -12.0f + 14.0f * f;
        r.lElbowX = -30.0f - 18.0f * f;
        r.rElbowX = -26.0f - 18.0f * f;
        r.lShoulderZ = 9.0f;
        r.rShoulderZ = -9.0f;

        // 다리는 거의 펴진 채 끌려 있다
        r.lHipX = -5.0f + 12.0f * f;
        r.rHipX = 5.0f + 12.0f * f;
        r.lKneeX = 10.0f + 20.0f * f;
        r.rKneeX = 12.0f + 20.0f * f;
        r.lAnkleX = -6.0f;
        r.rAnkleX = -6.0f;
    }

    // 잡고 있는 쪽 : 왼팔로 붙들고 오른팔은 당겨 둔다 (언제든 칠 수 있게)
    void UpdateGrabPose(Robot& r, float t)
    {
        const float breathe = std::sin(t * 5.0f) * 1.2f;   // 아주 작게만

        r.torsoPitchX = 6.0f;
        r.torsoTwistY = -14.0f;     // 왼어깨를 앞으로 (붙든 팔 쪽)
        r.headYaw = 9.0f;
        r.headPitch = 4.0f;
        r.bodyBobY = -0.02f;

        // 왼팔 : 상대를 붙들고 거의 고정
        r.lShoulderX = grabHoldArmX;
        r.lElbowX = grabHoldElbowX;
        r.lShoulderZ = grabHoldArmZ;

        // 오른팔 : 자유. 뒤로 당겨 두면 J 를 눌렀을 때 바로 이어진다
        r.rShoulderX = -34.0f + breathe;
        r.rElbowX = -96.0f;
        r.rShoulderZ = -14.0f;

        r.lHipX = -12.0f;
        r.rHipX = 10.0f;
        r.lKneeX = 22.0f;
        r.rKneeX = 22.0f;
    }

    // ---- 필살기 ----
    // 네 종류 모두 같은 시점(specialImpactT)에 타격한다.
    // 카메라 연출이 이 시점을 기준으로 1인칭 -> 얼굴 앞 으로 넘어가므로,
    // 타이밍을 하나로 맞춰 두면 연출 코드가 단순해진다.
    float SpecialDuration(SpecialKind kind)
    {
        switch (kind)
        {
        case SpecialKind::Stomp:    return 1.45f;
        case SpecialKind::KneeStrike: return 1.50f;
        case SpecialKind::WallSlam: return 1.70f;
        case SpecialKind::ArmBreak: return 1.55f;
        case SpecialKind::CounterDouble: return 1.60f;
        case SpecialKind::Flurry:   return 1.75f;   // 연타 여섯 대라 가장 길다
        default:                    return 1.50f;
        }
    }

    // 연타 한 대의 "뻗음" 정도. 타격 시점 h 에서 1 이 되고 앞뒤로 0 으로 돌아온다.
    //
    // 뻗을 때는 EaseOutQuart 로 **확 튀어나가고**, 거둘 때는 EaseOut 으로 돌아온다.
    // 등속으로 오가게 하면 주먹이 "뻗는" 게 아니라 "떠다니는" 것처럼 보인다.
    // 창(window)이 아니라 **연속 곡선**이라, 프레임이 어디에 떨어져도 자세가 이어진다.
    float PunchPulse(float t, float h, float lead, float recover)
    {
        if (t <= h - lead)    return 0.0f;
        if (t <= h)           return EaseOutQuart((t - (h - lead)) / lead);
        if (t >= h + recover) return 0.0f;
        return 1.0f - EaseOut((t - h) / recover);
    }

    // 거는 쪽 자세
    void UpdateUltimatePose(Robot& r, float t)
    {
        const float windUp = glm::clamp(t / specialImpactT, 0.0f, 1.0f);
        const float strike = glm::clamp((t - specialImpactT) / 0.12f, 0.0f, 1.0f);
        const float recover = glm::clamp((t - 0.80f) / 0.20f, 0.0f, 1.0f);

        const float w = EaseOut(windUp);        // 천천히 모았다가
        const float k = EaseIn(strike);         // 확 내리친다
        const float back = EaseOut(recover);    // 자세를 푼다

        switch (r.special)
        {
        case SpecialKind::Stomp:
            // 오른 다리를 높이 들었다가 누워 있는 상대 얼굴로 내리찍는다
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
            r.rFootScale = 1.0f + 2.0f * (k - k * k);   // 닿는 순간 발이 커진다
            break;

        case SpecialKind::KneeStrike:
            // 상체는 상대를 붙든 채 거의 움직이지 않는다.
            // 공격은 전부 하체 - 오른 무릎을 끌어올려 복부를 찍는다.
            // (붙든 자세에서 상체를 크게 비틀면 상대를 놓은 것처럼 보인다)
            r.torsoTwistY = 0.0f;                                   // 비틀지 않는다
            r.torsoRollZ = 0.0f;
            r.torsoPitchX = Lerp(Lerp(0.0f, 4.0f, w), 12.0f, k);    // 끌어내리는 정도만
            r.headPitch = Lerp(Lerp(0.0f, 6.0f, w), 16.0f, k);
            r.bodyBobY = Lerp(Lerp(0.0f, -0.05f, w), 0.08f, k);     // 눌렀다가 솟구친다

            // 두 팔은 붙든 자세 그대로. 찍는 순간 상대를 아래로 끌어당긴다.
            r.lShoulderX = Lerp(-95.0f, -78.0f, k);
            r.rShoulderX = Lerp(-95.0f, -78.0f, k);
            r.lElbowX = Lerp(-20.0f, -30.0f, k);
            r.rElbowX = Lerp(-20.0f, -30.0f, k);
            r.lShoulderZ = 18.0f;
            r.rShoulderZ = -18.0f;

            // 오른 무릎 : 뒤로 당겼다가(w) 앞위로 꽂는다(k)
            //   hipX 음수 = 허벅지가 앞으로, kneeX 양수 = 종아리가 뒤로 접힘
            //   둘을 합치면 무릎이 앞위를 향한다
            // -102 면 무릎이 엉덩이 높이(0.98)에 머문다. 더 끌어올려 복부(1.2~1.3)를 찍는다.
            r.rHipX = Lerp(Lerp(12.0f, 34.0f, w), -124.0f, k);
            r.rKneeX = Lerp(Lerp(20.0f, 44.0f, w), 122.0f, k);
            r.rAnkleX = Lerp(-8.0f, 20.0f, k);

            // 왼다리는 축. 찍는 순간 펴면서 몸을 밀어 올린다.
            r.lHipX = Lerp(Lerp(-15.0f, -8.0f, w), -2.0f, k);
            r.lKneeX = Lerp(Lerp(20.0f, 26.0f, w), 8.0f, k);
            r.lAnkleX = Lerp(-5.0f, -18.0f, k);
            break;

        case SpecialKind::WallSlam:
        {
            // ---- 왼팔로 뒤통수를 잡아 얼굴을 벽에 찍는다 ----
            //
            // 제안서의 "머리를 벽에 내리꽂기" 다. 예전에 무릎 공격으로 바꿨던 이유는
            // **상체를 크게 비틀면 붙든 팔이 떨어져 보였기** 때문인데,
            // 이번에는 비틀지 않는다 — 몸통은 거의 고정하고 **팔꿈치만 접었다 편다.**
            // 그래서 붙드는 왼팔이 끝까지 상대 머리에 붙어 있다.
            const float pull = EaseOut(glm::clamp(t / 0.42f, 0.0f, 1.0f));              // 당겨 모은다
            const float ram = EaseOutQuart(glm::clamp((t - 0.42f) / 0.13f, 0.0f, 1.0f)); // 내지른다

            r.torsoTwistY = 0.0f;
            r.torsoRollZ = 0.0f;
            r.torsoPitchX = Lerp(Lerp(Lerp(0.0f, -10.0f, pull), 14.0f, ram), 20.0f, k);
            r.headPitch = Lerp(Lerp(Lerp(0.0f, -6.0f, pull), 16.0f, ram), 20.0f, k);
            r.bodyBobY = Lerp(Lerp(Lerp(0.0f, 0.06f, pull), -0.08f, ram), -0.12f, k);

            // 왼팔 : 붙든 채 팔꿈치를 접어 당겼다가(pull) 쭉 펴서 찍는다(ram).
            //        어깨 각은 거의 그대로다 — 붙든 모양이 유지되는 것이 핵심이다.
            r.lShoulderX = Lerp(Lerp(-95.0f, -86.0f, pull), -108.0f, ram);
            r.lElbowX = Lerp(Lerp(-20.0f, -64.0f, pull), -4.0f, ram);
            r.lShoulderZ = Lerp(18.0f, 6.0f, ram);      // 팔을 몸 중심선으로 모아 머리를 누른다

            // 오른팔 : 뒤로 감았다가 벽을 짚는다 (찍고 나서 버티는 모양)
            r.rShoulderX = Lerp(Lerp(-95.0f, -36.0f, pull), -112.0f, ram);
            r.rElbowX = Lerp(Lerp(-20.0f, -86.0f, pull), -14.0f, ram);
            r.rShoulderZ = Lerp(-18.0f, -26.0f, ram);

            // 다리 : 뒷발로 밀고 앞발로 파고든다
            r.lHipX = Lerp(Lerp(-15.0f, -8.0f, pull), -52.0f, ram);
            r.lKneeX = Lerp(Lerp(20.0f, 14.0f, pull), 48.0f, ram);
            r.rHipX = Lerp(Lerp(12.0f, 26.0f, pull), 44.0f, ram);
            r.rKneeX = Lerp(Lerp(20.0f, 34.0f, pull), 12.0f, ram);
            r.rAnkleX = Lerp(-8.0f, -24.0f, ram);
            break;
        }

        case SpecialKind::ArmBreak:
            // 피한 직후 상대 팔을 잡아 끌어내리고 다리로 꺾는다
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

        case SpecialKind::CounterDouble:
        {
            // 타격이 둘인 유일한 필살기.
            //  1타(counterFirstT) : 날아오는 주먹을 왼손으로 바깥으로 쳐낸다
            //  2타(specialImpactT): 오른손을 당겼다가 턱을 올려친다
            const float p = EaseOutQuart(glm::clamp(t / counterFirstT, 0.0f, 1.0f));
            const float mid = EaseOut(glm::clamp(
                (t - counterFirstT) / (specialImpactT - counterFirstT), 0.0f, 1.0f));

            // 상체 : 왼어깨를 밀어 쳐내고(-) 되감았다가 오른쪽으로 돈다(+)
            r.torsoTwistY = Lerp(Lerp(Lerp(-20.0f, -48.0f, p), -64.0f, mid), 12.0f, k);
            r.pelvisTwistY = Lerp(Lerp(0.0f, -16.0f, mid), 14.0f, k);
            r.torsoPitchX = Lerp(Lerp(Lerp(0.0f, 10.0f, p), 16.0f, mid), -8.0f, k);
            r.torsoRollZ = Lerp(Lerp(0.0f, 8.0f, mid), -12.0f, k);
            r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
            r.headPitch = Lerp(Lerp(0.0f, 8.0f, mid), -14.0f, k);
            // 웅크렸다가(mid) 턱을 올려치며 솟구친다(k)
            r.bodyBobY = Lerp(Lerp(Lerp(0.0f, -0.06f, p), -0.18f, mid), 0.16f, k);

            // 왼팔 : 쳐내고 나서 거둔다
            r.lShoulderX = Lerp(Lerp(Lerp(-60.0f, -88.0f, p), -40.0f, mid), 20.0f, k);
            r.lShoulderZ = Lerp(Lerp(Lerp(15.0f, -42.0f, p), 10.0f, mid), 10.0f, k);
            r.lElbowX = Lerp(Lerp(Lerp(-85.0f, -28.0f, p), -96.0f, mid), -108.0f, k);
            r.lFistScale = 1.0f + 0.45f * (p - p * p) * 4.0f * (1.0f - mid);

            // 오른팔 : 당겼다가(mid) 턱으로 올려친다(k)
            r.rShoulderX = Lerp(Lerp(-45.0f, 32.0f, mid), -98.0f, k);
            r.rShoulderZ = Lerp(Lerp(-15.0f, -22.0f, mid), 18.0f, k);
            r.rElbowX = Lerp(Lerp(-100.0f, -118.0f, mid), -8.0f, k);
            r.rFistScale = 1.0f + 0.7f * (k - k * k) * 4.0f;

            // 다리 : 접었다가 편다 (올려치는 힘이 바닥에서 올라온다)
            r.rHipX = Lerp(Lerp(12.0f, -30.0f, mid), 16.0f, k);
            r.rKneeX = Lerp(Lerp(20.0f, 62.0f, mid), 6.0f, k);
            r.lHipX = Lerp(Lerp(-15.0f, -38.0f, mid), -8.0f, k);
            r.lKneeX = Lerp(Lerp(20.0f, 62.0f, mid), 6.0f, k);
            break;
        }

        case SpecialKind::Flurry:
        {
            // ---- 빠른 연타 여섯 대 ----
            //
            // 왼손 잽 셋(0.24 / 0.36 / 0.48)과 오른손 스트레이트 둘(0.30 / 0.42)을
            // 번갈아 내고, 마지막(specialImpactT)에 오른손 한 방으로 끝낸다.
            // 팔마다 자기 타격들의 펄스를 **최댓값으로** 합치므로,
            // 한 팔이 돌아오는 중에 다음 타가 시작돼도 자세가 끊기지 않는다.
            float lThrust = 0.0f;
            float rThrust = 0.0f;
            for (int i = 0; i < flurryHitCount; ++i)
            {
                const float p = PunchPulse(t, flurryHitT[i], 0.045f, 0.038f);
                if (i % 2 == 0) lThrust = glm::max(lThrust, p);   // 짝수 = 왼손
                else            rThrust = glm::max(rThrust, p);   // 홀수 = 오른손 (마지막 5도 홀수)
            }
            // 마지막 한 방만 더 깊게 들어간다
            const float fin = PunchPulse(t, specialImpactT, 0.07f, 0.10f);

            // 첫 타 전에 가드를 올리고 파고든다
            const float ready = EaseOut(glm::clamp(t / flurryHitT[0], 0.0f, 1.0f));

            // 상체 : 치는 쪽으로 번갈아 비튼다 (왼손 -, 오른손 +)
            r.torsoTwistY = Lerp(Lerp(Lerp(-20.0f, -14.0f, ready), -46.0f, lThrust), 34.0f, rThrust);
            r.pelvisTwistY = Lerp(Lerp(0.0f, -12.0f, lThrust), 14.0f, rThrust);
            r.headYaw = -(r.torsoTwistY + r.pelvisTwistY) * 0.5f;
            // 앞으로 많이 숙이면 **내 눈도 앞으로 나가** 같은 문제가 생긴다. 조금만 숙인다.
            r.torsoPitchX = Lerp(Lerp(Lerp(0.0f, 6.0f, ready), 10.0f, glm::max(lThrust, rThrust)), 14.0f, k);
            r.torsoRollZ = Lerp(Lerp(0.0f, 6.0f, lThrust), -8.0f, rThrust);
            r.bodyBobY = Lerp(Lerp(Lerp(0.0f, -0.07f, ready), -0.12f, glm::max(lThrust, rThrust)), -0.16f, k);

            // 왼팔 : 가드에서 바로 나가는 잽
            r.lShoulderX = Lerp(Lerp(-60.0f, -88.0f, ready), -99.0f, lThrust);
            r.lElbowX = Lerp(Lerp(-85.0f, -106.0f, ready), -6.0f, lThrust);
            r.lShoulderZ = Lerp(Lerp(15.0f, 10.0f, ready), 2.0f, lThrust);
            r.lFistScale = 1.0f + 0.55f * lThrust;

            // 오른팔 : 스트레이트. 마지막 한 방은 더 멀리 민다
            r.rShoulderX = Lerp(Lerp(Lerp(-45.0f, -82.0f, ready), -97.0f, rThrust), -104.0f, fin);
            r.rElbowX = Lerp(Lerp(Lerp(-100.0f, -114.0f, ready), -8.0f, rThrust), -2.0f, fin);
            r.rShoulderZ = Lerp(Lerp(-15.0f, -10.0f, ready), -2.0f, rThrust);
            r.rFistScale = 1.0f + 0.55f * rThrust + 0.55f * fin;

            // 다리 : 앞발을 디디고 뒷발로 민다. 마지막에 체중을 싣는다
            r.lHipX = Lerp(Lerp(-15.0f, -30.0f, ready), -46.0f, fin);
            r.lKneeX = Lerp(Lerp(20.0f, 36.0f, ready), 22.0f, fin);
            r.rHipX = Lerp(Lerp(12.0f, 26.0f, ready), 4.0f, fin);
            r.rKneeX = Lerp(Lerp(20.0f, 32.0f, ready), 10.0f, fin);
            break;
        }

        default:
            break;
        }

        // 복귀 구간에서 기본 가드 자세로 되돌린다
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

    // 당하는 쪽 자세
    void UpdateSufferPose(Robot& r, float t)
    {
        const float k = glm::clamp((t - specialImpactT) / 0.14f, 0.0f, 1.0f);
        const float hit = EaseIn(k);

        switch (r.special)
        {
        case SpecialKind::Stomp:
            // 이미 누워 있다. 밟히는 순간 머리가 꺾이고 몸이 튄다.
            UpdateDownPose(r, 1.0f);
            r.headPitch = Lerp(20.0f, 48.0f, hit);
            r.bodyBobY = Lerp(-0.78f, -0.86f, hit);
            r.torsoRollZ = Lerp(0.0f, 10.0f, hit);
            break;

        case SpecialKind::KneeStrike:
        {
            // 붙들린 채 아래로 끌려 내려오다가(pull) 무릎에 복부를 찍혀 접힌다(hit)
            const float pull = EaseOut(glm::clamp(t / specialImpactT, 0.0f, 1.0f));
            UpdateGrabbedPose(r, t);

            // 시작값은 UpdateGrabbedPose 가 방금 넣어 둔 값을 그대로 쓴다.
            // 상수로 적어 두면 잡힌 자세를 고칠 때마다 여기서 팔이 튄다.
            // 너무 깊게 접으면 머리가 몸통 뒤로 숨어 카메라에 안 잡힌다
            r.torsoPitchX = Lerp(Lerp(r.torsoPitchX, 20.0f, pull), 42.0f, hit);
            r.bodyBobY = Lerp(Lerp(r.bodyBobY, -0.06f, pull), 0.04f, hit);
            r.headPitch = Lerp(r.headPitch, 30.0f, hit);
            r.lShoulderX = Lerp(r.lShoulderX, -62.0f, hit);  // 복부를 찍혀 팔이 올라온다
            r.rShoulderX = Lerp(r.rShoulderX, -62.0f, hit);
            r.lHipX = Lerp(r.lHipX, 36.0f, hit);             // 다리가 접히며 주저앉는다
            r.rHipX = Lerp(r.rHipX, 32.0f, hit);
            r.lKneeX = Lerp(r.lKneeX, 64.0f, hit);
            r.rKneeX = Lerp(r.rKneeX, 64.0f, hit);
            break;
        }

        case SpecialKind::WallSlam:
        {
            // 돌려세워져 벽을 보고 있다가 얼굴을 찍힌다.
            // 두 팔은 벽을 짚듯 바깥으로 벌어지고 다리가 꺾여 벽을 타고 주저앉는다.
            //
            // 몸이 벽 쪽으로 기울면 ResolveWallCollision 이 뿌리를 물려 주므로
            // **얼굴이 벽면에 닿은 채로** 멈춘다 (각도를 따로 맞출 필요가 없다).
            UpdateGrabbedPose(r, t);

            // 준비 구간에는 **벽 반대쪽으로 젖혀진다**(머리를 끌어내는 구간).
            // 그래야 찍힐 때 몸이 되돌아오는 거리가 생긴다.
            const float wind = EaseOut(glm::clamp(t / 0.42f, 0.0f, 1.0f));
            // 찍히는 순간의 채찍질. hit(0.55~0.69) 보다 **먼저** 끝나야
            // 몸이 벽에 닿는 타이밍과 맞는다.
            const float slam = EaseIn(glm::clamp((t - 0.42f) / (specialImpactT - 0.42f), 0.0f, 1.0f));

            r.torsoPitchX = Lerp(Lerp(Lerp(r.torsoPitchX, -24.0f, wind), 26.0f, slam), 32.0f, hit);
            r.headPitch = Lerp(Lerp(Lerp(r.headPitch, -18.0f, wind), 10.0f, slam), 16.0f, hit);
            r.bodyBobY = Lerp(Lerp(Lerp(r.bodyBobY, 0.06f, wind), -0.14f, slam), -0.26f, hit);
            const float brace = wind;

            // [중요] 두 팔은 **얼굴보다 앞으로 나가면 안 된다.**
            // 처음엔 벽을 짚는 모양(어깨 -124)으로 뒀는데, 그러면 주먹이 가장 앞선
            // 부위가 되어 ResolveWallCollision 이 그 손을 기준으로 뿌리를 물린다.
            // 실측에서 **얼굴이 벽에서 0.72 나 떨어진 채** 멈췄다 — 벽에 찍히는
            // 기술인데 손으로 버티고 선 꼴이었다.
            // 그래서 팔은 **바깥으로 벌어진 채 늘어뜨린다**(찍혀서 힘이 빠진 모양).
            // 팔꿈치도 펴야 한다. -34 만 남겨 뒀더니 전완이 앞으로 꺾여
            // 주먹이 다시 얼굴보다 앞섰다(얼굴~벽 0.51).
            // 준비 구간에서 **이미** 팔을 뒤로 빼 둔다. 찍히는 0.14초 동안 옮기면
            // 그 사이 프레임에서 주먹이 아직 앞에 있어 얼굴이 벽에 못 닿는다.
            r.lShoulderX = Lerp(Lerp(r.lShoulderX, 4.0f, brace), 14.0f, hit);
            r.rShoulderX = Lerp(Lerp(r.rShoulderX, 4.0f, brace), 14.0f, hit);
            r.lShoulderZ = Lerp(r.lShoulderZ, 58.0f, hit);
            r.rShoulderZ = Lerp(r.rShoulderZ, -58.0f, hit);
            r.lElbowX = Lerp(r.lElbowX, -8.0f, hit);
            r.rElbowX = Lerp(r.rElbowX, -8.0f, hit);

            r.lHipX = Lerp(r.lHipX, 26.0f, hit);
            r.rHipX = Lerp(r.rHipX, 22.0f, hit);
            r.lKneeX = Lerp(r.lKneeX, 70.0f, hit);
            r.rKneeX = Lerp(r.rKneeX, 70.0f, hit);
            break;
        }

        case SpecialKind::ArmBreak:
            // 팔이 꺾이며 주저앉는다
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

        case SpecialKind::CounterDouble:
        {
            // 1타 : 내밀던 오른팔이 바깥으로 쳐내어진다
            // 2타 : 턱을 올려 맞고 상체가 젖혀지며 발이 뜬다
            const float swat = EaseOut(glm::clamp((t - counterFirstT) / 0.12f, 0.0f, 1.0f));

            // 공격을 내밀던 자세에서 출발한다 (상수로 두면 그 순간 팔이 튄다)
            r.torsoTwistY = Lerp(Lerp(r.torsoTwistY, 28.0f, swat), 8.0f, hit);
            r.torsoPitchX = Lerp(Lerp(r.torsoPitchX, 14.0f, swat), -46.0f, hit);
            r.torsoRollZ = Lerp(Lerp(r.torsoRollZ, -10.0f, swat), 14.0f, hit);
            r.headPitch = Lerp(Lerp(r.headPitch, 10.0f, swat), -42.0f, hit);
            r.headYaw = Lerp(0.0f, -16.0f, hit);
            r.bodyBobY = Lerp(Lerp(r.bodyBobY, -0.05f, swat), 0.22f, hit);  // 턱을 맞고 뜬다

            r.rShoulderX = Lerp(Lerp(r.rShoulderX, -58.0f, swat), -14.0f, hit);
            r.rShoulderZ = Lerp(Lerp(r.rShoulderZ, -56.0f, swat), -42.0f, hit);
            r.rElbowX = Lerp(Lerp(r.rElbowX, -40.0f, swat), -88.0f, hit);
            r.lShoulderX = Lerp(r.lShoulderX, -6.0f, hit);
            r.lElbowX = Lerp(r.lElbowX, -28.0f, hit);
            r.lShoulderZ = Lerp(r.lShoulderZ, 34.0f, hit);

            r.lHipX = Lerp(Lerp(-15.0f, -8.0f, swat), -36.0f, hit);
            r.rHipX = Lerp(Lerp(12.0f, 6.0f, swat), -28.0f, hit);
            r.lKneeX = Lerp(20.0f, 48.0f, hit);
            r.rKneeX = Lerp(20.0f, 48.0f, hit);
            break;
        }

        case SpecialKind::Flurry:
        {
            // 연타를 맞는 쪽. 한 대 한 대에 머리가 **번갈아** 꺾이고(jolt),
            // 맞을수록 가드가 흘러내리며 몸이 주저앉는다(wear).
            // 마지막 한 방에 뒤로 넘어간다(hit).
            //
            // 거는 쪽보다 펄스의 lead 를 짧게(0.012) 주어야 **맞고 나서** 꺾인다.
            // 같은 값을 쓰면 때리기 전에 먼저 머리가 돌아간다.
            float joltL = 0.0f;
            float joltR = 0.0f;
            for (int i = 0; i < flurryHitCount; ++i)
            {
                const float p = PunchPulse(t, flurryHitT[i], 0.012f, 0.055f);
                if (i % 2 == 0) joltL = glm::max(joltL, p);
                else            joltR = glm::max(joltR, p);
            }
            const float jolt = glm::max(joltL, joltR);
            const float wear = EaseOut(glm::clamp(t / specialImpactT, 0.0f, 1.0f));

            // [중요] 맞을 때마다 **뒤로** 젖혀져야 한다.
            // 처음에는 앞으로 숙이게 했는데(+26), 상대는 카메라(내 눈) 쪽을 보고
            // 서 있으므로 숙이는 만큼 **머리가 카메라로 밀고 들어온다.**
            // 실측에서 카메라~머리가 1.30 -> 0.54 까지 좁혀져 화면이 통째로 막혔다.
            // 주먹에 맞은 머리가 뒤로 꺾이는 것이 사실적이기도 하다.
            r.torsoPitchX = Lerp(Lerp(Lerp(0.0f, -6.0f, wear), -20.0f, jolt), -44.0f, hit);
            r.torsoTwistY = Lerp(Lerp(0.0f, 16.0f, joltL), -18.0f, joltR);
            r.torsoRollZ = Lerp(Lerp(Lerp(0.0f, 9.0f, joltL), -9.0f, joltR), 12.0f, hit);
            r.headPitch = Lerp(Lerp(Lerp(0.0f, -4.0f, wear), -30.0f, jolt), -40.0f, hit);
            r.headYaw = Lerp(Lerp(Lerp(0.0f, 24.0f, joltL), -26.0f, joltR), -14.0f, hit);
            r.bodyBobY = Lerp(Lerp(Lerp(0.0f, -0.10f, wear), -0.15f, jolt), 0.20f, hit);

            // 가드를 올리고 버티다가 점점 흘러내린다
            r.lShoulderX = Lerp(Lerp(-60.0f, -42.0f, wear), -6.0f, hit);
            r.rShoulderX = Lerp(Lerp(-45.0f, -30.0f, wear), -10.0f, hit);
            r.lElbowX = Lerp(Lerp(-85.0f, -118.0f, wear), -30.0f, hit);
            r.rElbowX = Lerp(Lerp(-100.0f, -124.0f, wear), -86.0f, hit);
            r.lShoulderZ = Lerp(Lerp(15.0f, 26.0f, wear), 34.0f, hit);
            r.rShoulderZ = Lerp(Lerp(-15.0f, -26.0f, wear), -40.0f, hit);

            r.lHipX = Lerp(Lerp(-15.0f, -4.0f, wear), -36.0f, hit);
            r.rHipX = Lerp(Lerp(12.0f, 20.0f, wear), -26.0f, hit);
            r.lKneeX = Lerp(Lerp(20.0f, 42.0f, wear), 50.0f, hit);
            r.rKneeX = Lerp(Lerp(20.0f, 42.0f, wear), 50.0f, hit);
            break;
        }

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
        r.finishQueued = false;
        r.isAttackActive = false;
        r.attackHitDealt = false;
        r.flurryWindowTimer = 0.0f;   // 새 공격을 내면 이전 연타 창은 닫힌다

        if (type == 1)
        {
            if (step == 1)      ChangeState(r, RobotActionState::Attack, 0.30f); // 1타: 왼손 잽
            else if (step == 2) ChangeState(r, RobotActionState::Attack, 0.40f); // 2타: 오른손 스트레이트
            else                ChangeState(r, RobotActionState::Attack, 0.56f); // 3타: 오른손 어퍼컷
        }
        else if (type == 2)
        {
            if (step == 1)      ChangeState(r, RobotActionState::Attack, 0.52f); // 1타: 오른발 돌려차기
            else                ChangeState(r, RobotActionState::Attack, 0.62f); // 2타: 360도 회전 하이킥
        }
        else if (type == 3)
        {
            ChangeState(r, RobotActionState::Attack, groundKickSec);             // 다운 추격타
        }
        else if (type == 4)
        {
            ChangeState(r, RobotActionState::Attack, finishBlowSec);             // 피니쉬 블로우
        }
        else
        {
            ChangeState(r, RobotActionState::Attack, heavySwingSec);             // 큰 휘두르기
        }
    }

    void UpdateIdleAndWalkPose(Robot& r, const glm::vec2& moveInput, float dt)
    {
        ResetCombatModifiers(r);

        // 공중 점프 자세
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

        // 기본 가드 숨쉬기 자세
        r.idlePhase += dt * 4.5f;
        const float bob = std::sin(r.idlePhase);

        const float idleBobY = bob * 0.02f;
        const float idleTorsoTwist = -20.0f; // 왼어깨(+X)가 앞, 오른어깨(-X)가 뒤
        const float idleLShX = -60.0f - bob * 3.0f;
        const float idleLElbX = -85.0f + bob * 3.0f;
        const float idleRShX = -45.0f + bob * 3.0f;
        const float idleRElbX = -100.0f - bob * 3.0f;

        // 보행 자세 (walkAmount 0~1 로 부드럽게 블렌딩)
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
    // 원래 회피는 방향에 상관없이 무조건 "앞으로" 돌진했고 무적도 없어서,
    // 피해를 그대로 맞으면서 상대 품으로 뛰어드는 동작이었다.
    const float swayDuration = 0.38f;
    const float swayDistance = 2.00f;    // 전체 이동 거리
    const float swayInvulStart = 0.06f;  // 무적 시작 (정규화 t)
    const float swayInvulEnd = 0.62f;    // 무적 끝
    const float swayCooldown = 0.26f;    // 연타 방지

    // 빠지는 방향으로 몸을 기울여 "그 쪽으로 뺀다"가 보이게 한다.
    void UpdateDodgePose(Robot& r, float t)
    {
        // 중간에 가장 깊이 숙였다가 돌아온다
        const float s = (t < 0.45f) ? EaseOut(t / 0.45f)
                                    : 1.0f - EaseIn((t - 0.45f) / 0.55f);

        const float fwd = r.dodgeLocal.y;    // +앞 / -뒤
        const float side = r.dodgeLocal.x;   // +화면오른쪽 / -왼쪽
        const float sideAbs = std::fabs(side);

        r.bodyBobY = Lerp(0.0f, -0.16f, s);

        // torsoPitchX 양수 = 앞으로 숙임. 파고들 때(fwd +1) 숙이고 뺄 때(fwd -1) 젖힌다.
        r.torsoPitchX = Lerp(0.0f, 26.0f * fwd + 8.0f * sideAbs, s);
        // torsoRollZ 양수 = -X(화면 오른쪽)로 기운다
        r.torsoRollZ = Lerp(0.0f, 26.0f * side, s);
        r.torsoTwistY = Lerp(-20.0f, -20.0f + 28.0f * side, s);
        r.headYaw = -r.torsoTwistY;
        r.headPitch = Lerp(0.0f, -10.0f * fwd, s);

        // 가드는 올린 채로 뺀다 (회피 중에도 방어 자세)
        r.lShoulderX = Lerp(-60.0f, -90.0f, s);
        r.rShoulderX = Lerp(-45.0f, -80.0f, s);
        r.lElbowX = Lerp(-85.0f, -98.0f, s);
        r.rElbowX = Lerp(-100.0f, -108.0f, s);

        // 다리 : 미끄러지는 쪽으로 벌리고 무릎을 죽인다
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
                // [펀치 1타: 빠른 왼손 잽] (+X 왼어깨를 앞 +Z 로 밀어넣기 -> torsoTwistY 음수!)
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
                    StepForward(r, 2.5f * (1.0f - s), dt);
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
                // [펀치 2타: 허리 실은 오른손 스트레이트] (-X 오른어깨를 앞 +Z 로 -> torsoTwistY 양수!)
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
                    StepForward(r, 4.2f * (1.0f - s), dt);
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
            else
            {
                // [펀치 3타: 웅크렸다 솟구치는 오른손 어퍼컷]
                if (t < 0.30f)
                {
                    const float s = EaseIn(t / 0.30f);
                    r.isAttackActive = false;
                    // 웅크리면서 상대 쪽으로 파고든다.
                    // 앞의 두 타(잽·스트레이트)는 1.4 거리에서도 닿지만
                    // 어퍼컷은 주먹이 위로만 솟아서 1.0 밖이면 못 닿았다.
                    // 뻗을 때 보태는 것만으로는 모자라서 웅크릴 때부터 좁힌다.
                    StepForward(r, 3.0f, dt);
                    r.bodyBobY = Lerp(0.0f, -0.22f, s);
                    r.torsoPitchX = Lerp(0.0f, 28.0f, s);
                    r.torsoTwistY = Lerp(-20.0f, -55.0f, s);
                    r.torsoRollZ = Lerp(0.0f, 18.0f, s); // 오른쪽(-X)으로 낮춤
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
                    // 0.30~0.50 뻗기, 0.50~0.62 임팩트 유지.
                    // 예전에는 0.32 에 걸쳐 천천히 뻗어서 주먹이 가장 멀리 나가는
                    // 순간이 사실상 한 점뿐이었다. 겹침 여유가 8mm 까지 나와
                    // 프레임이 조금만 어긋나도 그냥 지나쳤다.
                    const float raw = glm::clamp((t - 0.30f) / 0.20f, 0.0f, 1.0f);
                    const float s = EaseOutBack(raw);
                    const float sClamp = glm::clamp(s, 0.0f, 1.0f);
                    const float hold = glm::clamp((t - 0.50f) / 0.12f, 0.0f, 1.0f);
                    r.isAttackActive = true;
                    // 뻗는 동안 + 유지하는 동안 계속 밀어 넣는다
                    StepForward(r, 3.8f * (1.0f - sClamp) + 1.6f * hold, dt);
                    r.bodyBobY = Lerp(-0.22f, 0.14f, s);
                    // 정점에서 골반+상체가 합쳐 +63도나 돌아가 있었다.
                    // 팔이 뻗는 "앞" 방향이 그만큼 옆으로 틀어져 주먹이 상대를 비껴갔다.
                    // 몸이 상대를 거의 정면으로 마주본 상태에서 주먹이 도착하게 줄인다.
                    r.pelvisTwistY = Lerp(-10.0f, 10.0f, sClamp);
                    // 뒤로 20도 젖히면 어깨가 z 로 0.2 가까이 물러난다.
                    // 솟구치는 맛은 bodyBobY 가 내고, 상체는 덜 젖혀 사거리를 번다.
                    r.torsoPitchX = Lerp(28.0f, -7.0f, s);
                    r.torsoTwistY = Lerp(-55.0f, 5.0f, sClamp);
                    r.torsoRollZ = Lerp(18.0f, -15.0f, sClamp);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.headPitch = Lerp(10.0f, -18.0f, sClamp);
                    // 주먹이 몸 바깥(-X)으로 0.6, 머리 위(y 2.6)까지 올라가서
                    // 상대 머리(x 0, y 2.15) 와 어느 거리에서도 닿지 않았다.
                    // 팔을 몸 안쪽으로 넘기고(+Z 회전) 덜 치켜올려 턱 높이에서 끝나게 한다.
                    // 주먹이 몸 바깥(-X 0.6)과 머리 위(y 2.6)로 가고, z 로는 오히려
                    // 몸 뒤(-0.24)에 머물러서 어느 거리에서도 닿지 않았다.
                    //  - rShoulderZ 를 +로 올려 팔을 몸 안쪽(중심선)으로 넘긴다
                    //  - 팔꿈치(-65)가 전완을 다시 수직으로 접어 전진 성분을 지웠다.
                    //    어깨를 덜 치켜올리고(-105) 팔꿈치를 펴서(-25) 앞위로 뻗게 한다
                    r.rShoulderX = Lerp(35.0f, -95.0f, s);
                    r.rShoulderZ = Lerp(-24.0f, 20.0f, sClamp);
                    // 팔꿈치가 15도만 남아도 전완이 그만큼 위로 꺾여 전진 성분을 깎는다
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
                    r.pelvisTwistY = Lerp(25.0f, 0.0f, s);
                    r.torsoPitchX = Lerp(-20.0f, 0.0f, s);
                    r.torsoTwistY = Lerp(38.0f, -20.0f, s);
                    r.torsoRollZ = Lerp(-15.0f, 0.0f, s);
                    r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                    r.headPitch = Lerp(-18.0f, 0.0f, s);
                    r.rShoulderX = Lerp(-150.0f, -45.0f, s);
                    r.rShoulderZ = Lerp(-5.0f, -15.0f, s);
                    r.rElbowX = Lerp(-65.0f, -100.0f, s);
                    r.rFistScale = 1.0f;
                    r.lShoulderX = Lerp(25.0f, -60.0f, s);
                    r.rHipX = Lerp(15.0f, 12.0f, s);   r.rKneeX = Lerp(5.0f, 20.0f, s);
                    r.lHipX = Lerp(-10.0f, -15.0f, s); r.lKneeX = Lerp(5.0f, 20.0f, s);
                }
            }
        }
        else if (r.attackType == 2)
        {
            if (r.comboStep == 1)
            {
                // [킥 1타: 오른발 돌려차기] (-X 오른다리를 옆(-X)으로 들기 -> rHipZ 음수, 상체는 왼쪽(+X) 기울기 -> torsoRollZ 음수!)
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
                    StepForward(r, 2.8f * (1.0f - s), dt);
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
            else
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
                    // 회전을 다리 뻗기보다 "늦게" 따라오게 한다.
                    //
                    // s 를 그대로 쓰면 발이 상대 정면을 지나는 시점(s=0.2)에
                    // 무릎이 아직 36도 접혀 있어 닿을락 말락 하고(여유 7cm),
                    // 정작 다리가 완전히 뻗는 s=0.5 에는 몸이 120도 돌아가 등지고 있다.
                    // 게다가 그 7cm 구간은 한 프레임보다 좁아(60fps 에서 s 가 0.27->0.44 로
                    // 건너뛴다) 실제로는 거의 빗나간다.
                    //
                    // s^2.36 으로 늦추면 다리가 최대로 뻗는 순간(s=0.5)에 회전이 50도라
                    // 발이 정확히 상대를 향한다. 겹침 여유가 7cm -> 37cm 로 늘고
                    // 사거리도 1.3 -> 1.6 이 된다. 한 바퀴(360도)는 그대로 돈다.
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
        }
        else if (r.attackType == 3)
        {
            // [다운 추격타] 누워 있는 상대를 오른발로 낮게 찬다.
            // 필살기(밟기)와 달리 조건부로 나가는 평범한 공격이라 짧고 약하다.
            // 위로 들었다 내리찍는 "밟기" 가 아니라,
            // 다리를 뒤로 당겼다가 앞으로 휘두르는 "낮은 발차기" 다.
            // (밟기는 K 로 나가는 필살기 Stomp 쪽이다)
            if (t < 0.30f)
            {
                // 다리를 뒤로 당기고 무릎을 접는다 (백스윙)
                const float s = EaseOut(t / 0.30f);
                r.isAttackActive = false;

                // 다리를 당기면서 상대 쪽으로 걸어 들어간다.
                // 발을 뻗는 구간에 들어가기 전에 거리를 다 좁혀 둬야 한다.
                StepForward(r, r.lungeSpeed, dt);

                r.bodyBobY = Lerp(0.0f, -0.04f, s);
                r.torsoPitchX = Lerp(0.0f, 12.0f, s);     // 살짝 앞으로 숙인다
                r.torsoTwistY = Lerp(-20.0f, -34.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(0.0f, 18.0f, s);
                r.rHipX = Lerp(12.0f, 46.0f, s);          // 허벅지를 뒤로
                r.rKneeX = Lerp(20.0f, 78.0f, s);         // 종아리를 접는다
                r.rAnkleX = Lerp(-8.0f, -18.0f, s);
                r.lHipX = Lerp(-15.0f, -6.0f, s);         // 축발을 디딘다
                r.lKneeX = Lerp(20.0f, 14.0f, s);
                r.lShoulderX = Lerp(-60.0f, -74.0f, s);
                r.rShoulderX = Lerp(-45.0f, -16.0f, s);
            }
            else if (t < 0.50f)
            {
                // 앞으로 휘두르며 무릎을 편다 (채찍처럼)
                const float s = EaseOutQuart((t - 0.30f) / 0.20f);
                r.isAttackActive = true;

                // 체중을 실어 조금 더 밀고 들어간다.
                // 발이 상대 몸을 "스쳐 지나가는" 게 아니라 "쓸고 지나가게" 된다.
                StepForward(r, 1.6f * (1.0f - s), dt);

                r.bodyBobY = Lerp(-0.04f, -0.10f, s);
                r.torsoPitchX = Lerp(12.0f, -10.0f, s);   // 반동으로 상체가 젖혀진다
                r.torsoTwistY = Lerp(-34.0f, 6.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(18.0f, 26.0f, s);
                r.rHipX = Lerp(46.0f, -68.0f, s);         // 뒤 -> 앞으로 114도 스윙
                r.rKneeX = Lerp(78.0f, 4.0f, s);          // 임팩트에서 쭉 편다
                r.rAnkleX = Lerp(-18.0f, 30.0f, s);       // 발등으로 찬다
                r.lHipX = Lerp(-6.0f, 16.0f, s);
                r.lKneeX = Lerp(14.0f, 22.0f, s);
                r.lShoulderX = Lerp(-74.0f, -30.0f, s);
                r.rShoulderX = Lerp(-16.0f, -62.0f, s);
                r.rFootScale = 1.0f + 1.8f * (s - s * s); // 닿는 순간 발이 커진다
            }
            else if (t < 0.62f)
            {
                // 뻗은 다리를 짧게 "밀어 넣고" 유지한다 (팔로스루).
                //
                // 발이 가장 멀리 나가는 순간은 스윙이 끝나는 한 점뿐이다.
                // 거기서 바로 다리를 거두면 판정 구간이 사실상 한 프레임이라,
                // 프레임이 낮은 날에는 발끝이 상대를 그냥 지나쳐 버린다
                // (실제로 여유가 -0.004 까지 나왔다 — 1cm 차이로 빗나갈 뻔했다).
                // 뻗은 자세를 0.08초 유지해 여러 프레임에 걸쳐 닿게 한다.
                const float s = EaseOut((t - 0.50f) / 0.12f);
                r.isAttackActive = true;

                r.bodyBobY = -0.10f;
                r.torsoPitchX = Lerp(-10.0f, -14.0f, s);
                r.torsoTwistY = Lerp(6.0f, 10.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = 26.0f;
                r.rHipX = Lerp(-68.0f, -76.0f, s);        // 조금 더 밀어 넣는다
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
                // 다리를 거둔다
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
            // [피니쉬 블로우] 약공격(J) 3타 뒤에만 나가는 마무리 앞차기.
            //
            // 용과 같이의 피니쉬 블로우처럼 "한 박자 크게 당겼다가 꽂는" 모양이다.
            // 무릎을 가슴까지 올렸다가(차징) 종아리를 쭉 펴서 밀어 찬다.
            // 돌려차기/하이킥과 달리 옆으로 돌지 않는다 — 정면으로 밀어내는 기술이라
            // 몸을 비틀지 않아야 발이 상대 몸통 한가운데로 간다.
            if (t < 0.30f)
            {
                // 차징 : 몸을 젖히며 무릎을 가슴까지 올린다. 동시에 성큼 다가간다.
                const float s = EaseOut(t / 0.30f);
                r.isAttackActive = false;

                // 약 3타까지 오면 상대가 조금 물러나 있다. 걸어 들어가며 쌓는다.
                StepForward(r, 2.6f, dt);

                r.bodyBobY = Lerp(0.0f, 0.08f, s);
                r.torsoPitchX = Lerp(0.0f, -18.0f, s);
                r.torsoTwistY = Lerp(-20.0f, -10.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(0.0f, -6.0f, s);
                r.rHipX = Lerp(12.0f, -100.0f, s);    // 무릎을 가슴까지
                r.rKneeX = Lerp(20.0f, 100.0f, s);    // 종아리를 접는다
                r.rAnkleX = Lerp(-8.0f, -28.0f, s);
                r.lHipX = Lerp(-15.0f, -2.0f, s);     // 축발
                r.lKneeX = Lerp(20.0f, 14.0f, s);
                r.lShoulderX = Lerp(-60.0f, -86.0f, s);   // 왼팔은 가드
                r.lElbowX = Lerp(-85.0f, -104.0f, s);
                r.rShoulderX = Lerp(-45.0f, -18.0f, s);   // 오른팔은 뒤로 젖힌다
                r.rElbowX = Lerp(-75.0f, -112.0f, s);
            }
            else if (t < 0.52f)
            {
                // 밀어 찬다 : 허벅지는 높이 둔 채 종아리만 쭉 편다
                const float s = EaseOutQuart((t - 0.30f) / 0.22f);
                r.isAttackActive = true;

                StepForward(r, 2.0f * (1.0f - s), dt);

                r.bodyBobY = Lerp(0.08f, -0.02f, s);
                r.torsoPitchX = Lerp(-18.0f, 8.0f, s);
                r.torsoTwistY = Lerp(-10.0f, 4.0f, s);
                r.headYaw = -r.torsoTwistY;
                r.headPitch = Lerp(-6.0f, 10.0f, s);
                r.rHipX = Lerp(-100.0f, -95.0f, s);   // 허벅지는 가슴 높이를 유지
                r.rKneeX = Lerp(100.0f, 2.0f, s);     // 이게 "미는" 힘이다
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
                // 임팩트 유지 : 뻗은 다리를 한 번 더 밀어 넣는다.
                // (다운 추격타에서 배운 것 - 최대로 뻗는 "한 점" 에서만 겹치면
                //  프레임이 낮은 날 그냥 지나쳐 버린다)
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
                // 다리를 내리고 자세를 되돌린다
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
        else
        {
            // [큰 휘두르기] 적 전용 - "예고 동작" 이 큰 공격.
            //
            // 적은 행동 트리가 없는 "회피를 시험할 상대" 다(제안서). 그런데
            // 예전처럼 잽(0.30초, 때리는 구간이 0.1초)만 내면 스웨이 타이밍을
            // 맞출 방법이 없어서 조건 4(팔 꺾기)를 확인하기가 거의 불가능했다.
            // 그래서 0.5초 동안 크게 당겼다가 휘두르는 기술 하나를 따로 뒀다.
            if (t < 0.48f)
            {
                // 당기기 - 오른팔을 몸 바깥으로 크게 젖히고 상체를 반대로 꼰다.
                // 길고(약 0.5초) 실루엣이 커서 "지금 온다" 를 읽을 수 있다.
                const float s = EaseOut(t / 0.48f);
                r.isAttackActive = false;
                r.bodyBobY = Lerp(0.0f, -0.10f, s);
                r.pelvisTwistY = Lerp(0.0f, -22.0f, s);
                r.torsoTwistY = Lerp(-20.0f, -72.0f, s);
                r.torsoPitchX = Lerp(0.0f, -10.0f, s);      // 살짝 젖힌다
                r.headYaw = -(r.pelvisTwistY + r.torsoTwistY);
                r.rShoulderX = Lerp(-45.0f, 58.0f, s);      // 팔을 뒤로
                r.rShoulderZ = Lerp(-15.0f, -58.0f, s);     // 몸 바깥으로 크게
                r.rElbowX = Lerp(-100.0f, -18.0f, s);       // 거의 편 채로 당긴다
                r.lShoulderX = Lerp(-60.0f, -96.0f, s);     // 왼팔은 가드
                r.lElbowX = Lerp(-85.0f, -104.0f, s);
                r.rHipX = Lerp(12.0f, 26.0f, s);   r.rKneeX = Lerp(20.0f, 42.0f, s);
                r.lHipX = Lerp(-15.0f, -26.0f, s); r.lKneeX = Lerp(20.0f, 42.0f, s);
            }
            else if (t < 0.64f)
            {
                // 휘두르기 - 바깥에서 안으로 쓸어 들어온다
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
                // 팔로스루 - 뻗은 팔을 유지해 닿는 시간을 넓게 둔다.
                // 스웨이 무적이 0.21초라 때리는 구간이 그만큼은 돼야
                // "피했다" 가 눈에 보이고 조건 4 도 안정적으로 열린다.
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
                // 회수 - 크게 휘두른 만큼 크게 빈다 (헛치면 반격당한다)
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

namespace
{
    // 적 개체별 강조색. 머리/코/양팔만 바꾸고 몸통·다리는 공용 어두운 색을 쓴다.
    const glm::vec3 enemyAccent[][3] = {
        { glm::vec3(0.42f, 0.36f, 0.44f), glm::vec3(0.95f, 0.85f, 0.20f), glm::vec3(0.55f, 0.16f, 0.42f) },
        { glm::vec3(0.30f, 0.44f, 0.40f), glm::vec3(0.35f, 0.95f, 0.75f), glm::vec3(0.14f, 0.48f, 0.42f) },
        { glm::vec3(0.46f, 0.34f, 0.30f), glm::vec3(0.98f, 0.55f, 0.25f), glm::vec3(0.58f, 0.24f, 0.12f) },
        { glm::vec3(0.32f, 0.34f, 0.50f), glm::vec3(0.45f, 0.70f, 0.98f), glm::vec3(0.18f, 0.30f, 0.62f) },
        { glm::vec3(0.46f, 0.30f, 0.46f), glm::vec3(0.92f, 0.40f, 0.85f), glm::vec3(0.50f, 0.14f, 0.52f) },
        { glm::vec3(0.40f, 0.44f, 0.30f), glm::vec3(0.80f, 0.95f, 0.30f), glm::vec3(0.36f, 0.50f, 0.12f) },
    };

    const int enemyAccentCount =
        static_cast<int>(sizeof(enemyAccent) / sizeof(enemyAccent[0]));
}

int EnemyPaletteCount()
{
    return enemyAccentCount;
}

const RobotPalette& EnemyPalette(int index)
{
    static RobotPalette cache[enemyAccentCount];
    static bool built = false;

    if (!built)
    {
        const RobotPalette& base = EnemyPalette();
        for (int i = 0; i < enemyAccentCount; ++i)
        {
            cache[i] = base;
            cache[i].head = enemyAccent[i][0];
            cache[i].nose = enemyAccent[i][1];
            cache[i].leftArm = enemyAccent[i][2];
            cache[i].rightArm = enemyAccent[i][2];
        }
        built = true;
    }

    const int i = ((index % enemyAccentCount) + enemyAccentCount) % enemyAccentCount;
    return cache[i];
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

    // 잡은 채로 때리기 : 잡기를 유지한 채 Attack 으로 들어간다.
    //
    // 왼팔로 붙들고 있으므로 왼손 잽(1타)은 나갈 수 없다.
    // 오른손 공격인 2타(스트레이트)와 3타(어퍼컷)만 번갈아 나간다.
    if (r.state == RobotActionState::Grab && r.grabHoldRemain > 0.0f)
    {
        const int nextStep = (r.attackType == 1 && r.comboStep == 2) ? 3 : 2;
        r.attackFromGrab = true;
        BeginAttackStep(r, 1, nextStep);
        return;
    }

    if (r.state == RobotActionState::IdleMove)
    {
        const int nextStep = (r.attackType == 1 && r.comboWindowTimer > 0.0f) ? (r.comboStep % 3) + 1 : 1;
        BeginAttackStep(r, 1, nextStep);
    }
    else if (r.state == RobotActionState::Attack && r.attackType == 1 && r.comboStep < 3)
    {
        if (r.stateTimer / r.stateDuration >= 0.40f)
            r.comboQueued = true;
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

    // 잡은 채로 차기. 360도 회전 하이킥(2타)은 상대를 붙든 채로는 말이 안 되므로
    // 잡은 상태에서는 1타(돌려차기)만 나간다.
    if (r.state == RobotActionState::Grab && r.grabHoldRemain > 0.0f)
    {
        r.attackFromGrab = true;
        BeginAttackStep(r, 2, 1);
        return;
    }

    if (r.state == RobotActionState::IdleMove)
    {
        const int nextStep = (r.attackType == 2 && r.comboWindowTimer > 0.0f) ? (r.comboStep % 2) + 1 : 1;
        BeginAttackStep(r, 2, nextStep);
    }
    else if (r.state == RobotActionState::Attack && r.attackType == 2 && r.comboStep < 2)
    {
        if (r.stateTimer / r.stateDuration >= 0.45f)
            r.comboQueued = true;
    }
}

bool TryFinishBlow(Robot& r)
{
    if (!r.onGround) return false;

    // 약공격(J) 3타를 낸 직후에만 열린다. 용과 같이의 약-약-약-강 과 같은 규칙이다.
    //
    // "3타를 예약만 해 둔 상태"(2타를 치는 중에 J 를 이미 눌러 둔 상태)도 받아 준다.
    // 빠르게 J J J L 을 두드리면 L 이 2타 구간에 도착하는데, 그때 거절하면
    // 입력이 통째로 사라져 "연계가 가끔 안 먹는" 느낌이 된다.
    const bool onThirdHit =
        (r.comboStep == 3) ||
        (r.comboStep == 2 && r.comboQueued && r.state == RobotActionState::Attack);

    if (r.attackType != 1 || !onThirdHit) return false;

    // 잡은 채로는 안 나간다. 붙든 상대에게 앞차기를 날리면 놓은 것처럼 보이고,
    // 잡기 콤보는 이미 2타<->3타 전용 흐름을 따로 갖고 있다.
    if (r.attackFromGrab || IsRobotGrabbing(r)) return false;

    // (a) 3타 모션 중이면 예약해 두고 끝자락에 이어서 낸다
    if (r.state == RobotActionState::Attack && r.stateDuration > 0.0f)
    {
        if (r.stateTimer / r.stateDuration < 0.25f) return false;
        r.finishQueued = true;
        return true;
    }

    // (b) 3타가 막 끝났고 콤보 창(0.45초)이 살아 있으면 바로 낸다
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

    // 누운 상대를 똑바로 마주 본다. 넉백 방향이 비스듬했으면
    // 그대로 차면 발이 옆을 스친다(화면에서는 맞은 것처럼 보이는데 판정이 빗나간다).
    if (dist > 1e-4f)
        attacker.yawDeg = glm::degrees(std::atan2(d.x, d.z));

    // 모자란 거리는 백스윙(groundKickWindup) 동안 걸어 들어가 메운다.
    const float need = glm::max(0.0f, dist - groundKickStandoff);
    attacker.lungeSpeed = need / (groundKickSec * groundKickWindup);

    return true;
}

void HitRobotWhileDown(Robot& r, float extraLieSeconds)
{
    if (r.state != RobotActionState::Down) return;

    // 타이머를 되돌려 누운 시간을 늘린다. 넘어지는 구간보다 앞으로는 가지 않는다.
    r.stateTimer = glm::max(downFallSec, r.stateTimer - extraLieSeconds);
}

void StartRobotDodge(Robot& r, const glm::vec2& moveInput)
{
    if (!r.onGround) return;
    if (r.dodgeCooldown > 0.0f) return;

    // 기본 상태에서, 그리고 공격 모션 후반부(62% 이후)에서 캔슬로 나간다.
    // 공격을 지르고 나서 바로 몸을 뺄 수 있어야 치고 빠지는 맛이 산다.
    const bool fromIdle = (r.state == RobotActionState::IdleMove);
    const bool cancelFromAttack =
        r.state == RobotActionState::Attack && !r.attackFromGrab &&
        r.stateDuration > 0.0f && (r.stateTimer / r.stateDuration) >= 0.62f;

    if (!fromIdle && !cancelFromAttack) return;

    // 방향 : 입력이 없으면 뒤로 뺀다
    glm::vec2 dir = moveInput;
    if (glm::dot(dir, dir) < 0.04f) dir = glm::vec2(0.0f, -1.0f);
    else                            dir = glm::normalize(dir);

    r.dodgeLocal = dir;

    const float yaw = glm::radians(r.yawDeg);
    const glm::vec3 forward{ std::sin(yaw), 0.0f, std::cos(yaw) };
    const glm::vec3 right{ -std::cos(yaw), 0.0f, std::sin(yaw) };   // 화면 오른쪽
    r.dodgeDir = glm::normalize(forward * dir.y + right * dir.x);

    r.isAttackActive = false;
    r.attackFromGrab = false;
    r.comboQueued = false;
    r.finishQueued = false;
    r.comboStep = 0;
    r.comboWindowTimer = 0.0f;
    r.flurryWindowTimer = 0.0f;   // 다른 행동을 시작하면 연타 창은 닫힌다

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

    // 잡고 있는 동안(때리는 중 포함) 남은 시간이 줄어든다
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

    // 연타 창은 **공격 중에도 흘러야 한다.** 큰 휘두르기는 모션 46% 지점에서
    // 맞으므로, Attack 을 빼고 재면 남은 모션 동안 시간이 멈춰 있게 된다.
    if (r.flurryWindowTimer > 0.0f)
        r.flurryWindowTimer = glm::max(0.0f, r.flurryWindowTimer - dt);

    // ---- 중력 / 착지 처리 (모든 상태에서 공통 유지) ----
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

        // 거리 곡선 D*(1-(1-t)^3) 의 미분. 초반에 확 빠지고 끝에서 멎는다.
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
        // 공격 중에도 살짝 방향 전환은 허용하면 조작감이 좋아짐
        r.yawDeg -= turnInput * (turnSpeedDeg * 0.25f) * dt;
        UpdateAttackPose(r, dt);

        // 잡은 채로 때릴 때는 붙드는 팔을 공격 자세가 건드리지 못하게 덮어쓴다.
        // (공격 모션은 양팔을 다 쓰므로 그대로 두면 놓은 것처럼 보인다)
        //
        // 잡기는 왼팔로 한다. 잡은 채 나가는 공격은 전부 오른손/오른발이므로
        // 보통은 왼팔만 고정하면 된다. 혹시 왼손 공격이 들어오면
        // 그때는 반대로 오른팔이 붙들게 해 둔다(안전장치).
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

        // 피니쉬 블로우 예약이 콤보 선입력보다 먼저다.
        // 약 3타 모션 끝자락에서 바로 이어져야 "연계" 로 읽힌다.
        // 피니쉬 블로우는 "3타 모션 중" 에만 터진다. 2타를 치는 중에 예약해 뒀다면
        // 아래 콤보 분기가 먼저 3타로 넘겨 주고, 그 3타 끝자락에서 여기로 들어온다.
        if (r.finishQueued && r.comboStep >= 3 &&
            (r.stateTimer / r.stateDuration >= 0.76f))
        {
            BeginAttackStep(r, 4, 1);
        }
        else if (r.comboQueued && (r.stateTimer / r.stateDuration >= 0.82f))
        {
            // BeginAttackStep 이 선입력을 전부 지우므로 피니쉬 예약만 되살린다
            const bool keepFinish = r.finishQueued;
            BeginAttackStep(r, r.attackType, r.comboStep + 1);
            r.finishQueued = keepFinish;
        }
        else if (r.stateTimer >= r.stateDuration)
        {
            r.isAttackActive = false;
            ResetCombatModifiers(r);
            r.comboWindowTimer = 0.45f;

            // 잡기 시간이 남아 있으면 다시 붙든 자세로 돌아간다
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
        // 넉백 : 지수 감쇠하며 뒤로 밀린다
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
        // 넘어짐 -> 누워 있음 -> 일어남. 체력이 0 이면 일어나지 않는다.
        r.pos += r.knockVel * dt;
        r.knockVel -= r.knockVel * SmoothFactor(5.0f, dt);
        ClampInsideRoom(r.pos, RobotSpec::bodyRadius);

        // 누워 있는 시간은 이번 다운마다 다르다 (필살기를 맞으면 짧다)
        const float lie = r.downLieTimer;
        const float tt = r.stateTimer;

        // 체력이 0 이고 **되살아나지 않는** 로봇은 누운 자세에서 멈춘다.
        // 일어나는 구간으로 넘어가지 않게 자세도 1.0 에 붙들어 둔다 —
        // 안 그러면 쓰러진 채로 몸만 천천히 일어서는 그림이 된다.
        const bool stayDown = r.IsDefeated();

        if (tt < downFallSec)
            UpdateDownPose(r, EaseIn(tt / downFallSec));
        else if (stayDown || tt < downFallSec + lie)
            UpdateDownPose(r, 1.0f);
        else
            UpdateDownPose(r, 1.0f - EaseOut((tt - downFallSec - lie) / downRiseSec));

        if (!stayDown && r.stateTimer >= r.stateDuration)
        {
            // 되살아나는 로봇(플레이어)은 쓰러져도 체력을 채우고 일어난다.
            // 연습장이라 혼자 남아도 계속 움직일 수 있어야 하기 때문이다.
            // 적은 revivesOnDown 이 false 라 위 stayDown 에서 걸러진다.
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
        // 붙든 채로 걸어갈 수 있다.
        //
        // 제안서의 조건 3 은 "상대를 벽으로 밀어붙여" 마무리하는 기술인데,
        // 잡은 동안 제자리에 묶여 있으면 상대를 벽까지 데려갈 방법이 없다.
        // 넉백으로 밀려나기를 기다리는 수밖에 없어서 조건 3 을 띄우는 것이
        // 사실상 불가능했다. 이제 붙든 채 걸어서 벽으로 몰 수 있다.
        // (상대는 Special.cpp 의 HoldVictimInFront 가 매 프레임 정면에 붙여 둔다)
        r.yawDeg -= turnInput * (turnSpeedDeg * 0.7f) * dt;

        const glm::vec3 forward = RobotForward(r);
        const glm::vec3 right{ -std::cos(glm::radians(r.yawDeg)), 0.0f,
                                std::sin(glm::radians(r.yawDeg)) };

        r.pos += (forward * moveInput.y + right * moveInput.x)
               * (moveSpeed * grabMoveScale) * dt;
        ClampInsideRoom(r.pos, RobotSpec::bodyRadius);

        const float target = glm::length(moveInput);
        r.walkAmount += (target - r.walkAmount) * SmoothFactor(10.0f, dt);
        r.walkPhase += dt * swingSpeed * r.walkAmount
                     * ((moveInput.y < -0.1f) ? -1.0f : 1.0f);

        UpdateGrabPose(r, r.stateTimer);

        // 자세를 덮어쓴 뒤에 걸음을 얹는다. 안 그러면 붙든 채 미끄러져 간다.
        const float swing = std::sin(r.walkPhase) * 16.0f * r.walkAmount;
        r.lHipX += swing;
        r.rHipX -= swing;

        // 오래 붙잡고 있을 수는 없다. 남은 시간은 때리는 동안에도 계속 줄어든다.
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

        // 서 있던 자리에서 상대에게 달려드는 구간.
        // 다 붙으면 specialApproachSec 를 0 으로 꺼서 Special.cpp 가
        // 그때부터 상대를 정면에 붙들게 한다.
        if (r.specialApproachSec > 0.0f)
        {
            const float a = glm::clamp(r.stateTimer / r.specialApproachSec, 0.0f, 1.0f);
            const glm::vec3 p = glm::mix(r.specialFromPos, r.specialToPos, EaseOut(a));
            r.pos.x = p.x;
            r.pos.z = p.z;
            if (a >= 1.0f) r.specialApproachSec = 0.0f;
        }

        UpdateUltimatePose(r, t);

        // 타격 판정 구간 (기본 공격과 같은 방식으로 Special 쪽이 읽는다)
        if (r.special == SpecialKind::CounterDouble)
        {
            // 카운터 더블만 타격이 둘이다. 창을 두 번 열고,
            // 사이에서 attackHitDealt 를 되돌려 둘째 타가 들어가게 한다.
            const bool first = (t >= counterFirstT && t <= counterFirstT + 0.07f);
            const bool second = (t >= specialImpactT && t <= specialImpactT + 0.10f);

            if (!first && !second && t > counterFirstT && t < specialImpactT)
                r.attackHitDealt = false;

            r.isAttackActive = first || second;
        }
        else if (r.special == SpecialKind::Flurry)
        {
            // 연타는 창이 여섯 개다. **창 밖에서** attackHitDealt 를 되돌려 주면
            // 창 하나당 정확히 한 대씩 들어간다 (창 안에서 풀면 한 타가 중복된다).
            bool inWindow = false;
            for (int i = 0; i < flurryHitCount; ++i)
            {
                if (t >= flurryHitT[i] && t <= flurryHitT[i] + flurryHitWindow)
                {
                    inWindow = true;
                    break;
                }
            }
            if (!inWindow) r.attackHitDealt = false;
            r.isAttackActive = inWindow;
        }
        else
        {
            r.isAttackActive = (t >= specialImpactT && t <= specialImpactT + 0.10f);
        }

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
            // 필살기를 맞은 쪽은 바닥에 쓰러진 채로 끝난다.
            // 어떤 기술이었는지는 지우기 전에 읽어 둬야 한다.
            const SpecialKind kind = r.special;

            r.special = SpecialKind::None;
            ResetCombatModifiers(r);

            // 맞은 모션이 몸을 앞으로 접었으면 앞으로 엎어져야 자연스럽다.
            // 뒤로 눕히면 "나를 향해 쓰러지다가 반대 방향으로 누워 있는" 꼴이 된다.
            // 벽꽂기는 **얼굴을 벽에 찍히므로** 벽 쪽으로(앞으로) 엎어진다.
            //
            // ⚠️ 밟기(Stomp)는 예외다. 서 있는 상대를 쓰러뜨리는 기술이 아니라
            //    "이미 누워 있는" 상대에게 거는 기술이라, 여기서 방향을 건드리면
            //    밟히고 난 직후 누워 있던 몸이 통째로 뒤집혀
            //    갑자기 플레이어 쪽으로 다시 쓰러지는 것처럼 보인다.
            //    (연출 중에는 UpdateSufferPose 가 r.downDir 를 그대로 쓰므로
            //     여기서만 바꾸면 그 한 프레임에 180도 돌아간다)
            // 턱을 올려 맞은 카운터 더블만 뒤로 젖혀져 눕는다
        // 턱을 올려 맞는 카운터 더블과, 마지막 스트레이트에 날아가는 연타는 **뒤로** 넘어간다.
        if (kind == SpecialKind::CounterDouble || kind == SpecialKind::Flurry) r.downDir = 1.0f;
            else if (kind != SpecialKind::Stomp) r.downDir = -1.0f;

            r.downLieTimer = downLieAfterSpecial;

            ChangeState(r, RobotActionState::Down,
                downFallSec + downLieAfterSpecial + downRiseSec);

            // 바로 눕히면 서 있던 자세에서 바닥으로 순간이동한 것처럼 보인다.
            // 넘어지는 구간의 55% 지점부터 이어 재생하면 직전 자세와 거의 맞물린다
            // (필살기를 맞은 쪽은 이미 머리가 1.79 까지 내려와 있다.
            //  35% 에서 이으면 머리가 2.05 로 0.26 되올라갔다가 다시 떨어졌다).
            // 밟기는 이미 완전히 누워 있으므로 넘어지는 구간을 통째로 건너뛴다.
            const float resumeAt = 0.55f;
            r.stateTimer = (kind == SpecialKind::Stomp)
                ? downFallSec
                : downFallSec * resumeAt;

            // 전환한 이 프레임부터 바로 쓰러진 자세로 그린다.
            // 그냥 두면 방금 ResetCombatModifiers 로 자세를 지운 채 한 프레임이
            // 그려져서, 누워 있던 적이 한 순간 벌떡 서 보인다
            // (실측: 머리 높이가 0.37 -> 1.29 -> 0.45 로 한 프레임 튀었다).
            UpdateDownPose(r, (kind == SpecialKind::Stomp) ? 1.0f : EaseIn(resumeAt));
        }
        break;
    }

    // 혹시 빠뜨린 상태가 생겨도 영원히 갇히지 않도록 남겨 두는 안전장치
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
    p.rFootScale = r.rFootScale;

    // [0] 골반(하체 기준점: 바닥에서 다리 길이 0.9f 위)
    p.pelvis = glm::translate(p.root, glm::vec3(0.0f, legLength + r.bodyBobY, 0.0f));
    p.pelvis = glm::rotate(p.pelvis, glm::radians(r.spinYawOffset + r.pelvisTwistY), yAxis);

    // [1] 허리(상체 3축 회전) -> 몸통 중심은 허리에서 +0.5f 위 (서 있을 때 y = 1.4f)
    glm::mat4 waist = glm::rotate(p.pelvis, glm::radians(r.torsoTwistY), yAxis);
    waist = glm::rotate(waist, glm::radians(r.torsoPitchX), xAxis);
    waist = glm::rotate(waist, glm::radians(r.torsoRollZ), zAxis);
    p.torso = glm::translate(waist, glm::vec3(0.0f, torsoCenter.y - legLength, 0.0f));

    // [2] 목 -> 머리 중심 (서 있을 때 y = 2.15f, Camera의 RobotEyePos / RobotHeadPos 와 완벽 호환!)
    const float neckY = torsoCenter.y - legLength + torsoSize.y * 0.5f; // 1.0f
    glm::mat4 neck = glm::translate(waist, glm::vec3(0.0f, neckY, 0.0f));
    neck = glm::rotate(neck, glm::radians(r.headYaw), yAxis);
    neck = glm::rotate(neck, glm::radians(r.headPitch), xAxis);
    p.head = glm::translate(neck, glm::vec3(0.0f, headSize.y * 0.5f, 0.0f));

    // [3] 왼팔 (+X: 어깨 -> 상완 -> 팔꿈치 -> 하완 -> 주먹)
    const glm::vec3 lShLocal{ leftShoulder.x, leftShoulder.y - legLength, leftShoulder.z };
    p.leftArm = glm::translate(waist, lShLocal);
    p.leftArm = glm::rotate(p.leftArm, glm::radians(r.lShoulderX), xAxis);
    p.leftArm = glm::rotate(p.leftArm, glm::radians(r.lShoulderZ), zAxis);

    p.leftForearm = glm::translate(p.leftArm, glm::vec3(0.0f, -upperArmLen, 0.0f));
    p.leftForearm = glm::rotate(p.leftForearm, glm::radians(r.lElbowX), xAxis);

    p.leftHand = glm::translate(p.leftForearm, glm::vec3(0.0f, -(lowerArmLen + fistSize * 0.4f), 0.0f));

    // [4] 오른팔 (-X: 어깨 -> 상완 -> 팔꿈치 -> 하완 -> 주먹)
    const glm::vec3 rShLocal{ rightShoulder.x, rightShoulder.y - legLength, rightShoulder.z };
    p.rightArm = glm::translate(waist, rShLocal);
    p.rightArm = glm::rotate(p.rightArm, glm::radians(r.rShoulderX), xAxis);
    p.rightArm = glm::rotate(p.rightArm, glm::radians(r.rShoulderZ), zAxis);

    p.rightForearm = glm::translate(p.rightArm, glm::vec3(0.0f, -upperArmLen, 0.0f));
    p.rightForearm = glm::rotate(p.rightForearm, glm::radians(r.rElbowX), xAxis);

    p.rightHand = glm::translate(p.rightForearm, glm::vec3(0.0f, -(lowerArmLen + fistSize * 0.4f), 0.0f));

    // [5] 왼다리 (+X: 골반 -> 허벅지 -> 무릎 -> 정강이 -> 발)
    p.leftLeg = glm::translate(p.pelvis, glm::vec3(leftHip.x, 0.0f, leftHip.z));
    p.leftLeg = glm::rotate(p.leftLeg, glm::radians(r.lHipZ), zAxis);
    p.leftLeg = glm::rotate(p.leftLeg, glm::radians(r.lHipX), xAxis);

    p.leftCalf = glm::translate(p.leftLeg, glm::vec3(0.0f, -thighLen, 0.0f));
    p.leftCalf = glm::rotate(p.leftCalf, glm::radians(r.lKneeX), xAxis);

    p.leftFoot = glm::translate(p.leftCalf, glm::vec3(0.0f, -calfLen, 0.0f));
    p.leftFoot = glm::rotate(p.leftFoot, glm::radians(r.lAnkleX), xAxis);

    // [6] 오른다리 (-X: 골반 -> 허벅지 -> 무릎 -> 정강이 -> 발)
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

    // 관절 구분이 잘 보이도록 하완/정강이/주먹에 살짝 명암 변주 적용
    const glm::vec3 lForearmCol = palette.leftArm * 0.80f;
    const glm::vec3 rForearmCol = palette.rightArm * 0.80f;
    const glm::vec3 fistCol = palette.nose;
    const glm::vec3 lCalfCol = palette.leftLeg * 0.82f;
    const glm::vec3 rCalfCol = palette.rightLeg * 0.82f;

    // 왼팔 / 오른팔 (상완 -> 하완 -> 주먹)
    drawSegment(parts.leftArm, upperArmLen, armThick, palette.leftArm);
    drawSegment(parts.leftForearm, lowerArmLen, armThick * 0.88f, lForearmCol);
    DrawCube(glm::scale(parts.leftHand, glm::vec3(fistSize * parts.lFistScale)), fistCol);

    drawSegment(parts.rightArm, upperArmLen, armThick, palette.rightArm);
    drawSegment(parts.rightForearm, lowerArmLen, armThick * 0.88f, rForearmCol);
    DrawCube(glm::scale(parts.rightHand, glm::vec3(fistSize * parts.rFistScale)), fistCol);

    // 왼다리 / 오른다리 (허벅지 -> 정강이 -> 발)
    drawSegment(parts.leftLeg, thighLen, legThick, palette.leftLeg);
    drawSegment(parts.leftCalf, calfLen, legThick * 0.88f, lCalfCol);
    DrawCube(glm::scale(glm::translate(parts.leftFoot, glm::vec3(0.0f, -footHeight * 0.5f, 0.06f)), footSize), fistCol);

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
    r.finishQueued = false;
    r.comboStep = 0;
    r.comboWindowTimer = 0.0f;
    r.flurryWindowTimer = 0.0f;   // 다른 행동을 시작하면 연타 창은 닫힌다

    r.downDir = 1.0f;                 // 맞고 뒤로 넘어간다
    r.downLieTimer = downLieSec;

    ResetCombatModifiers(r);
    ChangeState(r, RobotActionState::Down, downFallSec + downLieSec + downRiseSec);
}

bool IsRobotDown(const Robot& r)
{
    // 넘어지는 중에는 아직 밟을 수 없다. 완전히 누운 뒤부터 필살기 대상이 된다.
    return r.state == RobotActionState::Down && r.stateTimer >= downFallSec;
}

void StartRobotGrab(Robot& attacker, Robot& victim)
{
    ResetCombatModifiers(attacker);
    ResetCombatModifiers(victim);

    attacker.isAttackActive = false;
    attacker.attackFromGrab = false;
    // 방 한가운데(z 2.2)에서 벽 근처(|z| 8.6)까지 6.4 를 끌고 가야 조건 3 이 열린다.
    // 끌고 가는 속도가 3.0/s 라 2.2초쯤 걸리므로, 방향을 트는 시간까지 보고 3.2초.
    attacker.grabHoldRemain = 3.2f;     // 이 시간 안에 때리거나 필살기를 걸어야 한다

    victim.knockVel = glm::vec3(0.0f);
    victim.grabFlinch = 0.0f;

    ChangeState(attacker, RobotActionState::Grab);
    // 잡힌 쪽은 스스로 풀려나지 않는다. 푸는 것은 잡은 쪽 사정이라
    // UpdateSpecial 이 ReleaseRobotGrab 으로 정리한다.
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
    // 잡은 채로 때리는 동안(Attack)에도 "잡고 있는" 상태로 친다.
    // 그래야 상대가 앞에 붙들려 있고, 필살기 조건 2/3 도 그대로 성립한다.
    return r.state == RobotActionState::Grab
        || (r.state == RobotActionState::Attack && r.attackFromGrab);
}

void StartSpecial(Robot& attacker, Robot& victim, SpecialKind kind)
{
    if (kind == SpecialKind::None) return;

    // 연타 창은 한 번 쓰면 닫힌다 (한 번의 휘두르기로 두 번 걸리지 않게)
    attacker.flurryWindowTimer = 0.0f;

    // 서로 정면으로 마주 보게 맞춘다. 연출 중 자세가 어긋나 보이지 않게 하려면
    // 두 로봇의 상대 위치를 여기서 한 번 확정해 두는 쪽이 안전하다.
    glm::vec3 d = victim.pos - attacker.pos;
    d.y = 0.0f;

    const float len = std::sqrt(d.x * d.x + d.z * d.z);
    const glm::vec3 dir = (len > 1e-4f) ? (d / len) : RobotForward(attacker);

    const glm::vec3 standPos = attacker.pos;

    if (kind == SpecialKind::Stomp)
    {
        // ---- 밟기는 "누운 몸의 가슴(몸통 중심)" 을 밟는다 ----
        //
        // 누운 몸은 머리~발이 한 축으로 길게 뻗어 있고, 어느 쪽으로 누웠는지는
        // downDir 이 정한다. 그래서 victim.pos(뿌리) 를 기준으로 거리만 띄워 세우면
        // 발이 가슴이 아닌 곳에 내려온다 — 실측에서 뿌리 z 5.03 인데
        // 머리는 3.80, 가슴은 4.54 였다(머리가 밟는 쪽 **뒤**에 있었다).
        //
        // 그래서 가슴 자리를 먼저 구하고, 지금 서 있는 쪽에서 그 자리를 마주 본다.
        // (반대쪽으로 돌아가게 하면 달려드는 구간이 몸을 뚫고 지나간다)
        constexpr float downTorsoOffset = 0.49f;  // 뿌리 -> 가슴 (완전히 누운 자세, 실측)
        constexpr float stompReach = 0.46f;       // 내 중심 -> 밟는 발 (앞으로, 실측)
        constexpr float stompFootOffset = 0.18f;  // 오른발의 좌우 치우침 (실측)

        // UpdateDownPose 의 torsoPitchX 는 -82 * downDir 이다. torsoPitchX 가
        // 양수면 앞으로 숙이는 것이므로, downDir +1 은 **뒤로** 젖혀 눕고(머리가 등 쪽),
        // -1 은 앞으로 엎어진다(머리가 정면 쪽). 그래서 부호가 forward 와 반대다.
        // (처음에 반대로 적었더니 발이 정확히 2 x 0.49 = 0.98 만큼 빗나갔다)
        const float dsign = (victim.downDir < 0.0f) ? -1.0f : 1.0f;
        glm::vec3 lie = RobotForward(victim) * -dsign;  // 뿌리 -> 머리 방향
        lie.y = 0.0f;
        const float lieLen = std::sqrt(lie.x * lie.x + lie.z * lie.z);
        lie = (lieLen > 1e-4f) ? (lie / lieLen) : -dir;

        const glm::vec3 chest = victim.pos + lie * downTorsoOffset;

        glm::vec3 side = standPos - chest;
        side.y = 0.0f;
        const float sideLen = std::sqrt(side.x * side.x + side.z * side.z);
        const glm::vec3 approach = (sideLen > 1e-4f) ? (side / sideLen) : -lie;

        const glm::vec3 face = -approach;                       // 가슴을 마주 본다
        attacker.yawDeg = glm::degrees(std::atan2(face.x, face.z));

        // 밟는 발이 **오른발** 이라 몸 중심선에서 stompFootOffset 만큼 옆으로 치우쳐 있다.
        // 그만큼 몸을 반대로 비켜 세워야 발이 가슴 정중앙에 내려온다.
        const glm::vec3 localX{ face.z, 0.0f, -face.x };
        attacker.pos = chest - face * stompReach + localX * stompFootOffset;

        // [중요] 누운 상대의 yaw 는 건드리지 않는다. 뿌리에서 몸 전체가 돌아 버려
        // 한 프레임에 누운 방향이 바뀐다 (downDir 을 건드리지 않는 것과 같은 이유).
    }
    else if (kind == SpecialKind::WallSlam)
    {
        // ---- 벽꽂기는 **상대를 벽에 붙여 놓고** 시작한다 ----
        //
        // 예전에는 "벽이 가까우면"(wallMargin 3.2) 성립만 시키고 자리는 그대로 뒀다.
        // 그래서 실측에서 상대가 벽에서 **2.17 이나 떨어진 채** 벽꽂기가 나갔다 —
        // 벽에 처박는 기술인데 벽에 닿지도 않았다.
        //
        // 지금은 벽 법선을 구해 상대를 벽 앞에 세우고, 거는 쪽이 그 뒤에 선다.
        // 한 프레임에 옮기면 순간이동이므로 아래의 달려드는 구간으로 밀고 간다
        // (제안서의 "벽으로 밀어붙여" 가 그대로 보인다).
        const float wallStandGap = 0.45f;   // 상대 중심 ~ 벽. 정확한 접촉은 ResolveWallCollision 이 맞춘다
        const float holdGap = 0.95f;        // Special.cpp 의 holdGap 과 같은 값

        const glm::vec3 n = NearestWallNormal(victim.pos);

        attacker.yawDeg = glm::degrees(std::atan2(n.x, n.z));   // 둘 다 벽을 향한다
        victim.yawDeg = attacker.yawDeg + 180.0f;               // 아직 마주 본 채 — 연출이 돌려세운다

        const glm::vec3 victimTarget =
            victim.pos + n * (DistanceToWall(victim.pos, n) - wallStandGap);
        attacker.pos = victimTarget - n * holdGap;
    }
    else
    {
        attacker.yawDeg = glm::degrees(std::atan2(dir.x, dir.z));
        victim.yawDeg = attacker.yawDeg + 180.0f;

        // 카운터 더블은 조금 멀리 선다. 1.00 으로 붙이면 1인칭 구간에서
        // 화면이 상대 몸통으로 꽉 차서 쳐내기 동작이 아예 안 보인다.
        // (Camera 의 minViewDist 가 1.30 이라 거기에 맞춘다)
        // 연타도 카운터 더블과 같이 1.30 으로 벌린다. 1.00 으로 붙이면
        // 1인칭 구간에서 화면이 상대 몸통으로 꽉 차 주먹이 하나도 안 보인다.
        const float gap = (kind == SpecialKind::Flurry)        ? 1.35f    // Special.cpp 의 SpecialHoldGap 과 같은 값
                        : (kind == SpecialKind::CounterDouble) ? 1.30f
                                                               : 1.00f;
        attacker.pos = victim.pos - dir * gap;
    }
    ClampInsideRoom(attacker.pos, RobotSpec::bodyRadius);

    // 멀리서 거는 필살기는 "달려드는" 구간을 둔다.
    // 특히 조건 4(회피 카운터)는 스웨이로 2.0 이나 빠진 뒤에 성립하므로,
    // 그 자리에서 바로 붙여 버리면 거는 쪽이 순간이동한 것처럼 보인다.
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
    attacker.specialHitIndex = 0;
    attacker.comboStep = 0;
    attacker.comboQueued = false;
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

    out.sphere.center = d.useFoot ? RobotFootPos(parts, d.left)
                                  : RobotHandPos(parts, d.left);
    out.sphere.radius = d.radius;
    out.damage = d.damage;
    out.knockSpeed = d.knockSpeed;
    out.weight = d.weight;
    return true;
}

int GetBodyHitSpheres(const RobotParts& parts, HitSphere out[2])
{
    out[0].center = glm::vec3(parts.torso[3]);   // 몸통 중심
    out[0].radius = 0.42f;

    out[1].center = RobotHeadPos(parts);         // 머리
    out[1].radius = 0.28f;

    return 2;
}

void OpenFlurryWindow(Robot& r)
{
    // 큰 휘두르기(5)가 맞았을 때만 열린다.
    // 빗맞거나 스웨이로 피해졌으면 Combat 이 피해를 주지 않으므로 여기 오지 않는다.
    if (r.attackType == 5)
        r.flurryWindowTimer = flurryAfterHitSec;
}

void StartRobotHit(Robot& r, const glm::vec3& fromPos, float knockSpeed)
{
    // 때린 쪽의 반대 방향으로 민다 (수평 성분만)
    glm::vec3 d = r.pos - fromPos;
    d.y = 0.0f;

    const float len = std::sqrt(d.x * d.x + d.z * d.z);
    r.knockVel = (len > 1e-4f) ? (d / len) * knockSpeed
                               : RobotForward(r) * -knockSpeed;

    // 공격/회피 중이었다면 취소된다
    r.isAttackActive = false;
    r.comboQueued = false;
    r.finishQueued = false;
    r.comboStep = 0;
    r.comboWindowTimer = 0.0f;
    r.flurryWindowTimer = 0.0f;   // 다른 행동을 시작하면 연타 창은 닫힌다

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

// ★ 다관절 적용: 팔꿈치가 꺾여 있어도 실제 주먹 정중앙 월드 좌표를 정확히 반환!
glm::vec3 RobotHandPos(const RobotParts& parts, bool left)
{
    return glm::vec3((left ? parts.leftHand : parts.rightHand)[3]);
}

// ★ 다관절 적용: 무릎이 꺾여 있어도 실제 발 정중앙 월드 좌표를 정확히 반환!
glm::vec3 RobotFootPos(const RobotParts& parts, bool left)
{
    const glm::mat4& foot = left ? parts.leftFoot : parts.rightFoot;
    return glm::vec3(foot * glm::vec4(0.0f, -RobotSpec::footHeight * 0.5f, 0.06f, 1.0f));
}
