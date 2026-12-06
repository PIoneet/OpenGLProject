#pragma once

#include "Common.h"

// ============================================================
//  Camera.h  -  시점 관리 (담당: 선홍재)
//
//  제안서의 차별점인 "필살기 카메라 연출" 이 들어올 자리.
//  3인칭 -> 1인칭(눈) -> 상대 얼굴 앞 -> 3인칭 복귀 를 모드로 나눠 두고,
//  모드 사이 전환은 위치/주시점을 보간해서 부드럽게 만든다.
//
//  [다른 모듈과의 경계]
//   Robot 의 상태를 직접 고치지 않고, 읽기만 한다. (Robot.h 의 조회 함수들)
// ============================================================

struct Robot;
struct RobotParts;

enum class CameraMode
{
    Follow,         // 3인칭 추적 (기본)
    FirstPerson,    // 1인칭 - 필살기 발동 순간
    VictimFace,     // 상대 얼굴 앞 - 타격 순간
};

struct Camera
{
    glm::vec3 pos{ 0.0f, 7.0f, 17.0f };
    glm::vec3 target{ 0.0f, 1.5f, 0.0f };
    glm::vec3 up{ 0.0f, 1.0f, 0.0f };

    CameraMode mode{ CameraMode::Follow };
    float      fovDeg{ 45.0f };

    // 3인칭 추적 파라미터 (로봇 발바닥 기준)
    // 정확히 뒤에서 보면 플레이어 몸이 상대를 가린다.
    // 그래서 어깨 너머(TPS)로 옆으로 비껴 서서 본다.
    float followHeight{ 3.8f };
    float followDist{ 5.5f };
    float followSide{ -1.5f };   // 음수 = 카메라가 화면 오른쪽으로 -> 플레이어가 화면 왼쪽에 선다

    // 목표 지점을 따라가는 속도. 클수록 딱 붙고, 작을수록 느긋하게 따라온다.
    float posLambda{ 12.0f };
    float targetLambda{ 18.0f };

    // 필살기 연출 중에도 약하게 보간한다. lambda 가 크므로 지연은 2프레임 정도이고,
    // 프레임 하나가 늘어졌을 때 생기는 "튐" 만 걸러진다.
    float specialPosLambda{ 30.0f };
    float specialTargetLambda{ 36.0f };
    float fovLambda{ 26.0f };

    // true 면 이번 프레임은 보간 없이 목표 위치로 바로 이동한다 (리셋/연출 시작 직후)
    bool snapNext{ true };

    // 타격 흔들림. pos 에 직접 더하지 않고 따로 들고 있다가 ApplyCamera 에서 합친다.
    // pos 에 더해 버리면 그 값이 다음 프레임 보간의 출발점이 되어,
    // 보간이 흔들림을 먹고 되먹임까지 생긴다(흔들림이 저주파로 번진다).
    glm::vec3 shakeOffset{ 0.0f };

    // 1인칭 시점의 가중치 0~1. 1 에 가까우면 카메라가 플레이어 머릿속에 있다는 뜻이라,
    // 그리는 쪽이 이 값을 보고 플레이어 본인 몸을 생략한다 (자기 팔이 화면을 가린다).
    float firstPersonWeight{ 0.0f };

    // 벽꽂기 구도를 좌우 어느 쪽에서 볼지. **연출이 시작될 때 한 번 정해 고정한다.**
    // 매 프레임 "방이 더 넓은 쪽" 을 다시 고르게 두면, 상대가 방 중앙선(x=0)을
    // 지나는 순간 기준이 뒤집혀 카메라가 반대쪽으로 날아간다
    // (실측: 한 프레임에 x 3.53 -> -1.98, 약 7 이동). 0 이면 아직 안 정해진 것.
    float wallSide{ 0.0f };
};

void ResetCamera(Camera& cam);

// 필살기 연출을 위해 "맞는 쪽" 까지 받는다. 둘 다 읽기만 한다.
// 플레이어가 필살기 중이면 SpecialProgress(player) 로 진행도를 읽어
// 3인칭 / 1인칭 / 얼굴 앞 세 시점을 가중 평균한다.
void UpdateCamera(Camera& cam, const Robot& player, const RobotParts& playerParts,
    const Robot& victim, const RobotParts& victimParts, float dt);

// view / projection 을 만들어 셰이더에 올린다
void ApplyCamera(const Camera& cam, int fbWidth, int fbHeight);
