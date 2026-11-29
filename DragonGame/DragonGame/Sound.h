#pragma once

#include <vector>

// ============================================================
//  Sound.h  -  타격 효과음
//
//  외부 사운드 파일이나 오디오 라이브러리를 쓰지 않는다.
//  WAV 포맷을 메모리에 직접 합성해서 Windows 의 PlaySound 로 재생한다.
//    - 저작권/출처 문제가 없다 (전부 코드로 만든 파형)
//    - 프로젝트에 에셋 파일을 들고 다닐 필요가 없다
//
//  PlaySound(SND_ASYNC) 는 동시에 한 소리만 재생한다.
//  새 소리가 나면 이전 소리는 끊긴다. 격투 게임의 타격음에는 오히려 적당하다.
// ============================================================

enum class SoundId
{
    HitLight,    // 잽 같은 가벼운 타격
    HitHeavy,    // 어퍼컷 / 킥 같은 묵직한 타격
    Whoosh,      // 휘두르는 소리 (필살기 시작)
    Slam,        // 바닥/벽에 내리꽂는 소리
};

void InitSound();       // 파형을 미리 만들어 둔다
void PlayGameSound(SoundId id);
void ShutdownSound();
