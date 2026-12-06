#include "Hud.h"
#include "Robot.h"
#include "Renderer.h"

namespace
{
    // 화면 크기가 달라져도 비율이 유지되도록, 폭의 일정 비율로 치수를 잡는다.
    const float barWidthRatio = 0.38f;   // 화면 폭 대비 바 하나의 길이
    const float barHeightRatio = 0.028f; // 화면 높이 대비 바 두께
    const float marginRatio = 0.03f;     // 화면 가장자리 여백

    const glm::vec3 frameColor{ 0.06f, 0.06f, 0.08f };   // 바깥 테두리
    const glm::vec3 emptyColor{ 0.22f, 0.20f, 0.24f };   // 깎여 나간 부분
    const glm::vec3 playerColor{ 0.25f, 0.80f, 0.35f };  // 플레이어 체력
    const glm::vec3 enemyColor{ 0.85f, 0.25f, 0.30f };   // 적 체력
    const glm::vec3 dangerColor{ 0.95f, 0.70f, 0.15f };  // 30% 이하 경고색

    // 필살기 종류별 표시 색 (제안서 조건표 순서)
    glm::vec3 SpecialColor(SpecialKind kind)
    {
        switch (kind)
        {
        case SpecialKind::Stomp:    return glm::vec3(0.95f, 0.75f, 0.20f);  // 노랑 - 쓰러진 상대
        case SpecialKind::KneeStrike:    return glm::vec3(0.35f, 0.75f, 0.95f);  // 하늘 - 잡기
        case SpecialKind::WallSlam: return glm::vec3(0.95f, 0.35f, 0.75f);  // 분홍 - 잡기 + 벽
        case SpecialKind::ArmBreak: return glm::vec3(0.55f, 0.95f, 0.40f);  // 연두 - 회피 성공
        case SpecialKind::CounterDouble: return glm::vec3(0.98f, 0.52f, 0.16f);  // 주황 - 상대가 공격 중
        case SpecialKind::Flurry: return glm::vec3(0.72f, 0.45f, 0.98f);  // 보라 - 큰 휘두르기 직후
        default:                    return glm::vec3(0.0f);
        }
    }

    float HealthRatio(const Robot& r)
    {
        if (r.maxHp <= 0) return 0.0f;
        return glm::clamp(static_cast<float>(r.hp) / static_cast<float>(r.maxHp), 0.0f, 1.0f);
    }

    // anchorRight 가 true 면 바가 오른쪽 끝에 붙어서 오른쪽으로 줄어든다.
    // (격투 게임에서 1P 는 왼쪽, 2P 는 오른쪽으로 깎이는 그 모양)
    void DrawBar(float x, float y, float w, float h,
        float ratio, const glm::vec3& fill, bool anchorRight)
    {
        const float border = glm::max(h * 0.18f, 2.0f);

        DrawUIRect(x - border, y - border, w + border * 2.0f, h + border * 2.0f, frameColor);
        DrawUIRect(x, y, w, h, emptyColor);

        const float fillW = w * ratio;
        if (fillW <= 0.0f) return;

        const float fillX = anchorRight ? (x + w - fillW) : x;
        const glm::vec3 color = (ratio <= 0.3f) ? dangerColor : fill;

        DrawUIRect(fillX, y, fillW, h, color);
    }
}

void DrawHud(const Robot& player,
    const Robot* enemies, int enemyCount, int targetIndex,
    SpecialKind specialReady, int fbWidth, int fbHeight)
{
    const float w = static_cast<float>(fbWidth);
    const float h = static_cast<float>(fbHeight);

    const float barW = w * barWidthRatio;
    const float barH = h * barHeightRatio;
    const float margin = w * marginRatio;
    const float top = h * 0.045f;

    BeginUI(fbWidth, fbHeight);

    // 왼쪽 = 플레이어 (왼쪽으로 깎인다)
    DrawBar(margin, top, barW, barH, HealthRatio(player), playerColor, false);

    // 오른쪽 = 지금 상대 (오른쪽으로 깎인다)
    if (enemies && enemyCount > 0)
    {
        const int ti = glm::clamp(targetIndex, 0, enemyCount - 1);
        DrawBar(w - margin - barW, top, barW, barH,
            HealthRatio(enemies[ti]), enemyColor, true);

        // ---- 나머지 적 : 작은 바를 한 줄로 ----
        // 난투에서는 "지금 상대" 말고도 몇 명이 어느 정도 남았는지가 보여야 한다.
        if (enemyCount > 1)
        {
            const float smallH = barH * 0.42f;
            const float smallY = top + barH * 1.9f;
            const float gap = w * 0.006f;
            const float smallW =
                (barW - gap * static_cast<float>(enemyCount - 1))
                / static_cast<float>(enemyCount);

            for (int i = 0; i < enemyCount; ++i)
            {
                const float x = w - margin - barW
                    + static_cast<float>(i) * (smallW + gap);

                // 지금 상대만 테두리를 한 겹 더 둘러 표시한다 (폰트가 없으므로)
                if (i == ti)
                {
                    const float pad = glm::max(smallH * 0.42f, 3.0f);
                    DrawUIRect(x - pad, smallY - pad,
                        smallW + pad * 2.0f, smallH + pad * 2.0f,
                        glm::vec3(0.95f, 0.85f, 0.35f));
                }

                DrawBar(x, smallY, smallW, smallH,
                    HealthRatio(enemies[i]), enemyColor, true);
            }
        }
    }

    // 필살기 조건이 성립하면 플레이어 바 아래에 띠를 띄운다 (K 로 발동)
    if (specialReady != SpecialKind::None)
    {
        const float y = top + barH * 2.6f;
        const float h2 = barH * 0.55f;

        DrawUIRect(margin - 3.0f, y - 3.0f, barW * 0.5f + 6.0f, h2 + 6.0f, frameColor);
        DrawUIRect(margin, y, barW * 0.5f, h2, SpecialColor(specialReady));
    }

    EndUI();
}
