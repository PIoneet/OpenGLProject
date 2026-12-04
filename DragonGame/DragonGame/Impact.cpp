#include "Impact.h"

namespace
{
    float gStopRemain = 0.0f;   // 남은 히트스톱 시간 (실제 시간 기준)
    float gShake = 0.0f;        // 현재 흔들림 세기 0~1

    // 히트스톱 중에도 완전히 0 으로 만들지는 않는다.
    // 완전히 멈추면 화면이 죽은 것처럼 보이고, 아주 느리게 흐르면 "꽉 눌린" 느낌이 난다.
    const float stopTimeScale = 0.08f;

    const float shakeDecay = 5.0f;   // 흔들림이 잦아드는 속도
}

void RequestImpact(float stopSeconds, float shakeAmount)
{
    // 연타로 겹칠 때 더 센 쪽이 이긴다 (합치면 시간이 눈덩이처럼 늘어난다)
    gStopRemain = glm::max(gStopRemain, stopSeconds);
    gShake = glm::max(gShake, glm::clamp(shakeAmount, 0.0f, 1.0f));
}

float UpdateImpact(float realDt)
{
    // 흔들림 감쇠와 히트스톱 타이머는 "실제 시간" 으로 흘러야 한다.
    // 게임 dt 로 줄이면 히트스톱이 스스로를 늘려 영원히 안 풀린다.
    if (gShake > 0.0f)
    {
        gShake -= realDt * shakeDecay;
        if (gShake < 0.0f) gShake = 0.0f;
    }

    if (gStopRemain > 0.0f)
    {
        gStopRemain -= realDt;
        return realDt * stopTimeScale;
    }

    return realDt;
}

float CurrentShake()
{
    return gShake;
}

void ClearImpact()
{
    gStopRemain = 0.0f;
    gShake = 0.0f;
}
