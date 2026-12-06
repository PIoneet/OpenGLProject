#include "Impact.h"

namespace
{
    float gStopRemain = 0.0f;   // 남은 히트스톱 시간 (실제 시간 기준)
    float gStopTotal = 0.0f;    // 이번 히트스톱의 전체 길이 (풀리는 구간을 만들 때 쓴다)
    float gShake = 0.0f;        // 현재 흔들림 세기 0~1
    float gKick = 0.0f;         // 맞는 순간의 "한 방향" 충격 0~1 (흔들림보다 훨씬 빨리 죽는다)
    float gRealDt = 0.0f;       // 이번 프레임의 "실제" 시간 (카메라 보간용)

    // 히트스톱 중에도 완전히 0 으로 만들지는 않는다.
    // 완전히 멈추면 화면이 죽은 것처럼 보이고, 아주 느리게 흐르면 "꽉 눌린" 느낌이 난다.
    const float stopTimeScale = 0.08f;

    const float shakeDecay = 5.0f;   // 흔들림이 잦아드는 속도

    // 반동은 흔들림보다 두 배 빨리 죽어야 "한 방" 으로 읽힌다.
    // 천천히 죽으면 카메라가 밀려난 채 떠 있어서 맞은 느낌이 아니라 멀미가 난다.
    const float kickDecay = 11.0f;

    // 히트스톱의 뒤쪽 이 비율만큼을 "풀리는 구간" 으로 쓴다.
    // 처음에 0.6 으로 뒀더니 0.14초짜리 히트스톱에서 진짜 멈춰 있는 시간이
    // 0.056초뿐이라, 끊김은 사라졌지만 "팍 때리는" 무게까지 같이 사라졌다.
    // 0.2 면 앞 80% 가 꽉 멈추고(필살기 기준 0.112초, 원래 0.14초의 78%)
    // 뒤 20%(약 0.028초 = 2프레임)에서만 풀어 준다.
    // 계단을 없애는 데는 이것으로 충분하다 — 문제는 "한 프레임에 12.5배" 였지
    // 램프가 길어야 하는 것이 아니었다. 길게 잡을수록 멈춘 느낌만 깎인다.
    const float stopReleaseRatio = 0.2f;
}

void RequestImpact(float stopSeconds, float shakeAmount)
{
    // 연타로 겹칠 때 더 센 쪽이 이긴다 (합치면 시간이 눈덩이처럼 늘어난다)
    gStopRemain = glm::max(gStopRemain, stopSeconds);
    gStopTotal = glm::max(gStopTotal, gStopRemain);
    gKick = glm::max(gKick, glm::clamp(shakeAmount, 0.0f, 1.0f));
    gShake = glm::max(gShake, glm::clamp(shakeAmount, 0.0f, 1.0f));
}

float UpdateImpact(float realDt)
{
    gRealDt = realDt;

    // 흔들림 감쇠와 히트스톱 타이머는 "실제 시간" 으로 흘러야 한다.
    // 게임 dt 로 줄이면 히트스톱이 스스로를 늘려 영원히 안 풀린다.
    if (gShake > 0.0f)
    {
        gShake -= realDt * shakeDecay;
        if (gShake < 0.0f) gShake = 0.0f;
    }

    if (gKick > 0.0f)
    {
        gKick -= realDt * kickDecay;
        if (gKick < 0.0f) gKick = 0.0f;
    }

    if (gStopRemain > 0.0f)
    {
        gStopRemain -= realDt;

        // [중요] 풀릴 때 한 프레임에 0.08 -> 1.0 으로 되돌리면 시간 속도에
        // 12.5 배의 계단이 생긴다. 필살기 카메라는 타격 직후(t 0.52~0.62)에
        // 1인칭 -> 얼굴 앞으로 이동하는 중이라, 그 이동이 0.14초 멈췄다가
        // 갑자기 제 속도로 튀어나가 "툭 끊긴" 것처럼 보였다.
        //  (실측: 히트스톱 9프레임 동안 t 가 0.0073 밖에 안 올라갔다)
        // 들어갈 때는 그대로 딱 멈춰야 타격감이 살므로, 나올 때만 풀어 준다.
        const float left = glm::clamp(gStopRemain / glm::max(gStopTotal, 1e-4f), 0.0f, 1.0f);
        const float ramp = glm::clamp(left / stopReleaseRatio, 0.0f, 1.0f);
        const float eased = ramp * ramp * (3.0f - 2.0f * ramp);   // 양 끝 기울기 0
        return realDt * glm::mix(1.0f, stopTimeScale, eased);
    }

    gStopTotal = 0.0f;
    return realDt;
}

float RealDeltaTime()
{
    return gRealDt;
}

float CurrentShake()
{
    return gShake;
}

float CurrentKick()
{
    return gKick;
}

void ClearImpact()
{
    gStopRemain = 0.0f;
    gStopTotal = 0.0f;
    gShake = 0.0f;
    gKick = 0.0f;
}
