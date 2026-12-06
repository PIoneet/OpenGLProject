#include <windows.h>
#include "Sound.h"

#include <mmsystem.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <random>

#pragma comment(lib, "winmm.lib")

namespace
{
    // ---- 소리 전체 켜고 끄기 ----
    //
    // 코드로 합성한 파형이 듣기에 좋지 않아 **전부 꺼 두었다.**
    // 여기 한 곳만 true 로 바꾸면 호출 지점을 건드리지 않고 다시 난다.
    // 꺼져 있으면 InitSound 가 파형을 만들지도 않는다(생성 비용도 0).
    const bool soundEnabled = false;

    const int sampleRate = 22050;

    std::map<SoundId, std::vector<unsigned char>> gWavs;

    void PutU16(unsigned char* p, uint16_t v)
    {
        p[0] = static_cast<unsigned char>(v & 0xFF);
        p[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
    }

    void PutU32(unsigned char* p, uint32_t v)
    {
        p[0] = static_cast<unsigned char>(v & 0xFF);
        p[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
        p[2] = static_cast<unsigned char>((v >> 16) & 0xFF);
        p[3] = static_cast<unsigned char>((v >> 24) & 0xFF);
    }

    // 16비트 모노 샘플 배열을 WAV 파일 바이트열(헤더 44바이트 + 데이터)로 감싼다
    std::vector<unsigned char> WrapWav(const std::vector<int16_t>& samples)
    {
        const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * 2);
        std::vector<unsigned char> wav(44 + dataBytes);
        unsigned char* h = wav.data();

        std::memcpy(h + 0, "RIFF", 4);
        PutU32(h + 4, 36 + dataBytes);
        std::memcpy(h + 8, "WAVEfmt ", 8);
        PutU32(h + 16, 16);                 // fmt 청크 크기
        PutU16(h + 20, 1);                  // PCM
        PutU16(h + 22, 1);                  // 모노
        PutU32(h + 24, sampleRate);
        PutU32(h + 28, sampleRate * 2);     // 초당 바이트
        PutU16(h + 32, 2);                  // 블록 정렬
        PutU16(h + 34, 16);                 // 비트 수
        std::memcpy(h + 36, "data", 4);
        PutU32(h + 40, dataBytes);

        std::memcpy(h + 44, samples.data(), dataBytes);
        return wav;
    }

    // 타격음 = 짧은 노이즈 버스트 + 낮은 사인파(몸통 울림), 지수적으로 감쇠.
    //   durSec   : 길이
    //   toneHz   : 울림 주파수 (낮을수록 묵직하다)
    //   noiseMix : 노이즈 비율 (높을수록 "퍽" 하는 질감)
    //   decay    : 감쇠 속도 (클수록 짧고 날카롭다)
    std::vector<unsigned char> MakeImpact(float durSec, float toneHz, float noiseMix, float decay)
    {
        const int count = static_cast<int>(sampleRate * durSec);
        std::vector<int16_t> s(count);

        std::mt19937 rng{ 12345u };
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);

        float lowpass = 0.0f;   // 노이즈를 살짝 뭉개서 치찰음을 줄인다

        for (int i = 0; i < count; ++i)
        {
            const float t = static_cast<float>(i) / sampleRate;
            const float env = std::exp(-decay * t);

            lowpass += (noise(rng) - lowpass) * 0.35f;

            // 때리는 순간 피치가 떨어지는 느낌 (toneHz -> 60% 로)
            const float hz = toneHz * (1.0f - 0.4f * (1.0f - env));
            const float tone = std::sin(2.0f * 3.14159265f * hz * t);

            const float v = env * (noiseMix * lowpass + (1.0f - noiseMix) * tone);
            const float clamped = (v > 1.0f) ? 1.0f : (v < -1.0f ? -1.0f : v);

            s[i] = static_cast<int16_t>(clamped * 26000.0f);
        }

        return WrapWav(s);
    }

    // 휘두르는 소리 = 노이즈를 서서히 키웠다 줄이는 밴드패스 느낌
    std::vector<unsigned char> MakeWhoosh(float durSec)
    {
        const int count = static_cast<int>(sampleRate * durSec);
        std::vector<int16_t> s(count);

        std::mt19937 rng{ 777u };
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);

        float lp1 = 0.0f, lp2 = 0.0f;

        for (int i = 0; i < count; ++i)
        {
            const float u = static_cast<float>(i) / count;

            // 가운데가 가장 큰 종 모양 포락선
            const float env = std::sin(3.14159265f * u);

            const float n = noise(rng);
            lp1 += (n - lp1) * 0.25f;
            lp2 += (lp1 - lp2) * 0.25f;

            // 두 번 저역통과한 신호를 빼서 중역만 남긴다
            const float band = lp1 - lp2;

            const float v = env * band * 6.0f;
            const float clamped = (v > 1.0f) ? 1.0f : (v < -1.0f ? -1.0f : v);

            s[i] = static_cast<int16_t>(clamped * 18000.0f);
        }

        return WrapWav(s);
    }
}

void InitSound()
{
    if (!soundEnabled) return;

    gWavs[SoundId::HitLight] = MakeImpact(0.14f, 190.0f, 0.70f, 34.0f);
    gWavs[SoundId::HitHeavy] = MakeImpact(0.30f, 95.0f, 0.55f, 15.0f);
    gWavs[SoundId::Slam] = MakeImpact(0.45f, 60.0f, 0.45f, 9.0f);
    gWavs[SoundId::Whoosh] = MakeWhoosh(0.26f);
}

void PlayGameSound(SoundId id)
{
    if (!soundEnabled) return;

    auto it = gWavs.find(id);
    if (it == gWavs.end()) return;

    // SND_MEMORY : 파일이 아니라 메모리의 WAV 이미지를 그대로 재생한다
    // SND_ASYNC  : 재생이 끝날 때까지 기다리지 않는다 (게임 루프가 멈추면 안 된다)
    PlaySoundA(reinterpret_cast<LPCSTR>(it->second.data()), nullptr,
        SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void ShutdownSound()
{
    if (soundEnabled)
        PlaySoundA(nullptr, nullptr, 0);   // 재생 중인 소리를 끊는다 (버퍼가 해제되기 전에)

    gWavs.clear();
}
