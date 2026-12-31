#include "../hud_coord.h"
#include "../hud_draw2d.h"
#include "../hud_format.h"
#include "../hud_profile.h"
#include "../hud_telemetry.h"
#include "../hud_widgets.h"
#ifdef HUD_TEST_WITH_EDITOR
#include "../../hud_editor/hud_editor.h"
#include "../../hud_editor/hud_editor_controls.h"
#include "../../hud_editor/hud_legacy_import.h"
#endif
#include "utest.h"

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

struct ResCase {
    int w;
    int h;
    float expected_unit_px;
};

struct AspectCase {
    int w;
    int h;
    float expected_virtual_w;
    float expected_safe_x;
    float expected_safe_y;
    float expected_safe_w;
    float expected_safe_h;
};

} // namespace

UTEST(hud_coord, StandardResolutionUnitPxMatrix)
{
    const ResCase cases[] = {
        { 1280, 720,  2.0f },
        { 1920, 1080, 3.0f },
        { 2560, 1440, 4.0f },
        { 3840, 2160, 6.0f },
        { 5120, 2880, 8.0f },
        { 7680, 4320, 12.0f },
        { 1366, 768,  768.0f / 360.0f },
        { 1600, 900,  2.5f },
        { 1680, 1050, 1050.0f / 360.0f },
        { 1920, 1200, 1200.0f / 360.0f },
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const hud_viewport_t vp = HudComputeViewport(cases[i].w, cases[i].h);
        EXPECT_EQ(vp.vid_w, cases[i].w);
        EXPECT_EQ(vp.vid_h, cases[i].h);
        EXPECT_NEAR(vp.user_scale, 1.0f, 1e-6f);
        EXPECT_NEAR(vp.unit_px, cases[i].expected_unit_px, 1e-5f);
        EXPECT_NEAR(vp.screen_x, 0.0f, 1e-6f);
        EXPECT_NEAR(vp.screen_y, 0.0f, 1e-6f);
        EXPECT_NEAR(vp.screen_w, (float)cases[i].w, 1e-6f);
        EXPECT_NEAR(vp.screen_h, (float)cases[i].h, 1e-6f);
    }
}

UTEST(hud_coord, AspectRatioAndUltrawideSafeAreaMatrix)
{
    const AspectCase cases[] = {
        // 4:3
        { 1024, 768,  480.0f, 6.0f * (768.0f / 360.0f),  6.0f * (768.0f / 360.0f),  1024.0f - 12.0f * (768.0f / 360.0f),  768.0f - 12.0f * (768.0f / 360.0f) },
        { 1280, 960,  480.0f, 6.0f * (960.0f / 360.0f),  6.0f * (960.0f / 360.0f),  1280.0f - 12.0f * (960.0f / 360.0f),  960.0f - 12.0f * (960.0f / 360.0f) },
        { 1600, 1200, 480.0f, 6.0f * (1200.0f / 360.0f), 6.0f * (1200.0f / 360.0f), 1600.0f - 12.0f * (1200.0f / 360.0f), 1200.0f - 12.0f * (1200.0f / 360.0f) },
        // 16:10
        { 1680, 1050, 576.0f, 6.0f * (1050.0f / 360.0f), 6.0f * (1050.0f / 360.0f), 1680.0f - 12.0f * (1050.0f / 360.0f), 1050.0f - 12.0f * (1050.0f / 360.0f) },
        { 1920, 1200, 576.0f, 6.0f * (1200.0f / 360.0f), 6.0f * (1200.0f / 360.0f), 1920.0f - 12.0f * (1200.0f / 360.0f), 1200.0f - 12.0f * (1200.0f / 360.0f) },
        { 2560, 1600, 576.0f, 6.0f * (1600.0f / 360.0f), 6.0f * (1600.0f / 360.0f), 2560.0f - 12.0f * (1600.0f / 360.0f), 1600.0f - 12.0f * (1600.0f / 360.0f) },
        // 16:9
        { 1920, 1080, 640.0f, 18.0f, 18.0f, 1884.0f, 1044.0f },
        // 21:9 (3440x1440)
        { 3440, 1440, 860.0f, 464.0f, 24.0f, 2512.0f, 1392.0f },
        // 32:9 (5120x1440)
        { 5120, 1440, 1280.0f, 1304.0f, 24.0f, 2512.0f, 1392.0f },
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const hud_viewport_t vp = HudComputeViewport(cases[i].w, cases[i].h, 1.0f, 16.0f / 9.0f, 6.0f);
        const float virtual_w = (float)cases[i].w / vp.unit_px;
        EXPECT_NEAR(virtual_w, cases[i].expected_virtual_w, 1e-3f);
        EXPECT_NEAR(vp.safe_x, cases[i].expected_safe_x, 1e-3f);
        EXPECT_NEAR(vp.safe_y, cases[i].expected_safe_y, 1e-3f);
        EXPECT_NEAR(vp.safe_w, cases[i].expected_safe_w, 1e-3f);
        EXPECT_NEAR(vp.safe_h, cases[i].expected_safe_h, 1e-3f);
    }

    // 32:9 with safe_aspect_max = 0.0f (no horizontal aspect clamping)
    const hud_viewport_t vp_unclamped = HudComputeViewport(5120, 1440, 1.0f, 0.0f, 6.0f);
    EXPECT_NEAR(vp_unclamped.safe_x, 24.0f, 1e-4f);
    EXPECT_NEAR(vp_unclamped.safe_y, 24.0f, 1e-4f);
    EXPECT_NEAR(vp_unclamped.safe_w, 5072.0f, 1e-4f);
    EXPECT_NEAR(vp_unclamped.safe_h, 1392.0f, 1e-4f);

    // Extreme margin collapses safe_w and safe_h cleanly to centered 0
    const hud_viewport_t vp_collapsed = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 500.0f);
    EXPECT_NEAR(vp_collapsed.safe_w, 0.0f, 1e-5f);
    EXPECT_NEAR(vp_collapsed.safe_h, 0.0f, 1e-5f);
    EXPECT_NEAR(vp_collapsed.safe_x, 960.0f, 1e-4f);
    EXPECT_NEAR(vp_collapsed.safe_y, 540.0f, 1e-4f);
}

UTEST(hud_coord, FractionalScalesAndAspectInvariance)
{
    const ResCase resolutions[] = {
        { 1280, 720,  2.0f },
        { 1920, 1080, 3.0f },
        { 1366, 768,  768.0f / 360.0f },
        { 1680, 1050, 1050.0f / 360.0f },
        { 3440, 1440, 4.0f },
    };
    const float scales[] = { 0.5f, 0.75f, 0.85f, 1.15f, 1.25f, 1.5f };

    for (size_t r = 0; r < sizeof(resolutions) / sizeof(resolutions[0]); ++r) {
        for (size_t s = 0; s < sizeof(scales) / sizeof(scales[0]); ++s) {
            const hud_viewport_t vp = HudComputeViewport(resolutions[r].w, resolutions[r].h, scales[s]);
            EXPECT_NEAR(vp.user_scale, scales[s], 1e-6f);
            EXPECT_NEAR(vp.unit_px, resolutions[r].expected_unit_px * scales[s], 1e-5f);

            // 1:1 aspect invariance: identical X/Y scaling across all resolutions & fractional scales
            const hud_rect_t sq_screen = HudResolveRect(
                &vp, nullptr, false,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HudDimHu(12.0f), HudDimHu(12.0f),
                HudDimHu(80.0f), HudDimHu(80.0f)
            );
            EXPECT_EQ(sq_screen.w, sq_screen.h);
            EXPECT_GT(sq_screen.w, 0);

            // Within safe_area (where safe_x and safe_y can have different subpixel phase, e.g. 1366x768),
            // Rule 1 edge rounding keeps |w - h| <= 1 and matches 80 * unit_px within 1px.
            const hud_rect_t sq_safe = HudResolveRect(
                &vp, nullptr, true,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HudDimHu(12.0f), HudDimHu(12.0f),
                HudDimHu(80.0f), HudDimHu(80.0f)
            );
            EXPECT_LE(std::abs(sq_safe.w - sq_safe.h), 1);
            EXPECT_GT(sq_safe.w, 0);
            EXPECT_GT(sq_safe.h, 0);
        }
    }

    // 1:1 aspect invariance across 4:3, 16:10, 16:9, 21:9, 32:9
    const int aspects[][2] = {
        { 1024, 768 },
        { 1680, 1050 },
        { 1920, 1080 },
        { 3440, 1440 },
        { 5120, 1440 },
    };
    for (size_t a = 0; a < sizeof(aspects) / sizeof(aspects[0]); ++a) {
        const hud_viewport_t vp = HudComputeViewport(aspects[a][0], aspects[a][1]);
        const hud_rect_t sq = HudResolveRect(
            &vp, nullptr, false,
            HUD_ANCHOR_CENTER, HUD_ANCHOR_MIDDLE,
            HUD_ANCHOR_CENTER, HUD_ANCHOR_MIDDLE,
            HudDimHu(0.0f), HudDimHu(0.0f),
            HudDimHu(80.0f), HudDimHu(80.0f)
        );
        EXPECT_EQ(sq.w, sq.h);
        EXPECT_GT(sq.w, 0);
    }
}

UTEST(hud_coord, InvalidInputFallbacks)
{
    const float nan_val = std::numeric_limits<float>::quiet_NaN();

    const hud_viewport_t vp_zero_dims = HudComputeViewport(0, -100, 0.0f);
    EXPECT_EQ(vp_zero_dims.vid_w, 1);
    EXPECT_EQ(vp_zero_dims.vid_h, 1);
    EXPECT_NEAR(vp_zero_dims.user_scale, 1.0f, 1e-6f);
    EXPECT_NEAR(vp_zero_dims.unit_px, 1.0f / 360.0f, 1e-6f);

    const hud_viewport_t vp_neg_scale = HudComputeViewport(1920, 1080, -2.5f);
    EXPECT_NEAR(vp_neg_scale.user_scale, 1.0f, 1e-6f);
    EXPECT_NEAR(vp_neg_scale.unit_px, 3.0f, 1e-6f);

    const hud_viewport_t vp_nan_scale = HudComputeViewport(1920, 1080, nan_val, nan_val, nan_val);
    EXPECT_NEAR(vp_nan_scale.user_scale, 1.0f, 1e-6f);
    EXPECT_NEAR(vp_nan_scale.unit_px, 3.0f, 1e-6f);
    EXPECT_NEAR(vp_nan_scale.safe_x, 0.0f, 1e-6f);
    EXPECT_NEAR(vp_nan_scale.safe_w, 1920.0f, 1e-6f);

    // Null viewport guards
    const hud_rect_t null_rect = HudResolveRect(
        nullptr, nullptr, false,
        HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
        HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
        HudDimHu(0.0f), HudDimHu(0.0f),
        HudDimHu(10.0f), HudDimHu(10.0f)
    );
    EXPECT_EQ(null_rect.x, 0);
    EXPECT_EQ(null_rect.y, 0);
    EXPECT_EQ(null_rect.w, 0);
    EXPECT_EQ(null_rect.h, 0);

    int item_px = -1;
    int gap_px = -1;
    HudQuantizeListItem(nullptr, 10.0f, 2.0f, &item_px, &gap_px);
    EXPECT_EQ(item_px, 1);
    EXPECT_EQ(gap_px, 0);

    float hu_x = -1.0f;
    float hu_y = -1.0f;
    HudPhysicalToVirtual(nullptr, 100.0f, 200.0f, &hu_x, &hu_y);
    EXPECT_NEAR(hu_x, 0.0f, 1e-6f);
    EXPECT_NEAR(hu_y, 0.0f, 1e-6f);

    hud_viewport_t bad_vp = vp_neg_scale;
    bad_vp.unit_px = 0.0f;
    hu_x = 42.0f;
    hu_y = 42.0f;
    HudPhysicalToVirtual(&bad_vp, 100.0f, 200.0f, &hu_x, &hu_y);
    EXPECT_NEAR(hu_x, 0.0f, 1e-6f);
    EXPECT_NEAR(hu_y, 0.0f, 1e-6f);

    EXPECT_EQ(HudScaleFontPx(nullptr, 10.0f), 8);
    EXPECT_EQ(HudScaleFontPx(&vp_neg_scale, 0.0f), 8);
    EXPECT_EQ(HudScaleFontPx(&vp_neg_scale, -5.0f), 8);
    EXPECT_EQ(HudScaleFontPx(&bad_vp, 10.0f), 8);

    EXPECT_EQ(HudScaleBorderPx(nullptr, HudDimHu(1.0f)), 0);
    EXPECT_EQ(HudScaleBorderPx(&vp_neg_scale, HudDimHu(0.0f)), 0);
    EXPECT_EQ(HudScaleBorderPx(&vp_neg_scale, HudDimHu(-1.0f)), 0);
}

UTEST(hud_coord, Rule1EdgeRoundingAndPercentFullScreen)
{
    const int widths[]  = { 1366, 1600, 1680, 1920 };
    const int heights[] = { 768,  900,  1050, 1200 };
    const float scales[] = { 0.75f, 0.85f, 1.0f, 1.15f, 1.25f };

    for (size_t r = 0; r < 4; ++r) {
        for (size_t s = 0; s < sizeof(scales) / sizeof(scales[0]); ++s) {
            const hud_viewport_t vp = HudComputeViewport(widths[r], heights[r], scales[s]);

            // Two adjacent siblings sharing fractional boundary M = 37.33 hu
            const float split_hu = 37.33f;
            const float w_a = 21.17f;
            const float w_b = 19.83f;

            const hud_rect_t rect_a = HudResolveRect(
                &vp, nullptr, false,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HUD_ANCHOR_RIGHT, HUD_ANCHOR_TOP,
                HudDimHu(split_hu), HudDimHu(10.0f),
                HudDimHu(w_a), HudDimHu(14.5f)
            );
            const hud_rect_t rect_b = HudResolveRect(
                &vp, nullptr, false,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HudDimHu(split_hu), HudDimHu(10.0f),
                HudDimHu(w_b), HudDimHu(14.5f)
            );

            EXPECT_EQ(rect_a.x + rect_a.w, rect_b.x);
            EXPECT_EQ(rect_a.y, rect_b.y);
            EXPECT_EQ(rect_a.h, rect_b.h);

            // Vertical shared edge
            const hud_rect_t rect_top = HudResolveRect(
                &vp, nullptr, false,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_BOTTOM,
                HudDimHu(10.0f), HudDimHu(split_hu),
                HudDimHu(30.0f), HudDimHu(11.1f)
            );
            const hud_rect_t rect_bot = HudResolveRect(
                &vp, nullptr, false,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HudDimHu(10.0f), HudDimHu(split_hu),
                HudDimHu(30.0f), HudDimHu(13.7f)
            );
            EXPECT_EQ(rect_top.y + rect_top.h, rect_bot.y);

            // 100% x 100% full-screen coverage
            const hud_rect_t full = HudResolveRect(
                &vp, nullptr, false,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                HudDimHu(0.0f), HudDimHu(0.0f),
                HudDimPct(100.0f), HudDimPct(100.0f)
            );
            EXPECT_EQ(full.x, 0);
            EXPECT_EQ(full.y, 0);
            EXPECT_EQ(full.w, widths[r]);
            EXPECT_EQ(full.h, heights[r]);
        }
    }

    // HUD_UNIT_PX stays unscaled regardless of user_scale
    const hud_viewport_t vp_scaled = HudComputeViewport(1920, 1080, 1.5f);
    const hud_rect_t px_rect = HudResolveRect(
        &vp_scaled, nullptr, false,
        HUD_ANCHOR_RIGHT, HUD_ANCHOR_BOTTOM,
        HUD_ANCHOR_RIGHT, HUD_ANCHOR_BOTTOM,
        HudDimPx(-10.0f), HudDimPx(-20.0f),
        HudDimPx(100.0f), HudDimPx(50.0f)
    );
    EXPECT_EQ(px_rect.x, 1810);
    EXPECT_EQ(px_rect.y, 1010);
    EXPECT_EQ(px_rect.w, 100);
    EXPECT_EQ(px_rect.h, 50);
}

UTEST(hud_coord, Rule2PerListItemQuantization)
{
    const ResCase resolutions[] = {
        { 1366, 768,  768.0f / 360.0f },
        { 1600, 900,  2.5f },
        { 1680, 1050, 1050.0f / 360.0f },
        { 1920, 1200, 1200.0f / 360.0f },
        { 1920, 1080, 3.0f },
    };
    const float scales[] = { 0.5f, 0.75f, 0.85f, 1.15f, 1.25f };

    for (size_t r = 0; r < sizeof(resolutions) / sizeof(resolutions[0]); ++r) {
        for (size_t s = 0; s < sizeof(scales) / sizeof(scales[0]); ++s) {
            const hud_viewport_t vp = HudComputeViewport(resolutions[r].w, resolutions[r].h, scales[s]);
            int item_px = 0;
            int gap_px = 0;
            HudQuantizeListItem(&vp, 14.3f, 2.7f, &item_px, &gap_px);
            EXPECT_GE(item_px, 1);

            const int origin_y = 100;
            int prev_end = origin_y - gap_px;
            for (int i = 0; i < 8; ++i) {
                const int y = origin_y + i * (item_px + gap_px);
                const int h = item_px;
                EXPECT_EQ(y - prev_end, gap_px);
                EXPECT_EQ(h, item_px);
                prev_end = y + h;
            }

            // Tiny positive item size clamps to at least 1px
            int tiny_item = 0;
            HudQuantizeListItem(&vp, 0.01f, 0.0f, &tiny_item, nullptr);
            EXPECT_EQ(tiny_item, 1);
        }
    }
}

UTEST(hud_coord, Rule3ParentRelativeChaining)
{
    const hud_viewport_t vp = HudComputeViewport(1366, 768, 0.85f);

    // Health bar parent resolved in safe area
    const hud_rect_t health = HudResolveRect(
        &vp, nullptr, true,
        HUD_ANCHOR_CENTER, HUD_ANCHOR_BOTTOM,
        HUD_ANCHOR_CENTER, HUD_ANCHOR_BOTTOM,
        HudDimHu(-45.0f), HudDimHu(-18.0f),
        HudDimHu(70.0f), HudDimHu(14.0f)
    );

    // Armor bar stacked strictly above health bar's rounded integer bounds
    const int gap_px = (int)std::lroundf(2.0f * vp.unit_px);
    const hud_rect_t armor = HudResolveRect(
        &vp, &health, true,
        HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
        HUD_ANCHOR_LEFT, HUD_ANCHOR_BOTTOM,
        HudDimPx(0.0f), HudDimPx((float)(-gap_px)),
        HudDimPct(100.0f), HudDimHu(10.0f)
    );
    EXPECT_EQ(armor.x, health.x);
    EXPECT_EQ(armor.w, health.w);
    EXPECT_EQ(armor.y + armor.h + gap_px, health.y);

    // 50% width/height child centered inside parent rect
    const hud_rect_t child_half = HudResolveRect(
        &vp, &health, false,
        HUD_ANCHOR_CENTER, HUD_ANCHOR_MIDDLE,
        HUD_ANCHOR_CENTER, HUD_ANCHOR_MIDDLE,
        HudDimHu(0.0f), HudDimHu(0.0f),
        HudDimPct(50.0f), HudDimPct(50.0f)
    );
    EXPECT_GE(child_half.x, health.x);
    EXPECT_GE(child_half.y, health.y);
    EXPECT_LE(child_half.x + child_half.w, health.x + health.w);
    EXPECT_LE(child_half.y + child_half.h, health.y + health.h);
}

UTEST(hud_coord, Rule4CenteringParityAndMinimumBorderWidth)
{
    const float widths_hu[] = { 21.3f, 50.1f, 99.7f, 120.4f, 0.2f };

    // Even vid_w (1920) and odd vid_w (1365)
    const int even_w = 1920;
    const int odd_w = 1365;
    const hud_viewport_t vp_even = HudComputeViewport(even_w, 1080, 1.15f);
    const hud_viewport_t vp_odd  = HudComputeViewport(odd_w, 768, 0.85f);

    for (size_t i = 0; i < sizeof(widths_hu) / sizeof(widths_hu[0]); ++i) {
        const hud_rect_t r_even = HudResolveRect(
            &vp_even, nullptr, false,
            HUD_ANCHOR_CENTER, HUD_ANCHOR_MIDDLE,
            HUD_ANCHOR_CENTER, HUD_ANCHOR_MIDDLE,
            HudDimHu(0.0f), HudDimHu(0.0f),
            HudDimHu(widths_hu[i]), HudDimHu(10.0f),
            true
        );
        EXPECT_EQ(r_even.w & 1, even_w & 1);
        EXPECT_EQ(r_even.x, even_w - (r_even.x + r_even.w));

        const hud_rect_t r_odd = HudResolveRect(
            &vp_odd, nullptr, false,
            HUD_ANCHOR_CENTER, HUD_ANCHOR_MIDDLE,
            HUD_ANCHOR_CENTER, HUD_ANCHOR_MIDDLE,
            HudDimHu(0.0f), HudDimHu(0.0f),
            HudDimHu(widths_hu[i]), HudDimHu(10.0f),
            true
        );
        EXPECT_EQ(r_odd.w & 1, odd_w & 1);
        EXPECT_EQ(r_odd.x, odd_w - (r_odd.x + r_odd.w));
    }

    // Minimum border width
    const hud_viewport_t vp_720 = HudComputeViewport(1280, 720, 0.5f);
    EXPECT_EQ(HudScaleBorderPx(&vp_720, HudDimHu(0.0f)), 0);
    EXPECT_EQ(HudScaleBorderPx(&vp_720, HudDimPx(0.0f)), 0);
    EXPECT_EQ(HudScaleBorderPx(&vp_720, HudDimHu(0.1f)), 1);
    EXPECT_EQ(HudScaleBorderPx(&vp_720, HudDimPx(0.4f)), 1);
    EXPECT_EQ(HudScaleBorderPx(&vp_720, HudDimPct(0.1f), 100.0f), 1);
    EXPECT_EQ(HudScaleBorderPx(&vp_720, HudDimHu(2.0f)), 2);
}

UTEST(hud_coord, Rule5FontSizeQuantization)
{
    // Exact checkpoints for font_size_hu = 10.0f at user_scale = 1.0f across 720p..8K
    const struct {
        int w;
        int h;
        int expected_px;
    } checkpoints[] = {
        { 1280, 720,  20 },
        { 1920, 1080, 30 },
        { 2560, 1440, 40 },
        { 3840, 2160, 60 },
        { 5120, 2880, 80 },
        { 7680, 4320, 120 },
    };

    for (size_t i = 0; i < sizeof(checkpoints) / sizeof(checkpoints[0]); ++i) {
        const hud_viewport_t vp = HudComputeViewport(checkpoints[i].w, checkpoints[i].h, 1.0f);
        EXPECT_EQ(HudScaleFontPx(&vp, 10.0f), checkpoints[i].expected_px);
    }

    // Clamp minimum >= 8, 1px steps in [8, 16], 2px steps above 16
    const hud_viewport_t vp_1080 = HudComputeViewport(1920, 1080, 1.0f); // unit_px = 3.0f
    EXPECT_EQ(HudScaleFontPx(&vp_1080, 1.0f), 8);
    EXPECT_EQ(HudScaleFontPx(&vp_1080, 2.5f), 8);

    // 1px steps inside [8, 16]
    const hud_viewport_t vp_720_half = HudComputeViewport(1280, 720, 0.5f); // unit_px = 1.0f
    for (int sz = 8; sz <= 16; ++sz) {
        EXPECT_EQ(HudScaleFontPx(&vp_720_half, (float)sz), sz);
    }

    // Even integers strictly above 16 across fractional scales
    const float scales[] = { 0.5f, 0.75f, 0.85f, 1.15f, 1.25f, 1.5f };
    for (size_t s = 0; s < sizeof(scales) / sizeof(scales[0]); ++s) {
        const hud_viewport_t vp = HudComputeViewport(1366, 768, scales[s]);
        for (float hu = 2.0f; hu <= 30.0f; hu += 0.5f) {
            const int q = HudScaleFontPx(&vp, hu);
            EXPECT_GE(q, 8);
            if (q > 16) {
                EXPECT_EQ(q % 2, 0);
            }
        }
    }
}

UTEST(hud_coord, PhysicalToVirtualRoundTrips)
{
    const ResCase resolutions[] = {
        { 1280, 720,  2.0f },
        { 1920, 1080, 3.0f },
        { 2560, 1440, 4.0f },
        { 3840, 2160, 6.0f },
        { 5120, 2880, 8.0f },
        { 7680, 4320, 12.0f },
        { 1366, 768,  768.0f / 360.0f },
        { 1600, 900,  2.5f },
        { 1680, 1050, 1050.0f / 360.0f },
        { 1920, 1200, 1200.0f / 360.0f },
        { 3440, 1440, 4.0f },
        { 5120, 1440, 4.0f },
    };
    const float scales[] = { 0.75f, 1.0f, 1.15f };
    const float coords_hu[][2] = {
        { 0.0f, 0.0f },
        { 12.5f, 24.0f },
        { 120.25f, 88.75f },
        { 310.0f, 240.5f },
    };

    for (size_t r = 0; r < sizeof(resolutions) / sizeof(resolutions[0]); ++r) {
        for (size_t s = 0; s < sizeof(scales) / sizeof(scales[0]); ++s) {
            const hud_viewport_t vp = HudComputeViewport(resolutions[r].w, resolutions[r].h, scales[s]);
            for (size_t c = 0; c < sizeof(coords_hu) / sizeof(coords_hu[0]); ++c) {
                const hud_rect_t rect1 = HudResolveRect(
                    &vp, nullptr, false,
                    HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                    HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                    HudDimHu(coords_hu[c][0]), HudDimHu(coords_hu[c][1]),
                    HudDimHu(40.0f), HudDimHu(20.0f)
                );

                float hu_x = 0.0f;
                float hu_y = 0.0f;
                HudPhysicalToVirtual(&vp, (float)rect1.x, (float)rect1.y, &hu_x, &hu_y);

                const hud_rect_t rect2 = HudResolveRect(
                    &vp, nullptr, false,
                    HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                    HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
                    HudDimHu(hu_x), HudDimHu(hu_y),
                    HudDimHu(40.0f), HudDimHu(20.0f)
                );

                EXPECT_EQ(rect2.x, rect1.x);
                EXPECT_EQ(rect2.y, rect1.y);
            }
        }
    }
}

UTEST(hud_coord, Rule1RightBottomPivotSeamPrecision)
{
    // Regression: right/bottom-pivoted widgets sharing an exact anchor edge M with
    // left/top-pivoted siblings must not suffer float cancellation ((ax + ox - pw) + pw != ax + ox).
    struct SeamCase {
        int w;
        int h;
        float scale;
        bool use_safe;
        float m_hu;
    };
    const SeamCase cases[] = {
        { 1920, 1080, 1.05f, false, 10.0f },
        { 1280, 720,  1.05f, false, 55.0f },
        { 1920, 1200, 1.05f, false, 1.0f  },
        { 1920, 1200, 1.05f, false, 3.0f  },
        { 800,  600,  1.05f, true,  0.0f  },
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const hud_viewport_t vp = HudComputeViewport(cases[i].w, cases[i].h, cases[i].scale);

        const hud_rect_t left_sibling = HudResolveRect(
            &vp, nullptr, cases[i].use_safe,
            HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
            HUD_ANCHOR_RIGHT, HUD_ANCHOR_TOP,
            HudDimHu(cases[i].m_hu), HudDimHu(10.0f),
            HudDimHu(21.17f), HudDimHu(14.0f)
        );
        const hud_rect_t right_sibling = HudResolveRect(
            &vp, nullptr, cases[i].use_safe,
            HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
            HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
            HudDimHu(cases[i].m_hu), HudDimHu(10.0f),
            HudDimHu(19.83f), HudDimHu(14.0f)
        );
        EXPECT_EQ(left_sibling.x + left_sibling.w, right_sibling.x);

        const hud_rect_t top_sibling = HudResolveRect(
            &vp, nullptr, cases[i].use_safe,
            HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
            HUD_ANCHOR_LEFT, HUD_ANCHOR_BOTTOM,
            HudDimHu(10.0f), HudDimHu(cases[i].m_hu),
            HudDimHu(20.0f), HudDimHu(11.1f)
        );
        const hud_rect_t bottom_sibling = HudResolveRect(
            &vp, nullptr, cases[i].use_safe,
            HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
            HUD_ANCHOR_LEFT, HUD_ANCHOR_TOP,
            HudDimHu(10.0f), HudDimHu(cases[i].m_hu),
            HudDimHu(20.0f), HudDimHu(13.7f)
        );
        EXPECT_EQ(top_sibling.y + top_sibling.h, bottom_sibling.y);
    }
}

UTEST(hud_coord, NonFiniteInfGuards)
{
    const float pinf = std::numeric_limits<float>::infinity();
    const float ninf = -std::numeric_limits<float>::infinity();

    // +Inf / -Inf user_scale must fall back to 1.0f cleanly just like NaN / <= 0.
    const hud_viewport_t vp_pinf = HudComputeViewport(1920, 1080, pinf);
    EXPECT_TRUE(std::isfinite(vp_pinf.user_scale));
    EXPECT_TRUE(std::isfinite(vp_pinf.unit_px));
    EXPECT_NEAR(vp_pinf.user_scale, 1.0f, 1e-6f);
    EXPECT_NEAR(vp_pinf.unit_px, 3.0f, 1e-6f);

    const hud_viewport_t vp_ninf = HudComputeViewport(1920, 1080, ninf);
    EXPECT_NEAR(vp_ninf.user_scale, 1.0f, 1e-6f);
    EXPECT_NEAR(vp_ninf.unit_px, 3.0f, 1e-6f);

    // Huge finite font_size_hu must not signed-overflow (* 2) back down to 16.
    const hud_viewport_t vp1080 = HudComputeViewport(1920, 1080, 1.0f);
    EXPECT_GE(HudScaleFontPx(&vp1080, 1e9f), HudScaleFontPx(&vp1080, 100.0f));
}

// ============================================================================
// Milestone 2 Test Helpers & Mock Host
// ============================================================================

namespace {

struct LogCapture {
    std::vector<std::string> messages;
};

void CaptureLogFn(const char *msg, void *user)
{
    LogCapture *cap = static_cast<LogCapture *>(user);
    if (cap && msg) {
        cap->messages.push_back(std::string(msg));
    }
}

struct MockPicCall {
    int x, y, w, h;
    float s1, t1, s2, t2;
    float color[4];
    const shader_s *shader;
    std::string shader_name;
    bool rotated;
    float angle;
};

struct MockTextCall {
    int x, y, align;
    std::string text;
    qfontface_s *font;
    float color[4];
    int flags;
};

struct MockScissorRect {
    int x, y, w, h;
};

struct MockNativeCall {
    hud_widget_type_t type;
    hud_rect_t rect;
};

struct MockHostState {
    std::vector<MockPicCall> pics;
    std::vector<MockTextCall> texts;
    std::vector<MockScissorRect> set_scissors;
    std::vector<std::string> registered_pics;
    std::vector<MockNativeCall> native_calls;
    int poly_calls;
    MockScissorRect cur_scissor;
    unsigned int time_ms;
    LogCapture logs;

    MockHostState()
        : poly_calls(0), time_ms(12345)
    {
        cur_scissor.x = 0;
        cur_scissor.y = 0;
        cur_scissor.w = 1920;
        cur_scissor.h = 1080;
    }

    void ClearDraws()
    {
        pics.clear();
        texts.clear();
        native_calls.clear();
        poly_calls = 0;
    }
};

thread_local MockHostState *g_mock_host = nullptr;

std::string LookupMockShaderName(const shader_s *shader)
{
    const std::uintptr_t val = reinterpret_cast<std::uintptr_t>(shader);
    if (val == 1u) {
        return "*white";
    }
    if (g_mock_host && val >= 100u) {
        const std::size_t idx = static_cast<std::size_t>(val - 100u);
        if (idx < g_mock_host->registered_pics.size()) {
            return g_mock_host->registered_pics[idx];
        }
    }
    return "";
}

void MockDrawStretchPic(int x, int y, int w, int h, float s1, float t1, float s2, float t2,
                        const float *color, const shader_s *shader)
{
    if (!g_mock_host) {
        return;
    }
    MockPicCall c;
    c.x = x; c.y = y; c.w = w; c.h = h;
    c.s1 = s1; c.t1 = t1; c.s2 = s2; c.t2 = t2;
    if (color) {
        std::memcpy(c.color, color, sizeof(c.color));
    } else {
        c.color[0] = c.color[1] = c.color[2] = c.color[3] = 1.0f;
    }
    c.shader = shader;
    c.shader_name = LookupMockShaderName(shader);
    c.rotated = false;
    c.angle = 0.0f;
    g_mock_host->pics.push_back(c);
}

void MockDrawRotatedStretchPic(int x, int y, int w, int h, float s1, float t1, float s2, float t2,
                               float angle, const float *color, const shader_s *shader)
{
    if (!g_mock_host) {
        return;
    }
    MockPicCall c;
    c.x = x; c.y = y; c.w = w; c.h = h;
    c.s1 = s1; c.t1 = t1; c.s2 = s2; c.t2 = t2;
    if (color) {
        std::memcpy(c.color, color, sizeof(c.color));
    } else {
        c.color[0] = c.color[1] = c.color[2] = c.color[3] = 1.0f;
    }
    c.shader = shader;
    c.shader_name = LookupMockShaderName(shader);
    c.rotated = true;
    c.angle = angle;
    g_mock_host->pics.push_back(c);
}

void MockDrawPoly2D(int /*numverts*/, const float (*/*verts*/)[4], const float (*/*stcoords*/)[2],
                    const std::uint8_t (*/*colors*/)[4], int /*numelems*/,
                    const unsigned short * /*elems*/, const shader_s * /*shader*/)
{
    if (g_mock_host) {
        ++g_mock_host->poly_calls;
    }
}

bool MockDrawNativeWidget(const hud_widget_t *w, const hud_viewport_t * /*vp*/, void * /*user*/)
{
    if (!g_mock_host || !w) {
        return false;
    }
    MockNativeCall call;
    call.type = w->type;
    call.rect.x = w->resolved_x;
    call.rect.y = w->resolved_y;
    call.rect.w = w->resolved_w;
    call.rect.h = w->resolved_h;
    g_mock_host->native_calls.push_back(call);
    return true;
}

void MockGetScissor(int *x, int *y, int *w, int *h)
{
    if (!g_mock_host) {
        return;
    }
    if (x) *x = g_mock_host->cur_scissor.x;
    if (y) *y = g_mock_host->cur_scissor.y;
    if (w) *w = g_mock_host->cur_scissor.w;
    if (h) *h = g_mock_host->cur_scissor.h;
}

void MockSetScissor(int x, int y, int w, int h)
{
    if (!g_mock_host) {
        return;
    }
    g_mock_host->cur_scissor.x = x;
    g_mock_host->cur_scissor.y = y;
    g_mock_host->cur_scissor.w = w;
    g_mock_host->cur_scissor.h = h;
    g_mock_host->set_scissors.push_back(g_mock_host->cur_scissor);
}

shader_s *MockWhiteShader(void)
{
    return reinterpret_cast<shader_s *>(static_cast<std::uintptr_t>(1));
}

shader_s *MockRegisterPic(const char *name)
{
    if (!g_mock_host || !name) {
        return MockWhiteShader();
    }
    for (std::size_t i = 0; i < g_mock_host->registered_pics.size(); ++i) {
        if (g_mock_host->registered_pics[i] == name) {
            return reinterpret_cast<shader_s *>(static_cast<std::uintptr_t>(100 + i));
        }
    }
    g_mock_host->registered_pics.push_back(std::string(name));
    return reinterpret_cast<shader_s *>(
        static_cast<std::uintptr_t>(100 + g_mock_host->registered_pics.size() - 1));
}

qfontface_s *MockRegisterFont(const char * /*family*/, int /*style*/, unsigned int size)
{
    return reinterpret_cast<qfontface_s *>(static_cast<std::uintptr_t>(1000 + size));
}

int MockDrawString(int x, int y, int align, const char *str, qfontface_s *font,
                   float *color, int flags)
{
    if (g_mock_host && str) {
        MockTextCall t;
        t.x = x;
        t.y = y;
        t.align = align;
        t.text = str;
        t.font = font;
        t.flags = flags;
        if (color) {
            std::memcpy(t.color, color, sizeof(t.color));
        } else {
            t.color[0] = t.color[1] = t.color[2] = t.color[3] = 1.0f;
        }
        g_mock_host->texts.push_back(t);
    }
    return str ? (int)(std::strlen(str) * 8) : 0;
}

std::size_t MockDrawStringWidth(int x, int y, int align, const char *str, std::size_t /*maxwidth*/,
                                qfontface_s *font, float *color, int flags)
{
    return (std::size_t)MockDrawString(x, y, align, str, font, color, flags);
}

void MockDrawClampString(int x, int y, const char *str, int /*xmin*/, int /*ymin*/,
                         int /*xmax*/, int /*ymax*/, qfontface_s *font, float *color, int flags)
{
    MockDrawString(x, y, 0, str, font, color, flags);
}

void MockDrawRawChar(int x, int y, wchar_t num, qfontface_s *font, float *color)
{
    char buf[2] = { (char)(num & 0x7f), '\0' };
    MockDrawString(x, y, 0, buf, font, color, 0);
}

std::size_t MockFontHeight(qfontface_s * /*font*/)
{
    return 16;
}

std::size_t MockStrWidth(const char *str, qfontface_s * /*font*/, std::size_t maxlen, int /*flags*/)
{
    if (!str) {
        return 0;
    }
    std::size_t n = std::strlen(str);
    if (maxlen > 0 && n > maxlen) {
        n = maxlen;
    }
    return n * 8;
}

unsigned int MockMilliseconds(void)
{
    return g_mock_host ? g_mock_host->time_ms : 0u;
}

hud_host_t MakeMockHost(MockHostState *state)
{
    g_mock_host = state;
    hud_host_t h;
    std::memset(&h, 0, sizeof(h));
    h.user = &state->logs;
    h.DrawStretchPic = MockDrawStretchPic;
    h.DrawRotatedStretchPic = MockDrawRotatedStretchPic;
    h.DrawPoly2D = MockDrawPoly2D;
    h.GetScissor = MockGetScissor;
    h.SetScissor = MockSetScissor;
    h.RegisterPic = MockRegisterPic;
    h.WhiteShader = MockWhiteShader;
    h.RegisterFont = MockRegisterFont;
    h.RegisterSpecialFont = MockRegisterFont;
    h.DrawString = MockDrawString;
    h.DrawStringWidth = MockDrawStringWidth;
    h.DrawClampString = MockDrawClampString;
    h.DrawRawChar = MockDrawRawChar;
    h.FontHeight = MockFontHeight;
    h.StrWidth = MockStrWidth;
    h.Milliseconds = MockMilliseconds;
    h.Log = CaptureLogFn;
    return h;
}

bool ColorNear(const float a[4], const float b[4], float eps = 1e-4f)
{
    return std::fabs(a[0] - b[0]) <= eps &&
           std::fabs(a[1] - b[1]) <= eps &&
           std::fabs(a[2] - b[2]) <= eps &&
           std::fabs(a[3] - b[3]) <= eps;
}

bool RgbNear(const float a[4], const float b[4], float eps = 1e-4f)
{
    return std::fabs(a[0] - b[0]) <= eps &&
           std::fabs(a[1] - b[1]) <= eps &&
           std::fabs(a[2] - b[2]) <= eps &&
           a[3] > 0.0f;
}

void CopyId(char *dst, std::size_t cap, const char *src)
{
    std::snprintf(dst, cap, "%s", src);
}

} // namespace

// ============================================================================
// hud_vis Suite
// ============================================================================

UTEST(hud_vis, CategoryMatchingAndCombinedRule)
{
    hud_widget_t w;
    HudWidgetInitDefault(&w, HUD_W_WEAPON_BAR);
    // `vis playing chasing !instagib !race !tutorial`
    w.vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
    w.vis_forbid = HUD_VIS_INSTAGIB | HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL;

    hud_telemetry_t t;
    HudTelemetryInit(&t);
    t.is_playing = true;
    EXPECT_TRUE(HudEvalVisibility(&w, HudComputeVisibilityMask(&t)));

    t.is_playing = false;
    t.is_chasing = true;
    EXPECT_TRUE(HudEvalVisibility(&w, HudComputeVisibilityMask(&t)));

    t.is_chasing = false;
    t.is_spectating = true;
    EXPECT_FALSE(HudEvalVisibility(&w, HudComputeVisibilityMask(&t)));

    t.is_spectating = false;
    t.is_playing = true;
    t.instagib = true;
    EXPECT_FALSE(HudEvalVisibility(&w, HudComputeVisibilityMask(&t)));

    t.instagib = false;
    t.race = true;
    EXPECT_FALSE(HudEvalVisibility(&w, HudComputeVisibilityMask(&t)));

    t.race = false;
    t.tutorial = true;
    EXPECT_FALSE(HudEvalVisibility(&w, HudComputeVisibilityMask(&t)));

    // Gametype OR + State AND
    hud_widget_t w2;
    HudWidgetInitDefault(&w2, HUD_W_SCORES_TEAM);
    w2.vis_gametype_any = HUD_VIS_TEAM_MODE | HUD_VIS_FFA_MODE;
    w2.vis_state_all = HUD_VIS_WARMUP | HUD_VIS_SCOREBOARD;

    HudTelemetryInit(&t);
    t.team_based = true;
    t.warmup = true;
    EXPECT_FALSE(HudEvalVisibility(&w2, HudComputeVisibilityMask(&t))); // missing scoreboard

    t.scoreboard_shown = true;
    EXPECT_TRUE(HudEvalVisibility(&w2, HudComputeVisibilityMask(&t)));

    t.team_based = false;
    t.individual_gametype = true;
    EXPECT_TRUE(HudEvalVisibility(&w2, HudComputeVisibilityMask(&t))); // OR gametype matches FFA

    t.individual_gametype = false;
    t.race = true;
    EXPECT_FALSE(HudEvalVisibility(&w2, HudComputeVisibilityMask(&t)));

    // Disabled widget is never visible
    w2.enabled = false;
    t.team_based = true;
    EXPECT_FALSE(HudEvalVisibility(&w2, HudComputeVisibilityMask(&t)));
}

// ============================================================================
// hud_parents Suite
// ============================================================================

UTEST(hud_parents, TopologicalEvalOrderAndDrawOrder)
{
    hud_profile_t p;
    HudProfileInitEmpty(&p);
    p.num_widgets = 4;

    // Declare child-before-parent: grandchild(0) -> child(1) -> parent(2), plus sibling(3)
    HudWidgetInitDefault(&p.widgets[0], HUD_W_CUSTOM_TEXT);
    CopyId(p.widgets[0].id, sizeof(p.widgets[0].id), "grandchild");
    CopyId(p.widgets[0].parent_id, sizeof(p.widgets[0].parent_id), "child");
    p.widgets[0].z_order = 5;

    HudWidgetInitDefault(&p.widgets[1], HUD_W_ARMOR);
    CopyId(p.widgets[1].id, sizeof(p.widgets[1].id), "child");
    CopyId(p.widgets[1].parent_id, sizeof(p.widgets[1].parent_id), "root");
    p.widgets[1].z_order = -1;

    HudWidgetInitDefault(&p.widgets[2], HUD_W_HEALTH);
    CopyId(p.widgets[2].id, sizeof(p.widgets[2].id), "root");
    p.widgets[2].z_order = 5;

    HudWidgetInitDefault(&p.widgets[3], HUD_W_AMMO);
    CopyId(p.widgets[3].id, sizeof(p.widgets[3].id), "other");
    p.widgets[3].z_order = 0;

    LogCapture logs;
    HudResolveParents(&p, CaptureLogFn, &logs);
    EXPECT_EQ((int)logs.messages.size(), 0);
    EXPECT_EQ(p.widgets[0].parent_index, 1);
    EXPECT_EQ(p.widgets[1].parent_index, 2);
    EXPECT_EQ(p.widgets[2].parent_index, -1);

    int pos[4] = { -1, -1, -1, -1 };
    for (int i = 0; i < 4; ++i) {
        pos[p.eval_order[i]] = i;
    }
    EXPECT_LT(pos[2], pos[1]); // root before child
    EXPECT_LT(pos[1], pos[0]); // child before grandchild

    // draw_order: z=-1 (idx 1), z=0 (idx 3), z=5 (idx 0 before idx 2 by declaration stability)
    EXPECT_EQ(p.draw_order[0], 1);
    EXPECT_EQ(p.draw_order[1], 3);
    EXPECT_EQ(p.draw_order[2], 0);
    EXPECT_EQ(p.draw_order[3], 2);
}

UTEST(hud_parents, CycleBreakingSelfParentAndHiddenParentLayout)
{
    hud_profile_t p;
    HudProfileInitEmpty(&p);
    p.num_widgets = 6;

    // Self-parent
    HudWidgetInitDefault(&p.widgets[0], HUD_W_FPS);
    CopyId(p.widgets[0].id, sizeof(p.widgets[0].id), "self_w");
    CopyId(p.widgets[0].parent_id, sizeof(p.widgets[0].parent_id), "self_w");

    // 3-node cycle: a -> b -> c -> a
    HudWidgetInitDefault(&p.widgets[1], HUD_W_SPEED);
    CopyId(p.widgets[1].id, sizeof(p.widgets[1].id), "cyc_a");
    CopyId(p.widgets[1].parent_id, sizeof(p.widgets[1].parent_id), "cyc_b");

    HudWidgetInitDefault(&p.widgets[2], HUD_W_STRAFE);
    CopyId(p.widgets[2].id, sizeof(p.widgets[2].id), "cyc_b");
    CopyId(p.widgets[2].parent_id, sizeof(p.widgets[2].parent_id), "cyc_c");

    HudWidgetInitDefault(&p.widgets[3], HUD_W_KEYSTATE);
    CopyId(p.widgets[3].id, sizeof(p.widgets[3].id), "cyc_c");
    CopyId(p.widgets[3].parent_id, sizeof(p.widgets[3].parent_id), "cyc_a");

    // Hidden parent + 2 children (inherit_vis false vs true)
    HudWidgetInitDefault(&p.widgets[4], HUD_W_HEALTH);
    CopyId(p.widgets[4].id, sizeof(p.widgets[4].id), "hidden_parent");
    p.widgets[4].vis_viewer_any = HUD_VIS_SPECTATING; // hidden when playing
    p.widgets[4].anchor_h = HUD_ANCHOR_LEFT;
    p.widgets[4].anchor_v = HUD_ANCHOR_BOTTOM;
    p.widgets[4].pivot_h = HUD_ANCHOR_LEFT;
    p.widgets[4].pivot_v = HUD_ANCHOR_BOTTOM;
    p.widgets[4].x = HudDimHu(10.0f);
    p.widgets[4].y = HudDimHu(-10.0f);
    p.widgets[4].w = HudDimHu(80.0f);
    p.widgets[4].h = HudDimHu(16.0f);

    HudWidgetInitDefault(&p.widgets[5], HUD_W_ARMOR);
    CopyId(p.widgets[5].id, sizeof(p.widgets[5].id), "child_keep_vis");
    CopyId(p.widgets[5].parent_id, sizeof(p.widgets[5].parent_id), "hidden_parent");
    p.widgets[5].inherit_vis = false;
    p.widgets[5].anchor_h = HUD_ANCHOR_LEFT;
    p.widgets[5].anchor_v = HUD_ANCHOR_TOP;
    p.widgets[5].pivot_h = HUD_ANCHOR_LEFT;
    p.widgets[5].pivot_v = HUD_ANCHOR_BOTTOM;
    p.widgets[5].x = HudDimHu(0.0f);
    p.widgets[5].y = HudDimHu(-2.0f);
    p.widgets[5].w = HudDimPct(100.0f);
    p.widgets[5].h = HudDimHu(10.0f);

    LogCapture logs;
    HudResolveParents(&p, CaptureLogFn, &logs);
    EXPECT_GE((int)logs.messages.size(), 2); // self-parent warning + cycle warning
    EXPECT_EQ(p.widgets[0].parent_index, -1);

    // Add a 7th widget with inherit_vis = true and re-resolve
    p.num_widgets = 7;
    HudWidgetInitDefault(&p.widgets[6], HUD_W_CUSTOM_BOX);
    CopyId(p.widgets[6].id, sizeof(p.widgets[6].id), "child_inherit_vis");
    CopyId(p.widgets[6].parent_id, sizeof(p.widgets[6].parent_id), "hidden_parent");
    p.widgets[6].inherit_vis = true;
    p.widgets[6].w = HudDimHu(20.0f);
    p.widgets[6].h = HudDimHu(10.0f);
    HudResolveParents(&p, CaptureLogFn, &logs);

    hud_telemetry_t telem;
    HudTelemetryInit(&telem);
    telem.is_playing = true;

    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);
    HudLayoutProfile(&p, &vp, &telem);

    EXPECT_FALSE(p.widgets[4].resolved_visible);
    EXPECT_GT(p.widgets[4].resolved_w, 0);
    EXPECT_TRUE(p.widgets[5].resolved_visible);
    EXPECT_EQ(p.widgets[5].resolved_x, p.widgets[4].resolved_x);
    EXPECT_EQ(p.widgets[5].resolved_w, p.widgets[4].resolved_w);
    EXPECT_LT(p.widgets[5].resolved_y + p.widgets[5].resolved_h, p.widgets[4].resolved_y);

    EXPECT_FALSE(p.widgets[6].resolved_visible); // inherit_vis == true hides when parent hidden
}

// ============================================================================
// hud_format Suite
// ============================================================================

UTEST(hud_format, IsNativeFormatAndValidateSaveName)
{
    const char *bom_native = "\xEF\xBB\xBF  // lead comment\n/* block */ hud \"My HUD\" { }";
    EXPECT_TRUE(HudIsNativeFormat(bom_native, std::strlen(bom_native)));

    const char *brace_native = "hud{widget a{type health}}";
    EXPECT_TRUE(HudIsNativeFormat(brace_native, std::strlen(brace_native)));

    const char *legacy = "// comment\nsetAlign 1 3\nsetCursor 0 #HEIGHT\n";
    EXPECT_FALSE(HudIsNativeFormat(legacy, std::strlen(legacy)));

    const char *ident_prefix = "hud_legacy 1";
    EXPECT_FALSE(HudIsNativeFormat(ident_prefix, std::strlen(ident_prefix)));

    const char *unclosed_comment = "/* unterminated hud { }";
    EXPECT_FALSE(HudIsNativeFormat(unclosed_comment, std::strlen(unclosed_comment)));
    EXPECT_FALSE(HudIsNativeFormat("", 0));
    EXPECT_FALSE(HudIsNativeFormat(nullptr, 10));

    char out_name[128];
    LogCapture logs;
    EXPECT_TRUE(HudValidateSaveName("comp_hud-2026", out_name, sizeof(out_name), CaptureLogFn, &logs));
    EXPECT_STREQ(out_name, "comp_hud-2026.hud");

    std::string exact_54(54, 'a');
    EXPECT_TRUE(HudValidateSaveName(exact_54.c_str(), out_name, sizeof(out_name)));
    std::string expected_54 = exact_54 + ".hud";
    EXPECT_STREQ(out_name, expected_54.c_str());

    std::string too_long_55(55, 'a');
    EXPECT_FALSE(HudValidateSaveName(too_long_55.c_str(), out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName(nullptr, out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("../evil", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("sub/hud", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("sub\\hud", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("my.hud", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("bad name", out_name, sizeof(out_name)));

    // Built-in overwrite blocks (case-insensitive)
    EXPECT_FALSE(HudValidateSaveName("default", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("Default", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("SPEC", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("Adem", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("classic", out_name, sizeof(out_name)));
    EXPECT_FALSE(HudValidateSaveName("DEFAULT_TOUCH", out_name, sizeof(out_name)));
}

UTEST(hud_format, RoundTripEightSymbolicPickupRulesAndFeatures)
{
    const char *src =
        "\xEF\xBB\xBF// Header comment\n"
        "/* Multi-line\n"
        "   block comment */\n"
        "hud \"Pro RoundTrip\"\n"
        "{\n"
        "    author \"Tester\"; scale 1.25\n"
        "    safe_aspect 16:9\n"
        "    safe_margin 8\n"
        "    grid 4\n"
        "    widget clock\n"
        "    {\n"
        "        type clock; anchor center top; pivot center top\n"
        "        pos 0hu 4px; size 50% 16\n"
        "        font Virtue 12 bold-italic\n"
        "        text_shadow 1\n"
        "        shadow_offset 0.5hu\n"
        "        shadow_color 0 0 0 0.75\n"
        "        vis playing chasing !instagib !race !tutorial\n"
        "        rule pickup_item == red_armor    { fg 1 0 0 1 }\n"
        "        rule pickup_item == yellow_armor { fg 1 1 0 1 }\n"
        "        rule pickup_item == green_armor  { fg 0 1 0 1 }\n"
        "        rule pickup_item == mega_health  { fg 1 0 1 1 }\n"
        "        rule pickup_item == ultra_health { fg 0.3 0.6 1 1 }\n"
        "        rule pickup_item == quad         { fg 1 0.5 0 1 }\n"
        "        rule pickup_item == warshell     { fg 0 1 1 1 }\n"
        "        rule pickup_item == regen        { fg 0.5 1 0.5 1; bg 0 0 0 0.5; pulse 1 }\n"
        "    }\n"
        "}\n";

    hud_profile_t p1;
    LogCapture logs;
    EXPECT_TRUE(HudParseProfile(src, std::strlen(src), &p1, CaptureLogFn, &logs));
    EXPECT_EQ((int)logs.messages.size(), 0);
    EXPECT_STREQ(p1.name, "Pro RoundTrip");
    EXPECT_STREQ(p1.author, "Tester");
    EXPECT_NEAR(p1.scale, 1.25f, 1e-5f);
    EXPECT_NEAR(p1.safe_aspect_max, 16.0f / 9.0f, 1e-5f);
    EXPECT_NEAR(p1.safe_margin, 8.0f, 1e-5f);
    EXPECT_NEAR(p1.editor_grid_size, 4.0f, 1e-5f);
    EXPECT_EQ(p1.num_widgets, 1);

    const hud_widget_t &cw = p1.widgets[0];
    EXPECT_EQ(cw.type, HUD_W_CLOCK);
    EXPECT_EQ(cw.x.unit, HUD_UNIT_HU);
    EXPECT_EQ(cw.y.unit, HUD_UNIT_PX);
    EXPECT_NEAR(cw.y.value, 4.0f, 1e-5f);
    EXPECT_EQ(cw.w.unit, HUD_UNIT_PCT);
    EXPECT_NEAR(cw.w.value, 50.0f, 1e-5f);
    EXPECT_EQ(cw.style.font_style, HUD_FONT_BOLD_ITALIC);
    EXPECT_EQ((int)cw.style.num_rules, 8);
    EXPECT_NEAR(cw.style.rules[0].threshold, (float)HUD_ITEM_ARMOR_RA, 1e-4f);
    EXPECT_NEAR(cw.style.rules[1].threshold, (float)HUD_ITEM_ARMOR_YA, 1e-4f);
    EXPECT_NEAR(cw.style.rules[2].threshold, (float)HUD_ITEM_ARMOR_GA, 1e-4f);
    EXPECT_NEAR(cw.style.rules[3].threshold, (float)HUD_ITEM_HEALTH_MEGA, 1e-4f);
    EXPECT_NEAR(cw.style.rules[4].threshold, (float)HUD_ITEM_HEALTH_ULTRA, 1e-4f);
    EXPECT_NEAR(cw.style.rules[5].threshold, (float)HUD_ITEM_POWERUP_QUAD, 1e-4f);
    EXPECT_NEAR(cw.style.rules[6].threshold, (float)HUD_ITEM_POWERUP_SHELL, 1e-4f);
    EXPECT_NEAR(cw.style.rules[7].threshold, (float)HUD_ITEM_POWERUP_REGEN, 1e-4f);
    EXPECT_TRUE(cw.style.rules[7].override_bg);
    EXPECT_TRUE(cw.style.rules[7].pulse);

    // Format and verify symbolic tokens appear in serialized output
    std::size_t req_len = 0;
    EXPECT_FALSE(HudFormatProfile(&p1, nullptr, 0, &req_len));
    EXPECT_GT(req_len, (std::size_t)0);

    std::vector<char> buf(req_len + 1, '\0');
    EXPECT_FALSE(HudFormatProfile(&p1, &buf[0], req_len, nullptr)); // capacity == req_len must fail (needs +1 for NUL)
    EXPECT_TRUE(HudFormatProfile(&p1, &buf[0], buf.size(), &req_len));

    const std::string formatted(&buf[0], req_len);
    EXPECT_TRUE(formatted.find("red_armor") != std::string::npos);
    EXPECT_TRUE(formatted.find("yellow_armor") != std::string::npos);
    EXPECT_TRUE(formatted.find("green_armor") != std::string::npos);
    EXPECT_TRUE(formatted.find("mega_health") != std::string::npos);
    EXPECT_TRUE(formatted.find("ultra_health") != std::string::npos);
    EXPECT_TRUE(formatted.find("quad") != std::string::npos);
    EXPECT_TRUE(formatted.find("warshell") != std::string::npos);
    EXPECT_TRUE(formatted.find("regen") != std::string::npos);
    EXPECT_TRUE(formatted.find("16:9") != std::string::npos);

    // Round-trip default profile (14 widgets)
    hud_profile_t def_p;
    HudProfileResetDefault(&def_p);
    std::size_t def_len = 0;
    EXPECT_FALSE(HudFormatProfile(&def_p, nullptr, 0, &def_len));
    std::vector<char> def_buf(def_len + 1, '\0');
    EXPECT_TRUE(HudFormatProfile(&def_p, &def_buf[0], def_buf.size(), &def_len));

    hud_profile_t parsed_def;
    LogCapture rt_logs;
    EXPECT_TRUE(HudParseProfile(&def_buf[0], def_len, &parsed_def, CaptureLogFn, &rt_logs));
    EXPECT_EQ((int)rt_logs.messages.size(), 0);
    EXPECT_EQ(parsed_def.num_widgets, def_p.num_widgets);
    EXPECT_STREQ(parsed_def.name, def_p.name);
    for (int i = 0; i < def_p.num_widgets; ++i) {
        EXPECT_STREQ(parsed_def.widgets[i].id, def_p.widgets[i].id);
        EXPECT_EQ(parsed_def.widgets[i].type, def_p.widgets[i].type);
        EXPECT_EQ(parsed_def.widgets[i].parent_index, def_p.widgets[i].parent_index);
        EXPECT_EQ(parsed_def.widgets[i].style.num_rules, def_p.widgets[i].style.num_rules);
    }
}

UTEST(hud_format, MalformedUnknownBlocksOversizedTokensAndNonFiniteGuards)
{
    // Unknown key + unknown nested sub-block + NaN/Inf + oversized id/param_str
    std::string long_id(80, 'x');
    std::string long_param(200, 'y');
    std::string text =
        "hud \"Robust\"\n"
        "{\n"
        "    scale nan\n"
        "    safe_aspect inf\n"
        "    future_block arg1\n"
        "    {\n"
        "        nested { deep 1 2 3 }\n"
        "    }\n"
        "    widget " + long_id + "\n"
        "    {\n"
        "        type health\n"
        "        unknown_scalar 42 foo\n"
        "        pos nan -inf\n"
        "        fg inf 0.5 0.5 1.0\n"
        "        param_str \"" + long_param + "\"\n"
        "        size 60 14\n"
        "    }\n"
        "}\n";

    hud_profile_t p;
    LogCapture logs;
    EXPECT_TRUE(HudParseProfile(text.c_str(), text.size(), &p, CaptureLogFn, &logs));
    EXPECT_GE((int)logs.messages.size(), 5);
    // Verify line:col prefix appears in warnings
    EXPECT_TRUE(logs.messages[0].find(":") != std::string::npos);

    EXPECT_TRUE(std::isfinite(p.scale));
    EXPECT_NEAR(p.scale, 1.0f, 1e-6f);
    EXPECT_TRUE(std::isfinite(p.safe_aspect_max));
    EXPECT_EQ(p.num_widgets, 1);
    EXPECT_EQ(std::strlen(p.widgets[0].id), (std::size_t)47);
    EXPECT_EQ(std::strlen(p.widgets[0].param_str), (std::size_t)127);
    EXPECT_TRUE(std::isfinite(p.widgets[0].x.value));
    EXPECT_TRUE(std::isfinite(p.widgets[0].y.value));
    EXPECT_NEAR(p.widgets[0].w.value, 60.0f, 1e-5f);

    // Unclosed brace must fail cleanly
    const char *unclosed = "hud \"Bad\" { widget a { type health ";
    EXPECT_FALSE(HudParseProfile(unclosed, std::strlen(unclosed), &p, CaptureLogFn, &logs));

    // Deeply nested unknown braces (> 32) must fail cleanly without stack overflow
    std::string deep = "hud \"Deep\" { future ";
    for (int i = 0; i < 40; ++i) deep += "{ ";
    for (int i = 0; i < 40; ++i) deep += "} ";
    deep += "}";
    EXPECT_FALSE(HudParseProfile(deep.c_str(), deep.size(), &p, CaptureLogFn, &logs));
}

// ============================================================================
// hud_rules Suite
// ============================================================================

UTEST(hud_rules, OperatorsAndShowPickupGating)
{
    hud_widget_t w;
    HudWidgetInitDefault(&w, HUD_W_CLOCK);
    w.style.fg_color[0] = 1.0f; w.style.fg_color[1] = 1.0f; w.style.fg_color[2] = 1.0f; w.style.fg_color[3] = 1.0f;
    w.style.bg_color[0] = 0.0f; w.style.bg_color[1] = 0.0f; w.style.bg_color[2] = 0.0f; w.style.bg_color[3] = 0.5f;

    // 1. Test pickup_item gating via show_pickup (1 vs 0)
    w.style.num_rules = 1;
    w.style.rules[0].stat_id = HUD_STAT_PICKUP_ITEM;
    w.style.rules[0].op = RULE_EQ;
    w.style.rules[0].threshold = (float)HUD_ITEM_ARMOR_RA;
    w.style.rules[0].override_fg = true;
    w.style.rules[0].fg_color[0] = 1.0f; w.style.rules[0].fg_color[1] = 0.0f; w.style.rules[0].fg_color[2] = 0.0f; w.style.rules[0].fg_color[3] = 1.0f;
    w.style.rules[0].pulse = true;

    hud_telemetry_t t;
    HudTelemetryInit(&t);
    t.pickup_item = HUD_ITEM_ARMOR_RA;
    t.show_pickup = 1;

    float fg[4], bg[4];
    bool pulse = false;
    HudEvalColorRules(&w, &t, fg, bg, &pulse);
    EXPECT_NEAR(fg[0], 1.0f, 1e-5f);
    EXPECT_NEAR(fg[1], 0.0f, 1e-5f);
    EXPECT_TRUE(pulse);

    t.show_pickup = 0; // gated off!
    HudEvalColorRules(&w, &t, fg, bg, &pulse);
    EXPECT_NEAR(fg[1], 1.0f, 1e-5f); // stays default white
    EXPECT_FALSE(pulse);

    // 2. Test all 6 operators on HUD_STAT_HEALTH
    const hud_rule_op_t ops[] = { RULE_LT, RULE_LE, RULE_GT, RULE_GE, RULE_EQ, RULE_NE };
    const bool expect_at_50[] = { false, true, false, true, true, false };
    for (int i = 0; i < 6; ++i) {
        w.style.num_rules = 1;
        w.style.rules[0].stat_id = HUD_STAT_HEALTH;
        w.style.rules[0].op = ops[i];
        w.style.rules[0].threshold = 50.0f;
        w.style.rules[0].override_fg = true;
        w.style.rules[0].fg_color[0] = 0.2f;
        w.style.rules[0].fg_color[1] = 0.3f;
        w.style.rules[0].fg_color[2] = 0.4f;
        w.style.rules[0].fg_color[3] = 1.0f;
        w.style.rules[0].pulse = false;

        t.health = 50;
        HudEvalColorRules(&w, &t, fg, bg, &pulse);
        const bool matched = (std::fabs(fg[0] - 0.2f) < 1e-4f);
        EXPECT_EQ(matched, expect_at_50[i]);
    }
}

// ============================================================================
// hud_draw2d & hud_widgets Mock Host Suites
// ============================================================================

UTEST(hud_draw2d, ScissorStackIntersectionAndRestore)
{
    MockHostState state;
    state.cur_scissor.x = 10;
    state.cur_scissor.y = 20;
    state.cur_scissor.w = 800;
    state.cur_scissor.h = 600;
    hud_host_t host = MakeMockHost(&state);
    HudResetScissorStack();
    EXPECT_EQ(HudGetScissorStackDepth(), 0);

    EXPECT_TRUE(HudPushScissor(&host, 50, 40, 200, 100));
    EXPECT_EQ(HudGetScissorStackDepth(), 1);
    EXPECT_EQ(state.cur_scissor.x, 50);
    EXPECT_EQ(state.cur_scissor.y, 40);
    EXPECT_EQ(state.cur_scissor.w, 200);
    EXPECT_EQ(state.cur_scissor.h, 100);

    EXPECT_TRUE(HudPushScissor(&host, 100, 80, 300, 100));
    EXPECT_EQ(HudGetScissorStackDepth(), 2);
    EXPECT_EQ(state.cur_scissor.x, 100);
    EXPECT_EQ(state.cur_scissor.y, 80);
    EXPECT_EQ(state.cur_scissor.w, 150);
    EXPECT_EQ(state.cur_scissor.h, 60);

    HudPopScissor(&host);
    EXPECT_EQ(HudGetScissorStackDepth(), 1);
    EXPECT_EQ(state.cur_scissor.x, 50);
    EXPECT_EQ(state.cur_scissor.y, 40);
    EXPECT_EQ(state.cur_scissor.w, 200);
    EXPECT_EQ(state.cur_scissor.h, 100);

    HudPopScissor(&host);
    EXPECT_EQ(HudGetScissorStackDepth(), 0);
    EXPECT_EQ(state.cur_scissor.x, 10);
    EXPECT_EQ(state.cur_scissor.y, 20);
    EXPECT_EQ(state.cur_scissor.w, 800);
    EXPECT_EQ(state.cur_scissor.h, 600);

    // Pop on empty stack is a safe no-op
    HudPopScissor(&host);
    EXPECT_EQ(HudGetScissorStackDepth(), 0);

    // Depth limit guard
    for (int i = 0; i < HUD_MAX_SCISSOR_DEPTH; ++i) {
        EXPECT_TRUE(HudPushScissor(&host, 10, 20, 100, 100));
    }
    EXPECT_FALSE(HudPushScissor(&host, 10, 20, 50, 50));
    EXPECT_EQ(HudGetScissorStackDepth(), HUD_MAX_SCISSOR_DEPTH);
    HudResetScissorStack();
}

UTEST(hud_draw2d, ProgressBarOverstackAndZeroMaxGuards)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);

    const float bg[4]   = { 0.1f, 0.1f, 0.1f, 0.5f };
    const float fill[4] = { 0.2f, 0.8f, 0.2f, 1.0f };
    const float over[4] = { 0.2f, 0.8f, 1.0f, 1.0f };

    // max_value <= 0 must not crash or draw fill
    HudDrawProgressBar(&host, 10, 20, 200, 20, 50.0f, 0.0f, bg, fill, over);
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        EXPECT_FALSE(ColorNear(state.pics[i].color, fill));
        EXPECT_FALSE(ColorNear(state.pics[i].color, over));
    }

    // Overstack (150 / 100) draws base 100% fill and 50% overstack layer
    state.ClearDraws();
    HudDrawProgressBar(&host, 10, 20, 200, 20, 150.0f, 100.0f, bg, fill, over);
    int fill_w = -1;
    int over_w = -1;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (ColorNear(state.pics[i].color, fill)) {
            fill_w = state.pics[i].w;
        } else if (ColorNear(state.pics[i].color, over)) {
            over_w = state.pics[i].w;
        }
    }
    EXPECT_EQ(fill_w, 200);
    EXPECT_EQ(over_w, 100);
}

UTEST(hud_widgets, AmmoMaxNormalizationAndStyleToggles)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);

    hud_profile_t prof;
    HudProfileInitEmpty(&prof);
    prof.num_widgets = 1;
    hud_widget_t &ammo_w = prof.widgets[0];
    HudWidgetInitDefault(&ammo_w, HUD_W_AMMO);
    CopyId(ammo_w.id, sizeof(ammo_w.id), "ammo");
    ammo_w.anchor_h = HUD_ANCHOR_LEFT;
    ammo_w.anchor_v = HUD_ANCHOR_TOP;
    ammo_w.pivot_h = HUD_ANCHOR_LEFT;
    ammo_w.pivot_v = HUD_ANCHOR_TOP;
    ammo_w.use_safe_area = false;
    ammo_w.x = HudDimPx(0.0f);
    ammo_w.y = HudDimPx(0.0f);
    ammo_w.w = HudDimPx(100.0f);
    ammo_w.h = HudDimPx(30.0f);
    ammo_w.style.show_icon = false;
    ammo_w.style.show_bar = true;
    ammo_w.style.bar_mode = HUD_BAR_HORIZONTAL;
    ammo_w.style.show_value = true;
    ammo_w.style.fg_color[0] = 0.0f; ammo_w.style.fg_color[1] = 1.0f;
    ammo_w.style.fg_color[2] = 0.0f; ammo_w.style.fg_color[3] = 1.0f;
    HudResolveParents(&prof);

    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);
    hud_telemetry_t telem;
    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.weapon = HUD_WEAP_ROCKETLAUNCHER;
    telem.ammo = 10;
    telem.ammo_max = 50; // 10/50 = 20%

    // 1. Standard normalization (ammo_max = 50 -> 20% fill)
    HudDrawFrame(&host, &prof, &vp, &telem);
    EXPECT_GE((int)state.texts.size(), 1);
    bool found_10 = false;
    for (std::size_t i = 0; i < state.texts.size(); ++i) {
        if (state.texts[i].text == "10") found_10 = true;
    }
    EXPECT_TRUE(found_10);

    int fill_w_50 = -1;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (RgbNear(state.pics[i].color, ammo_w.style.fg_color)) {
            fill_w_50 = state.pics[i].w;
        }
    }
    EXPECT_GT(fill_w_50, 0);

    // 2. param_float[0] override (10/20 = 50% fill -> wider than 10/50)
    state.ClearDraws();
    ammo_w.param_float[0] = 20.0f;
    HudDrawFrame(&host, &prof, &vp, &telem);
    int fill_w_20 = -1;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (RgbNear(state.pics[i].color, ammo_w.style.fg_color)) {
            fill_w_20 = state.pics[i].w;
        }
    }
    EXPECT_GT(fill_w_20, fill_w_50);

    // 3. ammo_max <= 0 guard (safe 0% fill, no crash/NaN)
    state.ClearDraws();
    ammo_w.param_float[0] = 0.0f;
    telem.ammo_max = 0;
    HudDrawFrame(&host, &prof, &vp, &telem);
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        EXPECT_FALSE(RgbNear(state.pics[i].color, ammo_w.style.fg_color));
    }

    // 4. Gunblade still draws icon when show_icon=true even though ammo value/bar hidden
    state.ClearDraws();
    telem.weapon = HUD_WEAP_GUNBLADE;
    ammo_w.style.show_icon = true;
    HudDrawFrame(&host, &prof, &vp, &telem);
    EXPECT_EQ((int)state.texts.size(), 0);
    EXPECT_GE((int)state.pics.size(), 1);

    // 5. show_value=false suppresses numeric text, show_bar=false / HUD_BAR_NONE suppresses bar fill
    telem.weapon = HUD_WEAP_ROCKETLAUNCHER;
    telem.ammo = 10;
    telem.ammo_max = 50;
    ammo_w.style.show_icon = false;
    ammo_w.style.show_value = false;
    ammo_w.style.show_bar = true;
    state.ClearDraws();
    HudDrawFrame(&host, &prof, &vp, &telem);
    EXPECT_EQ((int)state.texts.size(), 0);
    int fill_no_text = -1;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (RgbNear(state.pics[i].color, ammo_w.style.fg_color)) {
            fill_no_text = state.pics[i].w;
        }
    }
    EXPECT_GT(fill_no_text, 0);

    ammo_w.style.show_value = true;
    ammo_w.style.bar_mode = HUD_BAR_NONE;
    state.ClearDraws();
    HudDrawFrame(&host, &prof, &vp, &telem);
    EXPECT_GE((int)state.texts.size(), 1);
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        EXPECT_FALSE(RgbNear(state.pics[i].color, ammo_w.style.fg_color));
    }
}

UTEST(hud_widgets, HealthAndArmorBarModes)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    hud_telemetry_t telem;
    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.health = 75;
    telem.armor = 50;

    const std::uint8_t modes[] = {
        HUD_BAR_NONE, HUD_BAR_HORIZONTAL, HUD_BAR_VERTICAL, HUD_BAR_SEGMENTED
    };

    for (std::size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); ++m) {
        hud_profile_t prof;
        HudProfileInitEmpty(&prof);
        prof.num_widgets = 2;

        HudWidgetInitDefault(&prof.widgets[0], HUD_W_HEALTH);
        CopyId(prof.widgets[0].id, sizeof(prof.widgets[0].id), "health");
        prof.widgets[0].use_safe_area = false;
        prof.widgets[0].x = HudDimPx(10.0f);
        prof.widgets[0].y = HudDimPx(10.0f);
        prof.widgets[0].w = HudDimPx(100.0f);
        prof.widgets[0].h = HudDimPx(24.0f);
        prof.widgets[0].style.show_icon = false;
        prof.widgets[0].style.show_bar = true;
        prof.widgets[0].style.bar_mode = modes[m];
        prof.widgets[0].style.fg_color[0] = 0.0f; prof.widgets[0].style.fg_color[1] = 0.9f;
        prof.widgets[0].style.fg_color[2] = 1.0f; prof.widgets[0].style.fg_color[3] = 1.0f;

        HudWidgetInitDefault(&prof.widgets[1], HUD_W_ARMOR);
        CopyId(prof.widgets[1].id, sizeof(prof.widgets[1].id), "armor");
        prof.widgets[1].use_safe_area = false;
        prof.widgets[1].x = HudDimPx(10.0f);
        prof.widgets[1].y = HudDimPx(50.0f);
        prof.widgets[1].w = HudDimPx(100.0f);
        prof.widgets[1].h = HudDimPx(24.0f);
        prof.widgets[1].style.show_icon = false;
        prof.widgets[1].style.show_bar = true;
        prof.widgets[1].style.bar_mode = modes[m];
        prof.widgets[1].style.fg_color[0] = 1.0f; prof.widgets[1].style.fg_color[1] = 0.8f;
        prof.widgets[1].style.fg_color[2] = 0.0f; prof.widgets[1].style.fg_color[3] = 1.0f;

        HudResolveParents(&prof);
        state.ClearDraws();
        HudDrawFrame(&host, &prof, &vp, &telem);

        int hp_fills = 0;
        int ap_fills = 0;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (RgbNear(state.pics[i].color, prof.widgets[0].style.fg_color)) {
                ++hp_fills;
            }
            if (RgbNear(state.pics[i].color, prof.widgets[1].style.fg_color)) {
                ++ap_fills;
            }
        }

        if (modes[m] == HUD_BAR_NONE) {
            EXPECT_EQ(hp_fills, 0);
            EXPECT_EQ(ap_fills, 0);
        } else if (modes[m] == HUD_BAR_SEGMENTED) {
            EXPECT_GE(hp_fills, 2);
            EXPECT_GE(ap_fills, 2);
        } else {
            EXPECT_GE(hp_fills, 1);
            EXPECT_GE(ap_fills, 1);
        }
    }
}

UTEST(hud_widgets, TextShadowAlphaSuppressionAndScaling)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    hud_telemetry_t telem;
    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.show_timer = 1;
    telem.clock_ms = 65000;

    // 1. shadow_color[3] == 0.0f must suppress the shadow pass (only 1 DrawString call)
    hud_profile_t prof;
    HudProfileInitEmpty(&prof);
    prof.num_widgets = 1;
    hud_widget_t &clk = prof.widgets[0];
    HudWidgetInitDefault(&clk, HUD_W_CLOCK);
    CopyId(clk.id, sizeof(clk.id), "clock");
    clk.anchor_h = HUD_ANCHOR_CENTER;
    clk.anchor_v = HUD_ANCHOR_TOP;
    clk.pivot_h = HUD_ANCHOR_CENTER;
    clk.pivot_v = HUD_ANCHOR_TOP;
    clk.w = HudDimHu(54.0f);
    clk.h = HudDimHu(16.0f);
    clk.style.show_label = false;
    clk.style.text_shadow = true;
    clk.style.shadow_color[0] = 0.0f;
    clk.style.shadow_color[1] = 0.0f;
    clk.style.shadow_color[2] = 0.0f;
    clk.style.shadow_color[3] = 0.0f;
    HudResolveParents(&prof);

    state.ClearDraws();
    HudDrawFrame(&host, &prof, &vp, &telem);
    EXPECT_EQ((int)state.texts.size(), 1);

    // 2. shadow_color[3] == 1.0f with dimmed fg[3] = 0.5f via rule -> shadow pass alpha == 0.5f
    clk.style.shadow_color[3] = 1.0f;
    clk.style.num_rules = 1;
    clk.style.rules[0].stat_id = HUD_STAT_HEALTH;
    clk.style.rules[0].op = RULE_GT;
    clk.style.rules[0].threshold = 0.0f;
    clk.style.rules[0].override_fg = true;
    clk.style.rules[0].fg_color[0] = 1.0f;
    clk.style.rules[0].fg_color[1] = 1.0f;
    clk.style.rules[0].fg_color[2] = 1.0f;
    clk.style.rules[0].fg_color[3] = 0.5f;

    state.ClearDraws();
    HudDrawFrame(&host, &prof, &vp, &telem);
    EXPECT_EQ((int)state.texts.size(), 2);
    if (state.texts.size() >= 2) {
        EXPECT_NEAR(state.texts[0].color[3], 0.5f, 1e-4f);
        EXPECT_NEAR(state.texts[1].color[3], 0.5f, 1e-4f);
    }

    // 3. weapon_cross_alpha = 0.1f (fade = 0.4f) with shadow_color[3] == 1.0f -> shadow alpha == 0.4f
    HudProfileInitEmpty(&prof);
    prof.num_widgets = 1;
    hud_widget_t &wc = prof.widgets[0];
    HudWidgetInitDefault(&wc, HUD_W_WEAPON_CROSS);
    CopyId(wc.id, sizeof(wc.id), "weapon_cross");
    wc.anchor_h = HUD_ANCHOR_CENTER;
    wc.anchor_v = HUD_ANCHOR_MIDDLE;
    wc.pivot_h = HUD_ANCHOR_CENTER;
    wc.pivot_v = HUD_ANCHOR_MIDDLE;
    wc.w = HudDimHu(80.0f);
    wc.h = HudDimHu(80.0f);
    wc.style.show_icon = false;
    wc.style.show_value = true;
    wc.style.text_shadow = true;
    wc.style.shadow_color[3] = 1.0f;
    HudResolveParents(&prof);

    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.instagib = false;
    telem.weapon_cross_alpha = 0.1f; // fade = clamp01(0.1f * 4.0f) = 0.4f
    telem.selected_weapon = HUD_WEAP_ROCKETLAUNCHER;
    for (int i = 0; i < HUD_NUM_WEAPONS; ++i) {
        telem.weapons[i].owned = false;
        telem.weapons[i].ammo_strong = 0;
        telem.weapons[i].ammo_weak = 0;
    }
    telem.weapons[HUD_WEAP_ROCKETLAUNCHER].owned = true;
    telem.weapons[HUD_WEAP_ROCKETLAUNCHER].ammo_strong = 15;

    state.ClearDraws();
    HudDrawFrame(&host, &prof, &vp, &telem);
    EXPECT_EQ((int)state.texts.size(), 2);
    if (state.texts.size() >= 2) {
        EXPECT_NEAR(state.texts[0].color[3], 0.4f, 1e-4f);
        EXPECT_NEAR(state.texts[1].color[3], 0.4f, 1e-4f);
    }
}

UTEST(hud_widgets, ScoresTeamFlankingGap)
{
    // Verify default profile scores_team dimensions & flanking gap
    hud_profile_t def_prof;
    HudProfileResetDefault(&def_prof);
    const hud_widget_t *def_st = nullptr;
    for (int i = 0; i < def_prof.num_widgets; ++i) {
        if (def_prof.widgets[i].type == HUD_W_SCORES_TEAM) {
            def_st = &def_prof.widgets[i];
            break;
        }
    }
    EXPECT_TRUE(def_st != nullptr);
    if (def_st) {
        EXPECT_NEAR(def_st->w.value, 180.0f, 1e-4f);
        EXPECT_NEAR(def_st->style.item_spacing, 72.0f, 1e-4f);
    }

    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f); // unit_px = 3.0f, center_x = 960

    hud_profile_t prof;
    HudProfileInitEmpty(&prof);
    prof.num_widgets = 1;
    hud_widget_t &st = prof.widgets[0];
    HudWidgetInitDefault(&st, HUD_W_SCORES_TEAM);
    CopyId(st.id, sizeof(st.id), "scores_team");
    st.anchor_h = HUD_ANCHOR_CENTER;
    st.anchor_v = HUD_ANCHOR_TOP;
    st.pivot_h = HUD_ANCHOR_CENTER;
    st.pivot_v = HUD_ANCHOR_TOP;
    st.x = HudDimHu(0.0f);
    st.y = HudDimHu(2.0f);
    st.w = HudDimHu(180.0f);
    st.h = HudDimHu(16.0f);
    st.style.item_spacing = 72.0f;
    st.style.text_shadow = false;
    st.style.numeric_sprites = false;
    HudResolveParents(&prof);

    hud_telemetry_t telem;
    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.team_based = true;
    telem.team = HUD_TEAM_ALPHA;
    telem.score_alpha = 12;
    telem.score_beta = 7;

    state.ClearDraws();
    HudDrawFrame(&host, &prof, &vp, &telem);
    EXPECT_EQ((int)state.texts.size(), 2);
    if (state.texts.size() == 2) {
        const int center_x = 1920 / 2;
        const int half_gap_px = 36 * 3; // 36hu at 1080p = 108px
        EXPECT_STREQ(state.texts[0].text.c_str(), "12");
        EXPECT_STREQ(state.texts[1].text.c_str(), "7");
        EXPECT_LE(state.texts[0].x, center_x - half_gap_px);
        EXPECT_GE(state.texts[1].x, center_x + half_gap_px);
        EXPECT_GE(state.texts[1].x - state.texts[0].x, 2 * half_gap_px);
    }
}

UTEST(hud_widgets, ClockAndScoresTeamNonOverlap)
{
    hud_profile_t def_prof;
    HudProfileResetDefault(&def_prof);

    // Verify centered widgets default to text_align == 1 (center) in default profile
    for (int i = 0; i < def_prof.num_widgets; ++i) {
        const hud_widget_t &w = def_prof.widgets[i];
        if (w.type == HUD_W_CLOCK || w.type == HUD_W_AMMO_WARNING || w.type == HUD_W_STUNNED) {
            EXPECT_EQ((int)w.style.text_align, 1);
        }
    }

    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    hud_telemetry_t telem;
    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.team_based = true;
    telem.individual_gametype = false;
    telem.team = HUD_TEAM_ALPHA;
    telem.score_alpha = 123;
    telem.score_beta = 78;
    telem.clock_ms = 512000; // "08:32"
    telem.show_timer = 1;
    telem.team_alpha_color[0] = 1.0f; telem.team_alpha_color[1] = 0.2f; telem.team_alpha_color[2] = 0.2f; telem.team_alpha_color[3] = 1.0f;
    telem.team_beta_color[0]  = 0.2f; telem.team_beta_color[1]  = 0.4f; telem.team_beta_color[2]  = 1.0f; telem.team_beta_color[3]  = 1.0f;

    state.ClearDraws();
    HudDrawFrame(&host, &def_prof, &vp, &telem);

    const int center_x = 1920 / 2;
    const int half_gap_px = 36 * 3; // 36hu at 1080p = 108px

    bool found_clock = false;
    bool found_left_score = false;
    bool found_right_score = false;
    int clock_x = -1;
    int left_x = -1;
    int right_x = -1;

    for (std::size_t i = 0; i < state.texts.size(); ++i) {
        const MockTextCall &t = state.texts[i];
        const bool is_main_pass = (t.color[0] + t.color[1] + t.color[2]) > 0.01f;
        if (!is_main_pass || t.y > 120) {
            continue;
        }
        if (t.text == "08:32") {
            found_clock = true;
            clock_x = t.x;
            EXPECT_EQ(t.align, (int)HUD_ALIGN_CENTER_MIDDLE);
            EXPECT_EQ(t.x, center_x);
        } else if (t.text == "123") {
            found_left_score = true;
            left_x = t.x;
            EXPECT_EQ(t.align, (int)HUD_ALIGN_RIGHT_MIDDLE);
            EXPECT_LE(t.x, center_x - half_gap_px);
        } else if (t.text == "78") {
            found_right_score = true;
            right_x = t.x;
            EXPECT_EQ(t.align, (int)HUD_ALIGN_LEFT_MIDDLE);
            EXPECT_GE(t.x, center_x + half_gap_px);
        }
    }

    EXPECT_TRUE(found_clock);
    EXPECT_TRUE(found_left_score);
    EXPECT_TRUE(found_right_score);
    if (found_clock && found_left_score && found_right_score) {
        EXPECT_LT(left_x, clock_x);
        EXPECT_GT(right_x, clock_x);
    }
}

namespace {

void InitSingleWidgetProfile(hud_profile_t *prof, hud_widget_type_t type, const char *id,
                             float x_px, float y_px, float w_px, float h_px)
{
    HudProfileInitEmpty(prof);
    prof->num_widgets = 1;
    hud_widget_t &w = prof->widgets[0];
    HudWidgetInitDefault(&w, type);
    CopyId(w.id, sizeof(w.id), id);
    w.use_safe_area = false;
    w.anchor_h = HUD_ANCHOR_LEFT;
    w.anchor_v = HUD_ANCHOR_TOP;
    w.pivot_h = HUD_ANCHOR_LEFT;
    w.pivot_v = HUD_ANCHOR_TOP;
    w.x = HudDimPx(x_px);
    w.y = HudDimPx(y_px);
    w.w = HudDimPx(w_px);
    w.h = HudDimPx(h_px);
    HudResolveParents(prof);
}

bool HasTextContaining(const MockHostState &state, const char *substr)
{
    for (std::size_t i = 0; i < state.texts.size(); ++i) {
        if (state.texts[i].text.find(substr) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool HasExactText(const MockHostState &state, const char *str)
{
    for (std::size_t i = 0; i < state.texts.size(); ++i) {
        if (state.texts[i].text == str) {
            return true;
        }
    }
    return false;
}

int CountPicShader(const MockHostState &state, const char *shader_name)
{
    int count = 0;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (state.pics[i].shader_name == shader_name) {
            ++count;
        }
    }
    return count;
}

int g_override_info_calls = 0;

bool TestOverrideInfoRenderer(const hud_host_t * /*host*/, hud_widget_t * /*w*/,
                              const hud_viewport_t * /*vp*/, const hud_telemetry_t * /*telem*/)
{
    ++g_override_info_calls;
    return true;
}

} // namespace

// ============================================================================
// Milestone 3a: hud_info_widgets Suite
// ============================================================================

UTEST(hud_info_widgets, ItemTimersRenderingQuantizationAndGating)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    InitSingleWidgetProfile(prof.get(), HUD_W_ITEM_TIMERS, "item_timers", 10.0f, 10.0f, 260.0f, 240.0f);
    hud_widget_t &w = prof->widgets[0];
    w.style.icon_size = 16.0f;
    w.style.item_spacing = 4.0f;
    w.style.show_icon = true;
    w.style.show_label = true;
    w.style.show_value = true;
    w.style.numeric_sprites = false;

    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);

    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());

    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/armor/ra"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/armor/ya"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/health/100"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/powerup/quad"), 1);

    // Verify uniform quantization across all 4 item icons
    std::vector<MockPicCall> icon_pics;
    bool has_alpha_tint = false;
    bool has_beta_tint = false;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        const MockPicCall &p = state.pics[i];
        if (p.shader_name.find("gfx/hud/icons/") == 0) {
            icon_pics.push_back(p);
        } else if (p.shader_name == "*white") {
            if (RgbNear(p.color, telem->team_alpha_color)) {
                has_alpha_tint = true;
            }
            if (RgbNear(p.color, telem->team_beta_color)) {
                has_beta_tint = true;
            }
        }
    }
    EXPECT_EQ((int)icon_pics.size(), 4);
    if (icon_pics.size() == 4) {
        const int step0 = icon_pics[1].y - icon_pics[0].y;
        const int step1 = icon_pics[2].y - icon_pics[1].y;
        const int step2 = icon_pics[3].y - icon_pics[2].y;
        EXPECT_GT(step0, 0);
        EXPECT_EQ(step0, step1);
        EXPECT_EQ(step1, step2);
        EXPECT_EQ(icon_pics[0].h, icon_pics[1].h);
        EXPECT_EQ(icon_pics[1].h, icon_pics[2].h);
        EXPECT_EQ(icon_pics[2].h, icon_pics[3].h);
    }
    EXPECT_TRUE(has_alpha_tint);
    EXPECT_TRUE(has_beta_tint);
    EXPECT_TRUE(HasTextContaining(state, "21"));
    EXPECT_TRUE(HasTextContaining(state, "Red Armor"));
    EXPECT_TRUE(HasTextContaining(state, "45"));
    EXPECT_TRUE(HasTextContaining(state, "Quad"));

    // Gating: show_item_timers == 0
    telem->show_item_timers = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);
    EXPECT_EQ((int)state.texts.size(), 0);

    // Gating: postmatch
    telem->show_item_timers = 1;
    telem->match_state = HUD_MATCH_POSTMATCH;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);
    EXPECT_EQ((int)state.texts.size(), 0);
}

UTEST(hud_info_widgets, ObituariesVoicesAndAwards)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);

    // 1. Obituaries (3 entries + CVar gating)
    InitSingleWidgetProfile(prof.get(), HUD_W_OBITUARIES, "obituaries", 20.0f, 20.0f, 520.0f, 200.0f);
    prof->widgets[0].style.icon_size = 12.0f;
    prof->widgets[0].style.item_spacing = 2.0f;

    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/weapon/rocket"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/weapon/electro"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/weapon/plasma"), 1);
    EXPECT_TRUE(HasTextContaining(state, "AlphaLead"));
    EXPECT_TRUE(HasTextContaining(state, "BetaScout"));
    EXPECT_TRUE(HasTextContaining(state, "AlphaGuard"));

    telem->show_obituaries = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);
    EXPECT_EQ((int)state.texts.size(), 0);

    // 2. Voices (2 entries + enable_voice gating)
    InitSingleWidgetProfile(prof.get(), HUD_W_VOICES, "voices", 20.0f, 20.0f, 320.0f, 160.0f);
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "AlphaLead"));
    EXPECT_TRUE(HasTextContaining(state, "BetaScout"));
    EXPECT_EQ(CountPicShader(state, "gfx/2d/bubblechat"), 2);

    telem->enable_voice = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);
    EXPECT_EQ((int)state.texts.size(), 0);

    // 3. Awards (overshoot + show_awards gating)
    InitSingleWidgetProfile(prof.get(), HUD_W_AWARDS, "awards", 400.0f, 80.0f, 360.0f, 120.0f);
    prof->widgets[0].style.text_align = 0; // start_x = 0 -> target_x = 400
    telem->show_awards = 1;
    telem->awards[0].age_ms = 20; // mid-overshoot
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "Direct Rocket Hit!"));
    EXPECT_TRUE(HasTextContaining(state, "Quad Rampage!"));
    int early_x = -1;
    for (std::size_t i = 0; i < state.texts.size(); ++i) {
        if (state.texts[i].text.find("Direct Rocket Hit!") != std::string::npos) {
            early_x = state.texts[i].x;
            break;
        }
    }

    telem->awards[0].age_ms = 500; // settled (> 200ms duration)
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    int settled_x = -1;
    for (std::size_t i = 0; i < state.texts.size(); ++i) {
        if (state.texts[i].text.find("Direct Rocket Hit!") != std::string::npos) {
            settled_x = state.texts[i].x;
            break;
        }
    }
    EXPECT_NE(early_x, settled_x);

    telem->show_awards = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);
}

UTEST(hud_info_widgets, PointedPlayerTeamInfoAndTeamStatus)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);

    // 1. Pointed player: teammate with health+armor bars vs enemy name-only vs CVar gating
    InitSingleWidgetProfile(prof.get(), HUD_W_POINTED_PLAYER, "pointed_player", 100.0f, 100.0f, 240.0f, 80.0f);
    prof->widgets[0].style.show_bar = true;
    prof->widgets[0].style.bar_mode = HUD_BAR_HORIZONTAL;

    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "TeammateAlpha"));
    EXPECT_GE((int)state.pics.size(), 2); // health + armor bars

    telem->pointed_is_teammate = false;
    telem->pointed_team = HUD_TEAM_BETA;
    CopyId(telem->pointed_name, sizeof(telem->pointed_name), "EnemyBeta");
    telem->pointed_health = 0;
    telem->pointed_armor = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "EnemyBeta"));
    EXPECT_EQ((int)state.pics.size(), 0);

    telem->show_pointed_player = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);

    // 2. Team info: HUD_LAYOUT_TEAMTAB + show_team_locations gating
    InitSingleWidgetProfile(prof.get(), HUD_W_TEAM_INFO, "team_info", 20.0f, 20.0f, 400.0f, 160.0f);
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "AlphaLead"));
    EXPECT_TRUE(HasTextContaining(state, "Red Armor"));
    EXPECT_TRUE(HasTextContaining(state, "AlphaWing"));
    EXPECT_TRUE(HasTextContaining(state, "AlphaGuard"));
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/vsay/needbackup"), 1);

    telem->layouts_flags = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);
    EXPECT_EQ((int)state.pics.size(), 0);

    telem->layouts_flags = HUD_LAYOUT_TEAMTAB;
    telem->show_team_locations = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);

    // 3. Team status: images, progress bars, and messages
    InitSingleWidgetProfile(prof.get(), HUD_W_TEAM_STATUS, "team_status", 100.0f, 40.0f, 400.0f, 80.0f);
    prof->widgets[0].param_int[0] = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/powerup/quad"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/icons/powerup/warshell"), 1);
    EXPECT_GT((int)state.pics.size(), 2); // includes progress bars

    prof->widgets[0].param_int[0] = 3; // messages mode
    CopyId(telem->message_self, sizeof(telem->message_self), "Round 1");
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "Round 1"));
}

UTEST(hud_info_widgets, SpeedKeystateRaceTimersFpsNetChasingHelpDownload)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);

    // Speed
    InitSingleWidgetProfile(prof.get(), HUD_W_SPEED, "speed", 10.0f, 10.0f, 140.0f, 40.0f);
    prof->widgets[0].style.numeric_sprites = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "540"));
    telem->show_speed = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);

    // Keystate (8 key icons + gating)
    InitSingleWidgetProfile(prof.get(), HUD_W_KEYSTATE, "keystate", 10.0f, 10.0f, 160.0f, 200.0f);
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ(CountPicShader(state, "gfx/hud/keys/key_forward"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/keys/key_back"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/keys/key_left"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/keys/key_right"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/keys/act_fire"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/keys/act_jump"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/keys/act_crouch"), 1);
    EXPECT_EQ(CountPicShader(state, "gfx/hud/keys/act_special"), 1);

    float fwd_alpha = 0.0f;
    float back_alpha = 0.0f;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (state.pics[i].shader_name == "gfx/hud/keys/key_forward") fwd_alpha = state.pics[i].color[3];
        if (state.pics[i].shader_name == "gfx/hud/keys/key_back") back_alpha = state.pics[i].color[3];
    }
    EXPECT_GT(fwd_alpha, back_alpha);

    telem->show_pressed_keys = 0;
    telem->demo_tutorial = false;
    telem->tutorial = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);

    telem->demo_tutorial = true;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_GE((int)state.pics.size(), 8);

    // FPS
    InitSingleWidgetProfile(prof.get(), HUD_W_FPS, "fps", 10.0f, 10.0f, 120.0f, 30.0f);
    prof->widgets[0].style.numeric_sprites = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "250"));
    telem->show_fps = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);

    // Net icon (!demo_playing && net_lagging)
    InitSingleWidgetProfile(prof.get(), HUD_W_NET_ICON, "net_icon", 10.0f, 10.0f, 64.0f, 64.0f);
    telem->net_lagging = true;
    telem->demo_playing = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ(CountPicShader(state, "gfx/hud/net"), 1);
    telem->demo_playing = true;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);

    // Help message (!(chat_mode && has_softkeyboard))
    InitSingleWidgetProfile(prof.get(), HUD_W_HELP_MESSAGE, "help_message", 100.0f, 100.0f, 600.0f, 160.0f);
    telem->demo_playing = false;
    telem->chat_mode = 0;
    telem->has_softkeyboard = true;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "Press [SPACE] to dash"));
    telem->chat_mode = 1;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);

    // Download
    InitSingleWidgetProfile(prof.get(), HUD_W_DOWNLOAD, "download", 100.0f, 100.0f, 360.0f, 50.0f);
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "maps/wfdm1.pk3"));
    EXPECT_TRUE(HasTextContaining(state, "67%") || HasTextContaining(state, "68%"));
    EXPECT_GE((int)state.pics.size(), 1);
    telem->download_active = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);
    EXPECT_EQ((int)state.texts.size(), 0);

    // Race timers (MM:SS.d formatting) - reuse telem
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_RACE);
    InitSingleWidgetProfile(prof.get(), HUD_W_RACE_TIMERS, "race_timers", 100.0f, 100.0f, 500.0f, 80.0f);
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "00:24.8"));
    EXPECT_TRUE(HasTextContaining(state, "00:24.1"));
    EXPECT_TRUE(HasTextContaining(state, "00:23.5"));

    // Chasing (is_chasing && !demo_tutorial) - reuse telem
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_SPEC);
    InitSingleWidgetProfile(prof.get(), HUD_W_CHASING, "chasing", 10.0f, 10.0f, 260.0f, 40.0f);
    telem->demo_tutorial = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasTextContaining(state, "PlayerOne"));
    telem->demo_tutorial = true;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);
}

// ============================================================================
// Milestone 3a: hud_strafe Suite
// ============================================================================

UTEST(hud_strafe, GatingAccelThresholdsAndVelocityBarPlacement)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    InitSingleWidgetProfile(prof.get(), HUD_W_STRAFE, "strafe", 100.0f, 100.0f, 200.0f, 40.0f);
    const int center_x = 100 + 200 / 2;

    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_RACE);
    telem->show_strafe = 1;
    telem->race = true;
    telem->warmup = false;
    telem->pmove_type = HUD_PM_NORMAL;

    // 1. Gating checks
    telem->show_strafe = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size() + state.poly_calls, 0);

    telem->show_strafe = 1;
    telem->race = false;
    telem->warmup = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size() + state.poly_calls, 0);

    telem->warmup = true;
    telem->pmove_type = HUD_PM_SPECTATOR;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size() + state.poly_calls, 0);

    // 2. Accel color thresholds (velocity bar kept white-free by diff=0 -> green alpha=1.0, accel has alpha ~0.5/0.6)
    telem->pmove_type = HUD_PM_NORMAL;
    telem->strafe_diff_angle = 0.0f;

    const float kGreenAccel[4] = { 0.0f, 1.0f, 0.0f, 0.6f };
    const float kRedAccel[4]   = { 1.0f, 0.0f, 0.0f, 0.6f };
    const float kWhiteAccel[4] = { 1.0f, 1.0f, 1.0f, 0.5f };

    telem->accel = 2.0f; // > 0.8 -> green
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    bool found_green_accel = false;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (ColorNear(state.pics[i].color, kGreenAccel, 0.05f)) {
            found_green_accel = true;
        }
    }
    EXPECT_TRUE(found_green_accel);

    telem->accel = -6000.0f; // < -5000 -> red
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    bool found_red_accel = false;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (ColorNear(state.pics[i].color, kRedAccel, 0.05f)) {
            found_red_accel = true;
        }
    }
    EXPECT_TRUE(found_red_accel);

    telem->accel = 0.2f; // neutral -> white
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    bool found_white_accel = false;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (ColorNear(state.pics[i].color, kWhiteAccel, 0.05f)) {
            found_white_accel = true;
        }
    }
    EXPECT_TRUE(found_white_accel);

    // 3. Forward (+/-90) and backward (>90 / <= -90) velocity bar placement
    // Use accel = 0.2f (white accel) so only the velocity bar is pure green/red (alpha == 1.0).
    telem->accel = 0.2f;
    const float kGreenBar[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    const float kRedBar[4]   = { 1.0f, 0.0f, 0.0f, 1.0f };

    struct StrafeBarCase {
        float diff_angle;
        bool expect_green;
        bool expect_right_of_center;
    };
    const StrafeBarCase bar_cases[] = {
        {   45.0f, true,  true  },
        {  -45.0f, true,  false },
        {  135.0f, false, true  }, // -(135 - 180)/90 = +0.5 -> right of center, red
        { -135.0f, false, false }, // -(-135 + 180)/90 = -0.5 -> left of center, red
    };

    for (std::size_t c = 0; c < sizeof(bar_cases) / sizeof(bar_cases[0]); ++c) {
        telem->strafe_diff_angle = bar_cases[c].diff_angle;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());

        const MockPicCall *bar_pic = nullptr;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            const float *target_col = bar_cases[c].expect_green ? kGreenBar : kRedBar;
            if (ColorNear(state.pics[i].color, target_col, 0.05f)) {
                bar_pic = &state.pics[i];
                break;
            }
        }
        EXPECT_TRUE(bar_pic != nullptr);
        if (bar_pic) {
            const int bar_center_x = bar_pic->x + bar_pic->w / 2;
            EXPECT_GE(bar_pic->x, 100);
            EXPECT_LE(bar_pic->x + bar_pic->w, 300);
            if (bar_cases[c].expect_right_of_center) {
                EXPECT_GT(bar_center_x, center_x);
            } else {
                EXPECT_LT(bar_center_x, center_x);
            }
        }
    }
}

// ============================================================================
// Milestone 3a: hud_native_widgets Suite
// ============================================================================

UTEST(hud_native_widgets, NativeHookVsCleanMockPlaceholdersAndOverride)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);
    telem->chat_mode = 1;

    const hud_widget_type_t native_types[] = {
        HUD_W_MINIMAP,
        HUD_W_DAMAGE_NUMBERS,
        HUD_W_TEAMMATES,
        HUD_W_CHAT,
    };

    for (std::size_t i = 0; i < sizeof(native_types) / sizeof(native_types[0]); ++i) {
        InitSingleWidgetProfile(prof.get(), native_types[i], "native_w", 40.0f, 50.0f, 220.0f, 180.0f);

        // 1. With DrawNativeWidget != nullptr -> callback invoked with matching rect
        host.DrawNativeWidget = MockDrawNativeWidget;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_EQ((int)state.native_calls.size(), 1);
        if (state.native_calls.size() == 1) {
            EXPECT_EQ(state.native_calls[0].type, native_types[i]);
            EXPECT_EQ(state.native_calls[0].rect.x, 40);
            EXPECT_EQ(state.native_calls[0].rect.y, 50);
            EXPECT_EQ(state.native_calls[0].rect.w, 220);
            EXPECT_EQ(state.native_calls[0].rect.h, 180);
        }

        // 2. With DrawNativeWidget == nullptr -> clean mock placeholders inside resolved rect
        host.DrawNativeWidget = nullptr;
        HudResetScissorStack();
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_EQ((int)state.native_calls.size(), 0);
        EXPECT_GT((int)state.pics.size() + (int)state.texts.size() + state.poly_calls, 0);
        EXPECT_EQ(HudGetScissorStackDepth(), 0);

        for (std::size_t p = 0; p < state.pics.size(); ++p) {
            EXPECT_GE(state.pics[p].x, 40);
            EXPECT_GE(state.pics[p].y, 50);
            EXPECT_LE(state.pics[p].x + state.pics[p].w, 40 + 220);
            EXPECT_LE(state.pics[p].y + state.pics[p].h, 50 + 180);
        }
    }

    // Verify CVar gating on native widgets
    host.DrawNativeWidget = MockDrawNativeWidget;
    InitSingleWidgetProfile(prof.get(), HUD_W_MINIMAP, "minimap", 10.0f, 10.0f, 120.0f, 120.0f);
    telem->show_minimap = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.native_calls.size(), 0);

    // 3. HudSetInfoWidgetRenderer override & nullptr restore
    host.DrawNativeWidget = nullptr;
    InitSingleWidgetProfile(prof.get(), HUD_W_FPS, "fps", 10.0f, 10.0f, 100.0f, 30.0f);
    prof->widgets[0].style.numeric_sprites = false;

    g_override_info_calls = 0;
    HudSetInfoWidgetRenderer(TestOverrideInfoRenderer);
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ(g_override_info_calls, 1);
    EXPECT_EQ((int)state.texts.size(), 0);

    HudSetInfoWidgetRenderer(nullptr);
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ(g_override_info_calls, 1);
    EXPECT_TRUE(HasTextContaining(state, "250"));
}

// ============================================================================
// Milestone 3a: hud_custom_widgets Suite
// ============================================================================

UTEST(hud_custom_widgets, CustomBoxBarTextAndIcon)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);

    // 1. HUD_W_CUSTOM_BOX: chrome + team_color + optional label
    InitSingleWidgetProfile(prof.get(), HUD_W_CUSTOM_BOX, "cbox", 10.0f, 10.0f, 150.0f, 40.0f);
    prof->widgets[0].style.bg_color[0] = 0.1f;
    prof->widgets[0].style.bg_color[1] = 0.1f;
    prof->widgets[0].style.bg_color[2] = 0.1f;
    prof->widgets[0].style.bg_color[3] = 0.8f;
    prof->widgets[0].style.use_team_color = true;
    prof->widgets[0].style.show_label = true;
    CopyId(prof->widgets[0].param_str, sizeof(prof->widgets[0].param_str), "CustomLabel");

    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_GE((int)state.pics.size(), 1);
    EXPECT_TRUE(HasExactText(state, "CustomLabel"));
    bool found_team_tinted_label = false;
    for (std::size_t i = 0; i < state.texts.size(); ++i) {
        if (state.texts[i].text == "CustomLabel" && RgbNear(state.texts[i].color, telem->team_alpha_color)) {
            found_team_tinted_label = true;
        }
    }
    EXPECT_TRUE(found_team_tinted_label);

    prof->widgets[0].style.show_label = false;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.texts.size(), 0);

    // 2. HUD_W_CUSTOM_BAR: HUD_BAR_NONE defaults to horizontal, stat bindings, max override, <=0 guard
    InitSingleWidgetProfile(prof.get(), HUD_W_CUSTOM_BAR, "cbar", 10.0f, 10.0f, 200.0f, 20.0f);
    prof->widgets[0].style.bar_mode = HUD_BAR_NONE;
    prof->widgets[0].style.fg_color[0] = 0.2f;
    prof->widgets[0].style.fg_color[1] = 0.9f;
    prof->widgets[0].style.fg_color[2] = 0.3f;
    prof->widgets[0].style.fg_color[3] = 1.0f;
    prof->widgets[0].param_int[0] = HUD_STAT_HEALTH;
    prof->widgets[0].param_float[0] = 100.0f;
    telem->health = 50;

    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    int bar_fill_w = -1;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (RgbNear(state.pics[i].color, prof->widgets[0].style.fg_color)) {
            bar_fill_w = state.pics[i].w;
        }
    }
    EXPECT_EQ(bar_fill_w, 100); // 50/100 of 200px wide horizontal bar

    // HUD_STAT_AMMO uses telem->ammo_max when param_float[0] <= 0
    prof->widgets[0].param_int[0] = HUD_STAT_AMMO;
    prof->widgets[0].param_float[0] = 0.0f;
    telem->ammo = 5;
    telem->ammo_max = 20;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    bar_fill_w = -1;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (RgbNear(state.pics[i].color, prof->widgets[0].style.fg_color)) {
            bar_fill_w = state.pics[i].w;
        }
    }
    EXPECT_EQ(bar_fill_w, 50); // 5/20 of 200px

    // Static param_float[1] with max override
    prof->widgets[0].param_int[0] = HUD_STAT_NONE;
    prof->widgets[0].param_float[1] = 30.0f;
    prof->widgets[0].param_float[0] = 60.0f;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    bar_fill_w = -1;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (RgbNear(state.pics[i].color, prof->widgets[0].style.fg_color)) {
            bar_fill_w = state.pics[i].w;
        }
    }
    EXPECT_EQ(bar_fill_w, 100); // 30/60 of 200px

    // Zero/negative max guard
    prof->widgets[0].param_int[0] = HUD_STAT_AMMO;
    prof->widgets[0].param_float[0] = 0.0f;
    telem->ammo_max = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        EXPECT_FALSE(RgbNear(state.pics[i].color, prof->widgets[0].style.fg_color));
    }

    // 3. HUD_W_CUSTOM_TEXT: {val} substitution and literal "%s%n" format-string safety
    InitSingleWidgetProfile(prof.get(), HUD_W_CUSTOM_TEXT, "ctxt", 10.0f, 10.0f, 240.0f, 30.0f);
    prof->widgets[0].param_int[0] = HUD_STAT_HEALTH;
    telem->health = 125;
    CopyId(prof->widgets[0].param_str, sizeof(prof->widgets[0].param_str), "HP: {val}!");
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasExactText(state, "HP: 125!"));

    prof->widgets[0].param_int[0] = HUD_STAT_NONE;
    CopyId(prof->widgets[0].param_str, sizeof(prof->widgets[0].param_str), "%s%n%x");
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasExactText(state, "%s%n%x"));

    prof->widgets[0].param_int[0] = HUD_STAT_HEALTH;
    CopyId(prof->widgets[0].param_str, sizeof(prof->widgets[0].param_str), "%s {val} %n");
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_TRUE(HasExactText(state, "%s 125 %n"));

    // 4. HUD_W_CUSTOM_ICON: DrawStretchPic vs DrawRotatedStretchPic + tinting
    InitSingleWidgetProfile(prof.get(), HUD_W_CUSTOM_ICON, "cicon", 10.0f, 10.0f, 64.0f, 64.0f);
    CopyId(prof->widgets[0].param_str, sizeof(prof->widgets[0].param_str), "gfx/hud/icons/armor/ra");
    prof->widgets[0].param_float[0] = 0.0f;
    prof->widgets[0].style.use_team_color = true;

    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 1);
    if (state.pics.size() == 1) {
        EXPECT_STREQ(state.pics[0].shader_name.c_str(), "gfx/hud/icons/armor/ra");
        EXPECT_FALSE(state.pics[0].rotated);
        EXPECT_TRUE(RgbNear(state.pics[0].color, telem->team_alpha_color));
    }

    prof->widgets[0].param_float[0] = 45.0f;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, telem.get());
    EXPECT_EQ((int)state.pics.size(), 1);
    if (state.pics.size() == 1) {
        EXPECT_STREQ(state.pics[0].shader_name.c_str(), "gfx/hud/icons/armor/ra");
        EXPECT_TRUE(state.pics[0].rotated);
        EXPECT_NEAR(state.pics[0].angle, 45.0f, 1e-4f);
    }
}

// ============================================================================
// Milestone 3a: Challenger Regression Tests (default.hud, Stress, Bounds)
// ============================================================================

namespace {

bool ReadRepoFileIfPresent(const char *rel_path, std::string *out_contents)
{
    const char *prefixes[] = { "", "../", "../../", "../../../" };
    for (std::size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        std::string full = std::string(prefixes[i]) + rel_path;
        std::FILE *fp = std::fopen(full.c_str(), "rb");
        if (!fp) {
            continue;
        }
        std::fseek(fp, 0, SEEK_END);
        const long sz = std::ftell(fp);
        std::fseek(fp, 0, SEEK_SET);
        if (sz > 0) {
            out_contents->resize(static_cast<std::size_t>(sz));
            const std::size_t rd = std::fread(&(*out_contents)[0], 1, static_cast<std::size_t>(sz), fp);
            out_contents->resize(rd);
        } else {
            out_contents->clear();
        }
        std::fclose(fp);
        return !out_contents->empty();
    }
    return false;
}

bool DimEqual(hud_dim_t a, hud_dim_t b)
{
    return a.unit == b.unit && std::fabs(a.value - b.value) <= 1e-4f;
}

} // namespace

UTEST(hud_info_widgets, DefaultProfileMilestone3aParityAndRoundTrip)
{
    std::unique_ptr<hud_profile_t> def_prof(new hud_profile_t);
    HudProfileResetDefault(def_prof.get());
    EXPECT_EQ(def_prof->num_widgets, 37);

    // Verify round-trip of HudProfileResetDefault
    std::size_t req_len = 0;
    EXPECT_FALSE(HudFormatProfile(def_prof.get(), nullptr, 0, &req_len));
    std::vector<char> fmt_buf(req_len + 1, '\0');
    EXPECT_TRUE(HudFormatProfile(def_prof.get(), &fmt_buf[0], fmt_buf.size(), &req_len));

    std::unique_ptr<hud_profile_t> rt_def(new hud_profile_t);
    LogCapture rt_logs;
    EXPECT_TRUE(HudParseProfile(&fmt_buf[0], req_len, rt_def.get(), CaptureLogFn, &rt_logs));
    EXPECT_EQ((int)rt_logs.messages.size(), 0);
    EXPECT_EQ(rt_def->num_widgets, def_prof->num_widgets);

    // Verify actual assets/data0_21/huds/default.hud if reachable from test working dir
    std::string file_buf;
    if (ReadRepoFileIfPresent("assets/data0_21/huds/default.hud", &file_buf)) {
        std::unique_ptr<hud_profile_t> parsed(new hud_profile_t);
        LogCapture parse_logs;
        EXPECT_TRUE(HudParseProfile(file_buf.data(), file_buf.size(), parsed.get(), CaptureLogFn, &parse_logs));
        EXPECT_EQ((int)parse_logs.messages.size(), 0);
        EXPECT_EQ(parsed->num_widgets, def_prof->num_widgets);

        // Round-trip parsed default.hud
        std::size_t p_len = 0;
        EXPECT_FALSE(HudFormatProfile(parsed.get(), nullptr, 0, &p_len));
        std::vector<char> p_buf(p_len + 1, '\0');
        EXPECT_TRUE(HudFormatProfile(parsed.get(), &p_buf[0], p_buf.size(), &p_len));

        std::unique_ptr<hud_profile_t> rt_parsed(new hud_profile_t);
        LogCapture rt_p_logs;
        EXPECT_TRUE(HudParseProfile(&p_buf[0], p_len, rt_parsed.get(), CaptureLogFn, &rt_p_logs));
        EXPECT_EQ((int)rt_p_logs.messages.size(), 0);
        EXPECT_EQ(rt_parsed->num_widgets, parsed->num_widgets);

        // Verify all 20 Milestone 3a widgets match HudProfileResetDefault exactly
        for (int i = 14; i < parsed->num_widgets && i < def_prof->num_widgets; ++i) {
            const hud_widget_t &a = parsed->widgets[i];
            const hud_widget_t &b = def_prof->widgets[i];
            EXPECT_STREQ(a.id, b.id);
            EXPECT_EQ(a.type, b.type);
            EXPECT_EQ(a.z_order, b.z_order);
            EXPECT_EQ(a.use_safe_area, b.use_safe_area);
            EXPECT_EQ(a.anchor_h, b.anchor_h);
            EXPECT_EQ(a.anchor_v, b.anchor_v);
            EXPECT_EQ(a.pivot_h, b.pivot_h);
            EXPECT_EQ(a.pivot_v, b.pivot_v);
            EXPECT_TRUE(DimEqual(a.x, b.x));
            EXPECT_TRUE(DimEqual(a.y, b.y));
            EXPECT_TRUE(DimEqual(a.w, b.w));
            EXPECT_TRUE(DimEqual(a.h, b.h));
            EXPECT_EQ(a.vis_viewer_any, b.vis_viewer_any);
            EXPECT_EQ(a.vis_gametype_any, b.vis_gametype_any);
            EXPECT_EQ(a.vis_state_all, b.vis_state_all);
            EXPECT_EQ(a.vis_forbid, b.vis_forbid);
            EXPECT_EQ(a.param_int[0], b.param_int[0]);
            EXPECT_EQ(a.param_int[1], b.param_int[1]);
            EXPECT_STREQ(a.param_str, b.param_str);
        }
    }
}

UTEST(hud_info_widgets, ResolutionAndPresetStressMatrix)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    HudProfileResetDefault(prof.get());

    const int res[][2] = {
        { 800, 600 },
        { 1366, 768 },
        { 1920, 1080 },
        { 3440, 1440 },
    };
    const float scales[] = { 0.75f, 1.0f, 1.25f };
    const hud_mock_preset_t presets[] = {
        HUD_MOCK_PLAYING, HUD_MOCK_SPEC, HUD_MOCK_RACE, HUD_MOCK_INSTAGIB, HUD_MOCK_LOW_HP,
        HUD_MOCK_FFA, HUD_MOCK_DUEL, HUD_MOCK_CA, HUD_MOCK_TUTORIAL, HUD_MOCK_FREE_SPEC
    };

    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    for (std::size_t r = 0; r < sizeof(res) / sizeof(res[0]); ++r) {
        for (std::size_t s = 0; s < sizeof(scales) / sizeof(scales[0]); ++s) {
            const hud_viewport_t vp = HudComputeViewport(res[r][0], res[r][1], scales[s]);
            for (std::size_t p = 0; p < sizeof(presets) / sizeof(presets[0]); ++p) {
                HudTelemetryMakeMock(telem.get(), presets[p], 12345);
                state.cur_scissor.x = 0;
                state.cur_scissor.y = 0;
                state.cur_scissor.w = res[r][0];
                state.cur_scissor.h = res[r][1];
                HudResetScissorStack();
                state.ClearDraws();

                HudDrawFrame(&host, prof.get(), &vp, telem.get());

                EXPECT_EQ(HudGetScissorStackDepth(), 0);
                for (int i = 0; i < prof->num_widgets; ++i) {
                    EXPECT_GE(prof->widgets[i].resolved_w, 0);
                    EXPECT_GE(prof->widgets[i].resolved_h, 0);
                }
                for (std::size_t k = 0; k < state.pics.size(); ++k) {
                    EXPECT_GE(state.pics[k].w, 0);
                    EXPECT_GE(state.pics[k].h, 0);
                    EXPECT_TRUE(std::isfinite(state.pics[k].color[0]));
                    EXPECT_TRUE(std::isfinite(state.pics[k].color[3]));
                }
            }
        }
    }
}

UTEST(hud_info_widgets, AdversarialBoundsAndZeroRects)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);
    const float nan_v = std::numeric_limits<float>::quiet_NaN();
    const float inf_v = std::numeric_limits<float>::infinity();

    std::unique_ptr<hud_telemetry_t> base(new hud_telemetry_t);
    HudTelemetryMakeMock(base.get(), HUD_MOCK_PLAYING, 12345);

    auto run_info = [&](hud_widget_type_t type, int w_px, int h_px, const hud_telemetry_t &t,
                        int p0 = 0, float pf0 = 0.0f, float pf1 = 0.0f, const char *pstr = "") {
        hud_widget_t w;
        HudWidgetInitDefault(&w, type);
        CopyId(w.id, sizeof(w.id), "adv");
        w.resolved_x = 100;
        w.resolved_y = 100;
        w.resolved_w = w_px;
        w.resolved_h = h_px;
        w.resolved_visible = true;
        w.param_int[0] = p0;
        w.param_float[0] = pf0;
        w.param_float[1] = pf1;
        CopyId(w.param_str, sizeof(w.param_str), pstr);

        state.cur_scissor.x = 0;
        state.cur_scissor.y = 0;
        state.cur_scissor.w = 1920;
        state.cur_scissor.h = 1080;
        HudResetScissorStack();
        state.ClearDraws();

        EXPECT_TRUE(HudDrawInfoWidget(&host, &w, &vp, &t));
        EXPECT_EQ(HudGetScissorStackDepth(), 0);
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            EXPECT_GE(state.pics[i].w, 0);
            EXPECT_GE(state.pics[i].h, 0);
            EXPECT_TRUE(std::isfinite(state.pics[i].color[3]));
        }
    };

    // Extreme counts & negative counts
    {
        hud_telemetry_t t = *base;
        t.num_item_timers = 999;
        run_info(HUD_W_ITEM_TIMERS, 200, 200, t);
        t.num_obituaries = -5;
        run_info(HUD_W_OBITUARIES, 200, 200, t);
        t.num_voices = 999;
        run_info(HUD_W_VOICES, 200, 200, t);
        t.num_awards = 999;
        run_info(HUD_W_AWARDS, 200, 200, t);
        t.num_team_info = 999;
        run_info(HUD_W_TEAM_INFO, 200, 200, t);
    }

    // Strafe boundary angles (+/-180, +/-90, NaN, +/-Inf)
    {
        const float diffs[] = { 180.0f, -180.0f, 90.0f, -90.0f, nan_v, inf_v, -inf_v };
        for (std::size_t i = 0; i < sizeof(diffs) / sizeof(diffs[0]); ++i) {
            hud_telemetry_t t = *base;
            t.race = true;
            t.show_strafe = 1;
            t.pmove_type = HUD_PM_NORMAL;
            t.accel = 0.2f;
            t.strafe_opt_angle = -10.0f;
            t.strafe_diff_angle = diffs[i];
            run_info(HUD_W_STRAFE, 200, 40, t);

            // Regression check: non-finite strafe_diff_angle must not fall into backward red branch at inner.x
            if (!std::isfinite(diffs[i])) {
                const float kRedBar[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
                bool drew_red_at_left_edge = false;
                for (std::size_t p = 0; p < state.pics.size(); ++p) {
                    if (ColorNear(state.pics[p].color, kRedBar, 0.05f) && state.pics[p].x == 100) {
                        drew_red_at_left_edge = true;
                    }
                }
                EXPECT_FALSE(drew_red_at_left_edge);
            }
        }

        hud_telemetry_t t_nan_opt = *base;
        t_nan_opt.race = true;
        t_nan_opt.show_strafe = 1;
        t_nan_opt.pmove_type = HUD_PM_NORMAL;
        t_nan_opt.strafe_opt_angle = nan_v;
        run_info(HUD_W_STRAFE, 200, 40, t_nan_opt);
    }

    // Download percent extremes (-50, 999, NaN)
    {
        const float pcts[] = { -50.0f, 999.0f, nan_v };
        for (std::size_t i = 0; i < sizeof(pcts) / sizeof(pcts[0]); ++i) {
            hud_telemetry_t t = *base;
            t.download_active = true;
            t.download_percent = pcts[i];
            run_info(HUD_W_DOWNLOAD, 200, 30, t);
        }
    }

    // Custom bar out-of-range param_int[0]=999, custom text "{val}{val}" & 127-char param_str
    run_info(HUD_W_CUSTOM_BAR, 200, 20, *base, 999, 100.0f, 50.0f);
    run_info(HUD_W_CUSTOM_TEXT, 200, 30, *base, HUD_STAT_HEALTH, 0.0f, 0.0f, "{val}{val}");
    EXPECT_TRUE(HasExactText(state, "125{val}"));
    std::string str127(127, 'A');
    run_info(HUD_W_CUSTOM_TEXT, 200, 30, *base, HUD_STAT_HEALTH, 0.0f, 0.0f, str127.c_str());
    EXPECT_TRUE(HasExactText(state, str127.c_str()));

    // 0x0 widget rects across all 24 Milestone 3a widget types must emit zero draws
    {
        hud_telemetry_t t = *base;
        t.race = true;
        t.is_chasing = true;
        CopyId(t.chasing_name, sizeof(t.chasing_name), "Spec");
        const hud_widget_type_t m3a_types[] = {
            HUD_W_ITEM_TIMERS, HUD_W_OBITUARIES, HUD_W_VOICES, HUD_W_CHAT,
            HUD_W_AWARDS, HUD_W_POINTED_PLAYER, HUD_W_TEAM_INFO, HUD_W_TEAM_STATUS,
            HUD_W_SPEED, HUD_W_STRAFE, HUD_W_KEYSTATE, HUD_W_RACE_TIMERS,
            HUD_W_FPS, HUD_W_NET_ICON, HUD_W_CHASING, HUD_W_HELP_MESSAGE,
            HUD_W_DOWNLOAD, HUD_W_MINIMAP, HUD_W_DAMAGE_NUMBERS, HUD_W_TEAMMATES,
            HUD_W_CUSTOM_BOX, HUD_W_CUSTOM_BAR, HUD_W_CUSTOM_TEXT, HUD_W_CUSTOM_ICON
        };
        for (std::size_t i = 0; i < sizeof(m3a_types) / sizeof(m3a_types[0]); ++i) {
            run_info(m3a_types[i], 0, 0, t, HUD_STAT_HEALTH, 100.0f, 50.0f, "gfx/hud/icons/armor/ra");
            EXPECT_EQ((int)state.pics.size(), 0);
            EXPECT_EQ((int)state.texts.size(), 0);
            EXPECT_EQ(state.poly_calls, 0);
        }
    }
}

// ============================================================================
// Milestone 3b: Shipped HUD Profiles Validation Suite
// ============================================================================

UTEST(hud_shipped_profiles, NativeProfilesParseResolveRoundTripAndRender)
{
    struct ShippedNativeCase {
        const char *path;
        bool check_adem_clock_rules;
    };
    const ShippedNativeCase cases[] = {
        { "assets/data0_21/huds/default.hud", false },
        { "assets/data0_21/huds/spec.hud",    false },
        { "assets/data0_21/huds/adem.hud",    true  },
        { "assets/data0_21/huds/classic.hud", false },
        { "assets/data0_21/huds/36.hud",      true  },
    };

    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);
    const hud_mock_preset_t presets[] = { HUD_MOCK_PLAYING, HUD_MOCK_SPEC };

    for (std::size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c) {
        std::string file_buf;
        ASSERT_TRUE(ReadRepoFileIfPresent(cases[c].path, &file_buf));
        ASSERT_GT(file_buf.size(), (std::size_t)0);

        EXPECT_TRUE(HudIsNativeFormat(file_buf.data(), file_buf.size()));

        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        LogCapture parse_logs;
        EXPECT_TRUE(HudParseProfile(file_buf.data(), file_buf.size(), prof.get(), CaptureLogFn, &parse_logs));
        EXPECT_EQ((int)parse_logs.messages.size(), 0);
        EXPECT_GT(prof->num_widgets, 0);
        EXPECT_LE(prof->num_widgets, HUD_MAX_WIDGETS);

        // Acyclic parent graph & complete permutations for eval_order and draw_order
        LogCapture parent_logs;
        HudResolveParents(prof.get(), CaptureLogFn, &parent_logs);
        EXPECT_EQ((int)parent_logs.messages.size(), 0);

        std::vector<int> eval_seen(static_cast<std::size_t>(prof->num_widgets), 0);
        std::vector<int> draw_seen(static_cast<std::size_t>(prof->num_widgets), 0);
        for (int i = 0; i < prof->num_widgets; ++i) {
            const int eval_idx = prof->eval_order[i];
            const int draw_idx = prof->draw_order[i];
            EXPECT_GE(eval_idx, 0);
            EXPECT_LT(eval_idx, prof->num_widgets);
            if (eval_idx >= 0 && eval_idx < prof->num_widgets) {
                ++eval_seen[static_cast<std::size_t>(eval_idx)];
            }
            EXPECT_GE(draw_idx, 0);
            EXPECT_LT(draw_idx, prof->num_widgets);
            if (draw_idx >= 0 && draw_idx < prof->num_widgets) {
                ++draw_seen[static_cast<std::size_t>(draw_idx)];
            }

            const hud_widget_t &w = prof->widgets[i];
            EXPECT_TRUE(w.parent_index == -1 || (w.parent_index >= 0 && w.parent_index < prof->num_widgets));
            int cur = w.parent_index;
            int steps = 0;
            while (cur != -1 && steps < prof->num_widgets) {
                EXPECT_GE(cur, 0);
                EXPECT_LT(cur, prof->num_widgets);
                cur = (cur >= 0 && cur < prof->num_widgets) ? prof->widgets[cur].parent_index : -1;
                ++steps;
            }
            EXPECT_EQ(cur, -1);
            EXPECT_LT(steps, prof->num_widgets);

            // Validate rules on every widget
            EXPECT_LE((int)w.style.num_rules, HUD_MAX_RULES);
            for (std::uint8_t r = 0; r < w.style.num_rules; ++r) {
                const hud_color_rule_t &rule = w.style.rules[r];
                EXPECT_GT((int)rule.stat_id, (int)HUD_STAT_NONE);
                EXPECT_LT((int)rule.stat_id, (int)HUD_STAT_COUNT);
                EXPECT_LE((int)rule.op, (int)RULE_NE);
                EXPECT_TRUE(std::isfinite(rule.threshold));
            }
        }
        for (int i = 0; i < prof->num_widgets; ++i) {
            EXPECT_EQ(eval_seen[static_cast<std::size_t>(i)], 1);
            EXPECT_EQ(draw_seen[static_cast<std::size_t>(i)], 1);
        }

        // Specifically verify adem.hud clock has all 8 symbolic pickup_item rules
        if (cases[c].check_adem_clock_rules) {
            const hud_widget_t *clock_w = nullptr;
            for (int i = 0; i < prof->num_widgets; ++i) {
                if (prof->widgets[i].type == HUD_W_CLOCK) {
                    clock_w = &prof->widgets[i];
                    break;
                }
            }
            ASSERT_TRUE(clock_w != nullptr);
            const hud_item_tag_t expected_items[] = {
                HUD_ITEM_ARMOR_RA,
                HUD_ITEM_ARMOR_YA,
                HUD_ITEM_ARMOR_GA,
                HUD_ITEM_HEALTH_MEGA,
                HUD_ITEM_HEALTH_ULTRA,
                HUD_ITEM_POWERUP_QUAD,
                HUD_ITEM_POWERUP_SHELL,
                HUD_ITEM_POWERUP_REGEN,
            };
            for (std::size_t k = 0; k < sizeof(expected_items) / sizeof(expected_items[0]); ++k) {
                bool found_item_rule = false;
                for (std::uint8_t r = 0; r < clock_w->style.num_rules; ++r) {
                    const hud_color_rule_t &rule = clock_w->style.rules[r];
                    if (rule.stat_id == HUD_STAT_PICKUP_ITEM &&
                        rule.op == RULE_EQ &&
                        std::fabs(rule.threshold - static_cast<float>(expected_items[k])) < 1e-4f) {
                        found_item_rule = true;
                        break;
                    }
                }
                EXPECT_TRUE(found_item_rule);
            }
        }

        // Round-trip: format -> re-parse -> verify parity -> re-format -> assert exact idempotence
        std::size_t len1 = 0;
        EXPECT_FALSE(HudFormatProfile(prof.get(), nullptr, 0, &len1));
        ASSERT_GT(len1, (std::size_t)0);
        std::vector<char> fmt1_buf(len1 + 1, '\0');
        EXPECT_TRUE(HudFormatProfile(prof.get(), &fmt1_buf[0], fmt1_buf.size(), &len1));
        const std::string fmt1(&fmt1_buf[0], len1);

        std::unique_ptr<hud_profile_t> rt_prof(new hud_profile_t);
        LogCapture rt_logs;
        EXPECT_TRUE(HudParseProfile(fmt1.data(), fmt1.size(), rt_prof.get(), CaptureLogFn, &rt_logs));
        EXPECT_EQ((int)rt_logs.messages.size(), 0);
        EXPECT_EQ(rt_prof->num_widgets, prof->num_widgets);

        if (rt_prof->num_widgets == prof->num_widgets) {
            for (int i = 0; i < prof->num_widgets; ++i) {
                const hud_widget_t &a = prof->widgets[i];
                const hud_widget_t &b = rt_prof->widgets[i];
                EXPECT_STREQ(a.id, b.id);
                EXPECT_EQ(a.type, b.type);
                EXPECT_STREQ(a.parent_id, b.parent_id);
                EXPECT_EQ(a.vis_viewer_any, b.vis_viewer_any);
                EXPECT_EQ(a.vis_gametype_any, b.vis_gametype_any);
                EXPECT_EQ(a.vis_state_all, b.vis_state_all);
                EXPECT_EQ(a.vis_forbid, b.vis_forbid);
                EXPECT_EQ(a.anchor_h, b.anchor_h);
                EXPECT_EQ(a.anchor_v, b.anchor_v);
                EXPECT_EQ(a.pivot_h, b.pivot_h);
                EXPECT_EQ(a.pivot_v, b.pivot_v);
                EXPECT_TRUE(DimEqual(a.x, b.x));
                EXPECT_TRUE(DimEqual(a.y, b.y));
                EXPECT_TRUE(DimEqual(a.w, b.w));
                EXPECT_TRUE(DimEqual(a.h, b.h));
                EXPECT_EQ(a.style.num_rules, b.style.num_rules);
                if (a.style.num_rules == b.style.num_rules) {
                    for (std::uint8_t r = 0; r < a.style.num_rules; ++r) {
                        const hud_color_rule_t &ra = a.style.rules[r];
                        const hud_color_rule_t &rb = b.style.rules[r];
                        EXPECT_EQ(ra.stat_id, rb.stat_id);
                        EXPECT_EQ(ra.op, rb.op);
                        EXPECT_NEAR(ra.threshold, rb.threshold, 1e-4f);
                        EXPECT_EQ(ra.override_fg, rb.override_fg);
                        EXPECT_EQ(ra.override_bg, rb.override_bg);
                        EXPECT_EQ(ra.pulse, rb.pulse);
                        if (ra.override_fg) {
                            EXPECT_TRUE(ColorNear(ra.fg_color, rb.fg_color, 1e-3f));
                        }
                        if (ra.override_bg) {
                            EXPECT_TRUE(ColorNear(ra.bg_color, rb.bg_color, 1e-3f));
                        }
                    }
                }
            }
        }

        std::size_t len2 = 0;
        EXPECT_FALSE(HudFormatProfile(rt_prof.get(), nullptr, 0, &len2));
        std::vector<char> fmt2_buf(len2 + 1, '\0');
        EXPECT_TRUE(HudFormatProfile(rt_prof.get(), &fmt2_buf[0], fmt2_buf.size(), &len2));
        const std::string fmt2(&fmt2_buf[0], len2);
        EXPECT_TRUE(fmt1 == fmt2);
        EXPECT_TRUE(fmt1.find("param_int") == std::string::npos);
        EXPECT_TRUE(fmt1.find("param_float") == std::string::npos);
        EXPECT_TRUE(fmt1.find("param_str") == std::string::npos);

        // Render across HUD_MOCK_PLAYING and HUD_MOCK_SPEC
        std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
        for (std::size_t p = 0; p < sizeof(presets) / sizeof(presets[0]); ++p) {
            HudTelemetryMakeMock(telem.get(), presets[p], 12345);
            state.cur_scissor.x = 0;
            state.cur_scissor.y = 0;
            state.cur_scissor.w = 1920;
            state.cur_scissor.h = 1080;
            HudResetScissorStack();
            state.ClearDraws();

            HudDrawFrame(&host, prof.get(), &vp, telem.get());
            EXPECT_EQ(HudGetScissorStackDepth(), 0);
            EXPECT_GT((int)state.pics.size() + (int)state.texts.size() + state.poly_calls, 0);
            for (int i = 0; i < prof->num_widgets; ++i) {
                EXPECT_GE(prof->widgets[i].resolved_w, 0);
                EXPECT_GE(prof->widgets[i].resolved_h, 0);
            }
        }
    }
}

UTEST(hud_shipped_profiles, LegacyArchivedAndTouchAreNonNative)
{
    const char *legacy_paths[] = {
        "assets/data0_21/huds/legacy/default.hud",
        "assets/data0_21/huds/legacy/spec.hud",
        "assets/data0_21/huds/legacy/adem.hud",
        "assets/data0_21/huds/legacy/classic.hud",
        "assets/data0_21/huds/default_touch.hud",
    };

    for (std::size_t i = 0; i < sizeof(legacy_paths) / sizeof(legacy_paths[0]); ++i) {
        std::string file_buf;
        ASSERT_TRUE(ReadRepoFileIfPresent(legacy_paths[i], &file_buf));
        ASSERT_GT(file_buf.size(), (std::size_t)0);
        EXPECT_FALSE(HudIsNativeFormat(file_buf.data(), file_buf.size()));
    }
}

UTEST(hud_visual_parity, TexturedProgressBarOverlayAmmoClockSubLabelStrafeScoresAndTeamBox)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f);

    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);

    // 1. Textured progressbar (gfx/2d/progressbar): no *white chrome behind icon, full-alpha fill, white track on overcap
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_HEALTH, "health", 10.0f, 10.0f, 300.0f, 44.0f);
        hud_widget_t &w = prof->widgets[0];
        w.style.show_icon = true;
        w.style.show_bar = true;
        w.style.bar_mode = HUD_BAR_HORIZONTAL;
        w.style.show_value = true;
        w.style.numeric_sprites = true;
        w.style.fg_color[0] = 0.0f; w.style.fg_color[1] = 0.6f; w.style.fg_color[2] = 1.0f; w.style.fg_color[3] = 1.0f;
        w.style.bg_color[0] = 0.0f; w.style.bg_color[1] = 0.0f; w.style.bg_color[2] = 0.0f; w.style.bg_color[3] = 0.5f;
        CopyId(w.param_str, sizeof(w.param_str), "gfx/2d/progressbar");

        telem->health = 100;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_EQ(CountPicShader(state, "*white"), 0);
        EXPECT_GE(CountPicShader(state, "gfx/2d/progressbar"), 2);
        bool found_full_alpha_bar = false;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (state.pics[i].shader_name == "gfx/2d/progressbar" &&
                RgbNear(state.pics[i].color, w.style.fg_color) &&
                state.pics[i].color[3] > 0.95f) {
                found_full_alpha_bar = true;
            }
        }
        EXPECT_TRUE(found_full_alpha_bar);

        telem->health = 150;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        bool found_white_over_track = false;
        const float kWhite[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (state.pics[i].shader_name == "gfx/2d/progressbar" &&
                ColorNear(state.pics[i].color, kWhite, 0.05f)) {
                found_white_over_track = true;
            }
        }
        EXPECT_TRUE(found_white_over_track);
    }

    // 2. Overlay ammo mode (param_int[0] == 1): no bg rect, weapon icon + centered sbnums
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_AMMO, "ammo", 1700.0f, 900.0f, 115.0f, 115.0f);
        hud_widget_t &w = prof->widgets[0];
        w.style.bg_color[3] = 0.0f;
        w.style.show_bar = false;
        w.style.bar_mode = HUD_BAR_NONE;
        w.style.show_icon = true;
        w.style.show_value = true;
        w.style.numeric_sprites = true;
        w.param_int[0] = 1;
        w.param_float[1] = 14.4f;
        w.param_float[2] = 2.4f;

        telem->weapon = HUD_WEAP_ROCKETLAUNCHER;
        telem->ammo = 20;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_EQ(CountPicShader(state, "*white"), 0);
        EXPECT_GE(CountPicShader(state, "gfx/hud/icons/weapon/rocket"), 1);
        EXPECT_GE(CountPicShader(state, "gfx/hud/sbnums"), 2);
    }

    // 3. Clock Warmup sub-label uses smaller system font than clock's own font
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_CLOCK, "clock", 800.0f, 0.0f, 320.0f, 66.0f);
        hud_widget_t &w = prof->widgets[0];
        CopyId(w.style.font_family, sizeof(w.style.font_family), "Virtue");
        w.style.font_size = 18.0f;
        w.style.show_label = true;
        w.style.text_shadow = false;
        w.param_float[0] = 7.5f;

        telem->show_timer = 1;
        telem->clock_ms = 180000;
        telem->warmup = true;
        telem->match_state = HUD_MATCH_WARMUP;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());

        std::uintptr_t clock_font_val = 0;
        std::uintptr_t warmup_font_val = 0;
        for (std::size_t i = 0; i < state.texts.size(); ++i) {
            if (state.texts[i].text == "03:00") {
                clock_font_val = reinterpret_cast<std::uintptr_t>(state.texts[i].font);
            } else if (state.texts[i].text == "Warmup") {
                warmup_font_val = reinterpret_cast<std::uintptr_t>(state.texts[i].font);
            }
        }
        EXPECT_GT(clock_font_val, (std::uintptr_t)1000);
        EXPECT_GT(warmup_font_val, (std::uintptr_t)1000);
        EXPECT_LT(warmup_font_val, clock_font_val);
    }

    // 4. Legacy full-screen strafe mode (param_int[0] == 1) places velocity bar near y = 10% (108px at 1080p)
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_STRAFE, "strafe", 0.0f, 0.0f, 1920.0f, 1080.0f);
        prof->widgets[0].param_int[0] = 1;

        telem->show_strafe = 1;
        telem->warmup = true;
        telem->pmove_type = HUD_PM_NORMAL;
        telem->speed = 320;
        telem->accel = 0.0f;
        telem->strafe_diff_angle = 135.0f; // red backward velocity bar
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());

        const float kRedBar[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
        bool found_top_vel_bar = false;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (ColorNear(state.pics[i].color, kRedBar, 0.05f) &&
                state.pics[i].y >= 95 && state.pics[i].y <= 125) {
                found_top_vel_bar = true;
            }
        }
        EXPECT_TRUE(found_top_vel_bar);
    }

    // 5. ScoresTeam vertical layout (adem) & spec comparison icon (spec), plus custom_box team_color bg tint (classic)
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_SCORES_TEAM, "scores_team", 1800.0f, 900.0f, 96.0f, 80.0f);
        prof->widgets[0].style.layout_dir = 1;
        prof->widgets[0].style.numeric_sprites = false;
        prof->widgets[0].style.text_shadow = false;

        telem->team_based = true;
        telem->team = HUD_TEAM_ALPHA;
        telem->score_alpha = 5;
        telem->score_beta = 3;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_EQ((int)state.texts.size(), 2);
        if (state.texts.size() == 2) {
            EXPECT_LT(state.texts[0].y, state.texts[1].y);
        }

        // Spec comparison icon + team names (show_label = true)
        prof->widgets[0].style.layout_dir = 0;
        prof->widgets[0].style.show_label = true;
        prof->widgets[0].param_int[0] = 1;
        CopyId(telem->team_alpha_name, sizeof(telem->team_alpha_name), "36");
        CopyId(telem->team_beta_name, sizeof(telem->team_beta_name), "ICY");
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_GE(CountPicShader(state, "gfx/hud/spec/greaterthan"), 1);
        EXPECT_TRUE(HasExactText(state, "36"));
        EXPECT_TRUE(HasExactText(state, "ICY"));

        // Classic Duel Spread: in DrawScoresIndividualWidget (param_int[0] == 1)
        InitSingleWidgetProfile(prof.get(), HUD_W_SCORES_INDIVIDUAL, "scores_individual", 20.0f, 950.0f, 200.0f, 32.0f);
        prof->widgets[0].param_int[0] = 1;
        prof->widgets[0].param_float[1] = 9.6f;
        prof->widgets[0].style.show_label = true;
        prof->widgets[0].style.numeric_sprites = true;
        telem->team_based = true;
        telem->individual_gametype = true;
        telem->team = HUD_TEAM_ALPHA;
        telem->score_alpha = 5;
        telem->score_beta = 3;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_TRUE(HasExactText(state, "Spread:"));
        EXPECT_GE(CountPicShader(state, "gfx/hud/sbnums"), 1);

        // Custom box team_color bg tint
        InitSingleWidgetProfile(prof.get(), HUD_W_CUSTOM_BOX, "team_bar", 0.0f, 1000.0f, 400.0f, 40.0f);
        prof->widgets[0].style.use_team_color = true;
        prof->widgets[0].style.bg_color[0] = 0.25f;
        prof->widgets[0].style.bg_color[1] = 0.25f;
        prof->widgets[0].style.bg_color[2] = 0.25f;
        prof->widgets[0].style.bg_color[3] = 0.25f;
        telem->team_color[0] = 0.1f; telem->team_color[1] = 0.9f; telem->team_color[2] = 0.2f; telem->team_color[3] = 1.0f;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        ASSERT_GE((int)state.pics.size(), 1);
        EXPECT_NEAR(state.pics[0].color[0], 0.1f, 1e-3f);
        EXPECT_NEAR(state.pics[0].color[1], 0.9f, 1e-3f);
        EXPECT_NEAR(state.pics[0].color[2], 0.2f, 1e-3f);
        EXPECT_NEAR(state.pics[0].color[3], 0.25f, 1e-3f);
    }

    // 6. Named keywords parse cleanly with zero warnings and round-trip without emitting raw param_*
    {
        const char *named_hud =
            "hud \"NamedKeywords\"\n"
            "{\n"
            "    widget hp { type health; icon_side right; value_white 1; bar_solid 1; max_value 200; digit_size 18; bar_height 32; bar_alpha 0.8; bar_texture \"gfx/2d/progressbar\"; }\n"
            "    widget am { type ammo; overlay 1; digit_size 14.4; value_offset_y -6.6; }\n"
            "    widget wb { type weapon_bar; select_icon \"gfx/hud/adem/weapbox\"; ammo_offset -11.5 0; ammo_size 9.6; }\n"
            "    widget ck { type clock; sublabel_size 7.5; sublabel_offset 2; }\n"
            "    widget st { type scores_team; score_mode spec; enemy_alpha 0.6; }\n"
            "    widget si { type scores_individual; classic_mode 1; digit_size 9.6; }\n"
            "    widget ts { type team_status; status_slot alpha; }\n"
            "    widget sf { type strafe; fullscreen 1; }\n"
            "    widget mm { type minimap; show_players 1; show_items 1; }\n"
            "    widget ch { type chat; bg_texture \"gfx/2d/chat1\"; }\n"
            "    widget ci { type custom_icon; texture \"gfx/hud/default/top_bar\"; rotation 45; }\n"
            "    widget cb { type custom_bar; stat health; max_value 100; static_value 50; }\n"
            "    widget ct { type custom_text; stat armor; text \"AP {val}\"; }\n"
            "}\n";

        std::unique_ptr<hud_profile_t> p(new hud_profile_t);
        LogCapture logs;
        ASSERT_TRUE(HudParseProfile(named_hud, std::strlen(named_hud), p.get(), CaptureLogFn, &logs));
        EXPECT_EQ((int)logs.messages.size(), 0);
        ASSERT_EQ(p->num_widgets, 13);
        EXPECT_EQ(p->widgets[0].param_int[0], 7);
        EXPECT_NEAR(p->widgets[0].param_float[3], 0.8f, 1e-4f);
        EXPECT_STREQ(p->widgets[0].param_str, "gfx/2d/progressbar");
        EXPECT_EQ(p->widgets[1].param_int[0], 1);
        EXPECT_NEAR(p->widgets[1].param_float[2], -6.6f, 1e-4f);
        EXPECT_STREQ(p->widgets[2].param_str, "gfx/hud/adem/weapbox");
        EXPECT_EQ(p->widgets[4].param_int[0], 1);
        EXPECT_NEAR(p->widgets[4].param_float[0], 0.6f, 1e-4f);
        EXPECT_EQ(p->widgets[11].param_int[0], (int)HUD_STAT_HEALTH);

        std::size_t flen = 0;
        EXPECT_FALSE(HudFormatProfile(p.get(), nullptr, 0, &flen));
        std::vector<char> fbuf(flen + 1, '\0');
        EXPECT_TRUE(HudFormatProfile(p.get(), &fbuf[0], fbuf.size(), &flen));
        const std::string out(&fbuf[0], flen);
        EXPECT_TRUE(out.find("bar_alpha       0.8") != std::string::npos);
        EXPECT_TRUE(out.find("select_icon     \"gfx/hud/adem/weapbox\"") != std::string::npos);
        EXPECT_TRUE(out.find("score_mode      spec") != std::string::npos);
        EXPECT_TRUE(out.find("param_int") == std::string::npos);
        EXPECT_TRUE(out.find("param_float") == std::string::npos);
        EXPECT_TRUE(out.find("param_str") == std::string::npos);

        std::unique_ptr<hud_profile_t> rt(new hud_profile_t);
        LogCapture rt_logs;
        ASSERT_TRUE(HudParseProfile(out.data(), out.size(), rt.get(), CaptureLogFn, &rt_logs));
        EXPECT_EQ((int)rt_logs.messages.size(), 0);
        EXPECT_EQ(rt->num_widgets, p->num_widgets);
    }
}

UTEST(hud_visual_parity, AuditHardeningRegressions)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);

    // 1. FFA/DM visibility: non-team, non-race, non-tutorial sets HUD_VIS_FFA_MODE even when individual_gametype == false
    {
        hud_telemetry_t t;
        HudTelemetryInit(&t);
        t.is_playing = true;
        t.team_based = false;
        t.individual_gametype = false;
        t.race = false;
        t.tutorial = false;
        const std::uint32_t mask_ffa = HudComputeVisibilityMask(&t);
        EXPECT_TRUE((mask_ffa & HUD_VIS_FFA_MODE) != 0u);

        t.race = true;
        const std::uint32_t mask_race = HudComputeVisibilityMask(&t);
        EXPECT_TRUE((mask_race & HUD_VIS_FFA_MODE) == 0u);
    }

    // 2. DrawTeamInfoWidget respects pivot_v == HUD_ANCHOR_BOTTOM (rows flush at bottom, never overlapping top)
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
        HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);
        telem->team_based = true;
        telem->individual_gametype = false;
        telem->team = HUD_TEAM_ALPHA;
        telem->show_team_locations = 1;
        telem->layouts_flags |= HUD_LAYOUT_TEAMTAB;
        telem->num_team_info = 2;
        telem->team_info[0].active = true;
        std::snprintf(telem->team_info[0].name, sizeof(telem->team_info[0].name), "BotA");
        telem->team_info[1].active = true;
        std::snprintf(telem->team_info[1].name, sizeof(telem->team_info[1].name), "BotB");

        InitSingleWidgetProfile(prof.get(), HUD_W_TEAM_INFO, "ti", 10.0f, 100.0f, 180.0f, 96.0f);
        prof->widgets[0].pivot_v = HUD_ANCHOR_TOP;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        ASSERT_GE((int)state.texts.size(), 2);
        const int top_offset = state.texts[0].y - prof->widgets[0].resolved_y;
        EXPECT_LT(top_offset, 16);

        prof->widgets[0].pivot_v = HUD_ANCHOR_BOTTOM;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        ASSERT_GE((int)state.texts.size(), 2);
        const int bot_offset = state.texts[0].y - prof->widgets[0].resolved_y;
        EXPECT_GT(bot_offset, top_offset + 30);
    }

    // 3. HUD_W_AMMO value_offset_x parses, round-trips canonically, and shifts overlay digits horizontally
    {
        const char *ammo_hud =
            "hud \"AmmoOffsetX\"\n"
            "{\n"
            "    widget ammo { type ammo; overlay 1; digit_size 14.4; value_offset_x 16.2; value_offset_y 9.6; numeric_sprites 1; show_icon 1; show_value 1; pos -24hu -4.8hu; size 38.4hu 38.4hu; anchor right bottom; pivot right bottom; }\n"
            "}\n";
        std::unique_ptr<hud_profile_t> p(new hud_profile_t);
        LogCapture logs;
        ASSERT_TRUE(HudParseProfile(ammo_hud, std::strlen(ammo_hud), p.get(), CaptureLogFn, &logs));
        EXPECT_EQ((int)logs.messages.size(), 0);
        EXPECT_NEAR(p->widgets[0].param_float[3], 16.2f, 1e-4f);

        std::size_t flen = 0;
        EXPECT_FALSE(HudFormatProfile(p.get(), nullptr, 0, &flen));
        std::vector<char> fbuf(flen + 1, '\0');
        EXPECT_TRUE(HudFormatProfile(p.get(), &fbuf[0], fbuf.size(), &flen));
        const std::string out(&fbuf[0], flen);
        EXPECT_TRUE(out.find("value_offset_x  16.2") != std::string::npos);
        EXPECT_TRUE(out.find("param_float") == std::string::npos);

        std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
        HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);
        telem->weapon = HUD_WEAP_ROCKETLAUNCHER;
        telem->ammo = 17;
        state.ClearDraws();
        HudDrawFrame(&host, p.get(), &vp, telem.get());
        int digit_x_shifted = -1;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (LookupMockShaderName(state.pics[i].shader) == "gfx/hud/sbnums") {
                digit_x_shifted = state.pics[i].x;
                break;
            }
        }
        p->widgets[0].param_float[3] = 0.0f;
        state.ClearDraws();
        HudDrawFrame(&host, p.get(), &vp, telem.get());
        int digit_x_center = -1;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (LookupMockShaderName(state.pics[i].shader) == "gfx/hud/sbnums") {
                digit_x_center = state.pics[i].x;
                break;
            }
        }
        EXPECT_GT(digit_x_shifted, digit_x_center + 30);
    }

    // 4. Spec scores_team suppresses team names when team == HUD_TEAM_SPECTATOR and shows them when team > HUD_TEAM_PLAYERS
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
        HudTelemetryMakeMock(telem.get(), HUD_MOCK_SPEC);
        telem->team_based = true;
        telem->score_alpha = 5;
        telem->score_beta = 3;
        std::snprintf(telem->team_alpha_name, sizeof(telem->team_alpha_name), "ALPHA");
        std::snprintf(telem->team_beta_name, sizeof(telem->team_beta_name), "BETA");

        InitSingleWidgetProfile(prof.get(), HUD_W_SCORES_TEAM, "st", 0.0f, 4.0f, 160.0f, 16.0f);
        prof->widgets[0].param_int[0] = 1; // score_mode spec
        prof->widgets[0].style.show_label = true;

        telem->team = HUD_TEAM_SPECTATOR;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_FALSE(HasExactText(state, "ALPHA"));

        telem->team = HUD_TEAM_ALPHA;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_TRUE(HasExactText(state, "ALPHA"));
        EXPECT_TRUE(HasExactText(state, "BETA"));
    }
}

UTEST(hud_visual_parity, ZoomOverlayWidget)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    HudProfileInitEmpty(prof.get());
    prof->num_widgets = 1;
    hud_widget_t *zw = &prof->widgets[0];
    HudWidgetInitDefault(zw, HUD_W_ZOOM);
    std::snprintf(zw->id, sizeof(zw->id), "zoom");
    zw->use_safe_area = false;
    zw->z_order = -25;
    zw->anchor_h = HUD_ANCHOR_LEFT;
    zw->anchor_v = HUD_ANCHOR_TOP;
    zw->pivot_h = HUD_ANCHOR_LEFT;
    zw->pivot_v = HUD_ANCHOR_TOP;
    zw->x = HudDimPx(0.0f);
    zw->y = HudDimPx(0.0f);
    zw->w = HudDimPct(100.0f);
    zw->h = HudDimPct(100.0f);
    zw->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
    zw->vis_forbid = HUD_VIS_POSTMATCH;
    zw->style.fg_color[0] = 0.0f;
    zw->style.fg_color[1] = 1.0f;
    zw->style.fg_color[2] = 1.0f;
    zw->style.fg_color[3] = 1.0f;
    HudResolveParents(prof.get());

    std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
    HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING);

    // 1. Hidden when zoomed == false or show_zoom_effect == 0
    const hud_viewport_t vp1080 = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);
    telem->zoomed = false;
    telem->show_zoom_effect = 1;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp1080, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);

    telem->zoomed = true;
    telem->show_zoom_effect = 0;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp1080, telem.get());
    EXPECT_EQ((int)state.pics.size(), 0);

    // 2. 16:9 (1920x1080): draws gfx/hud/zoom in cyan filling (0,0,1920,1080)
    telem->zoomed = true;
    telem->show_zoom_effect = 1;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1920; state.cur_scissor.h = 1080;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp1080, telem.get());
    ASSERT_EQ((int)state.pics.size(), 1);
    const shader_s *default_zoom_shader = state.pics[0].shader;
    EXPECT_TRUE(default_zoom_shader != nullptr);
    EXPECT_EQ(state.pics[0].x, 0);
    EXPECT_EQ(state.pics[0].y, 0);
    EXPECT_EQ(state.pics[0].w, 1920);
    EXPECT_EQ(state.pics[0].h, 1080);
    EXPECT_NEAR(state.pics[0].color[0], 0.0f, 1e-4f);
    EXPECT_NEAR(state.pics[0].color[1], 1.0f, 1e-4f);
    EXPECT_NEAR(state.pics[0].color[2], 1.0f, 1e-4f);
    EXPECT_NEAR(state.pics[0].color[3], 1.0f, 1e-4f);

    // 3. 4:3 (1024x768): 16:9 aspect width (1365) centered at -170 with scissor (0,0,1024,768)
    const hud_viewport_t vp43 = HudComputeViewport(1024, 768, 1.0f, 16.0f / 9.0f, 0.0f);
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1024; state.cur_scissor.h = 768;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp43, telem.get());
    ASSERT_EQ((int)state.pics.size(), 1);
    EXPECT_EQ(state.pics[0].w, 1365);
    EXPECT_EQ(state.pics[0].h, 768);
    EXPECT_EQ(state.pics[0].x, (1024 - 1365) / 2);
    EXPECT_EQ(state.pics[0].y, 0);
    EXPECT_EQ(state.cur_scissor.x, 0);
    EXPECT_EQ(state.cur_scissor.y, 0);
    EXPECT_EQ(state.cur_scissor.w, 1024);
    EXPECT_EQ(state.cur_scissor.h, 768);

    // 4. 21:9 ultrawide (3440x1440): full-width coverage (0,0,3440,1440)
    const hud_viewport_t vp219 = HudComputeViewport(3440, 1440, 1.0f, 16.0f / 9.0f, 0.0f);
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 3440; state.cur_scissor.h = 1440;
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp219, telem.get());
    ASSERT_EQ((int)state.pics.size(), 1);
    EXPECT_EQ(state.pics[0].x, 0);
    EXPECT_EQ(state.pics[0].y, 0);
    EXPECT_EQ(state.pics[0].w, 3440);
    EXPECT_EQ(state.pics[0].h, 1440);

    // 5. Inset viewport scissor (e.g., cg_viewSize 80) is preserved and restored
    state.cur_scissor.x = 192; state.cur_scissor.y = 108; state.cur_scissor.w = 1536; state.cur_scissor.h = 864;
    state.ClearDraws();
    state.set_scissors.clear();
    HudDrawFrame(&host, prof.get(), &vp1080, telem.get());
    ASSERT_GE((int)state.set_scissors.size(), 2);
    EXPECT_EQ(state.set_scissors[0].x, 192);
    EXPECT_EQ(state.set_scissors[0].y, 108);
    EXPECT_EQ(state.set_scissors[0].w, 1536);
    EXPECT_EQ(state.set_scissors[0].h, 864);
    EXPECT_EQ(state.cur_scissor.x, 192);
    EXPECT_EQ(state.cur_scissor.y, 108);
    EXPECT_EQ(state.cur_scissor.w, 1536);
    EXPECT_EQ(state.cur_scissor.h, 864);

    // 6. Custom texture parses, round-trips canonically as `texture`, and team_color overrides RGB
    {
        const char *custom_zoom =
            "hud \"CustomZoom\"\n"
            "{\n"
            "    widget zoom { type zoom; safe_area 0; pos 0px 0px; size 100% 100%; fg 0.0 1.0 1.0 0.75; team_color 1; texture \"gfx/hud/zoomscreenlines\"; }\n"
            "}\n";
        std::unique_ptr<hud_profile_t> p(new hud_profile_t);
        LogCapture logs;
        ASSERT_TRUE(HudParseProfile(custom_zoom, std::strlen(custom_zoom), p.get(), CaptureLogFn, &logs));
        EXPECT_EQ((int)logs.messages.size(), 0);
        EXPECT_STREQ(p->widgets[0].param_str, "gfx/hud/zoomscreenlines");

        std::size_t flen = 0;
        EXPECT_FALSE(HudFormatProfile(p.get(), nullptr, 0, &flen));
        std::vector<char> fbuf(flen + 1, '\0');
        EXPECT_TRUE(HudFormatProfile(p.get(), &fbuf[0], fbuf.size(), &flen));
        const std::string out(&fbuf[0], flen);
        EXPECT_TRUE(out.find("texture         \"gfx/hud/zoomscreenlines\"") != std::string::npos);
        EXPECT_TRUE(out.find("param_str") == std::string::npos);

        telem->team_color[0] = 0.9f;
        telem->team_color[1] = 0.2f;
        telem->team_color[2] = 0.1f;
        telem->team_color[3] = 1.0f;
        state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1920; state.cur_scissor.h = 1080;
        state.ClearDraws();
        HudDrawFrame(&host, p.get(), &vp1080, telem.get());
        ASSERT_EQ((int)state.pics.size(), 1);
        EXPECT_TRUE(state.pics[0].shader != default_zoom_shader);
        EXPECT_STREQ(LookupMockShaderName(state.pics[0].shader).c_str(), "gfx/hud/zoomscreenlines");
        EXPECT_NEAR(state.pics[0].color[0], 0.9f, 1e-4f);
        EXPECT_NEAR(state.pics[0].color[1], 0.2f, 1e-4f);
        EXPECT_NEAR(state.pics[0].color[2], 0.1f, 1e-4f);
        EXPECT_NEAR(state.pics[0].color[3], 0.75f, 1e-4f);
    }

    // 7. All 4 shipped .hud profiles contain a HUD_W_ZOOM widget with safe_area == false
    const char *shipped[4] = {
        "assets/data0_21/huds/default.hud",
        "assets/data0_21/huds/spec.hud",
        "assets/data0_21/huds/adem.hud",
        "assets/data0_21/huds/classic.hud"
    };
    for (int i = 0; i < 4; ++i) {
        std::string file_buf;
        if (ReadRepoFileIfPresent(shipped[i], &file_buf)) {
            std::unique_ptr<hud_profile_t> p(new hud_profile_t);
            LogCapture logs;
            ASSERT_TRUE(HudParseProfile(file_buf.data(), file_buf.size(), p.get(), CaptureLogFn, &logs));
            EXPECT_EQ((int)logs.messages.size(), 0);
            bool found_zoom = false;
            for (int w = 0; w < p->num_widgets; ++w) {
                if (p->widgets[w].type == HUD_W_ZOOM) {
                    found_zoom = true;
                    EXPECT_FALSE(p->widgets[w].use_safe_area);
                    break;
                }
            }
            EXPECT_TRUE(found_zoom);
        }
    }
}

#ifdef HUD_TEST_WITH_EDITOR

namespace {

struct MockEditorVfs {
    std::string last_written_path;
    std::string last_written_data;
    std::string preset_read_path;
    std::string preset_read_data;
    int read_offset;
    bool open_for_write;

    MockEditorVfs() : read_offset(0), open_for_write(false) {}
};

static MockEditorVfs *g_mock_vfs = nullptr;

int MockVfsOpen(const char *filename, int *filenum, int mode)
{
    if (!g_mock_vfs || !filename || !filenum) {
        if (filenum) *filenum = 0;
        return -1;
    }
    if (mode == HUD_ED_FS_WRITE) {
        g_mock_vfs->last_written_path = filename;
        g_mock_vfs->last_written_data.clear();
        g_mock_vfs->open_for_write = true;
        *filenum = 2;
        return 0;
    }
    if (mode == HUD_ED_FS_READ && !g_mock_vfs->preset_read_path.empty() &&
        g_mock_vfs->preset_read_path == filename) {
        g_mock_vfs->read_offset = 0;
        g_mock_vfs->open_for_write = false;
        *filenum = 1;
        return (int)g_mock_vfs->preset_read_data.size();
    }
    *filenum = 0;
    return -1;
}

int MockVfsRead(void *buffer, std::size_t len, int file)
{
    if (!g_mock_vfs || file != 1 || !buffer) return 0;
    const std::size_t avail = g_mock_vfs->preset_read_data.size() - (std::size_t)g_mock_vfs->read_offset;
    const std::size_t n = (len < avail) ? len : avail;
    if (n > 0) {
        std::memcpy(buffer, g_mock_vfs->preset_read_data.data() + g_mock_vfs->read_offset, n);
        g_mock_vfs->read_offset += (int)n;
    }
    return (int)n;
}

int MockVfsWrite(const void *buffer, std::size_t len, int file)
{
    if (!g_mock_vfs || file != 2 || !buffer) return 0;
    g_mock_vfs->last_written_data.append(static_cast<const char *>(buffer), len);
    return (int)len;
}

void MockVfsClose(int file)
{
    (void)file;
}

struct MockSaveCallbackState {
    int calls;
    std::string last_name;
    bool last_equip;
    MockSaveCallbackState() : calls(0), last_equip(false) {}
};

void MockOnSaveCb(const char *saved_name, bool equip_after_save, void *user)
{
    MockSaveCallbackState *st = static_cast<MockSaveCallbackState *>(user);
    if (st) {
        ++st->calls;
        st->last_name = saved_name ? saved_name : "";
        st->last_equip = equip_after_save;
    }
}

static std::string g_mock_clipboard_str;

bool MockGetClipboardText(char *out, std::size_t cap)
{
    if (!out || cap == 0 || g_mock_clipboard_str.empty()) {
        if (out && cap > 0) out[0] = '\0';
        return false;
    }
    std::snprintf(out, cap, "%s", g_mock_clipboard_str.c_str());
    return out[0] != '\0';
}

bool FindMockTextPos(const MockHostState &st, const char *exact_or_substr, bool exact, int *out_x, int *out_y)
{
    for (std::size_t i = st.texts.size(); i > 0; --i) {
        const MockTextCall &t = st.texts[i - 1];
        const bool match = exact ? (t.text == exact_or_substr)
                                 : (t.text.find(exact_or_substr) != std::string::npos);
        if (match) {
            if (out_x) *out_x = t.x;
            if (out_y) *out_y = t.y;
            return true;
        }
    }
    return false;
}

void EditorClickAt(hud_editor_t *ed, MockHostState &state, int vid_w, int vid_h,
                   int mx, int my, unsigned int &time_ms, bool in_game = false)
{
    HudEditor_MouseMove(ed, mx, my);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
    state.ClearDraws();
    HudEditor_Render(ed, vid_w, vid_h, time_ms, in_game);
    time_ms += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
    state.ClearDraws();
    HudEditor_Render(ed, vid_w, vid_h, time_ms, in_game);
    time_ms += 16u;
}

} // namespace

UTEST(hud_editor_undo, RingBuffer100EditsBoundsAndDirty)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;

    hud_editor_t *ed = HudEditor_Create(&host, "default", false);
    ASSERT_TRUE(ed != nullptr);
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_FALSE(HudEditor_CanUndo(ed));
    EXPECT_FALSE(HudEditor_CanRedo(ed));
    EXPECT_EQ(HudEditor_GetUndoCount(ed), 0);
    EXPECT_EQ(HudEditor_GetRedoCount(ed), 0);

    // Single edit + undo back to baseline restores clean dirty == false
    hud_profile_t *prof = HudEditor_GetMutableProfile(ed);
    ASSERT_TRUE(prof != nullptr);
    ASSERT_GT(prof->num_widgets, 0);
    const float orig_x = prof->widgets[0].x.value;
    prof->widgets[0].x.value = orig_x + 10.0f;
    HudEditor_PushUndoSnapshot(ed);
    EXPECT_TRUE(HudEditor_IsDirty(ed));
    EXPECT_EQ(HudEditor_GetUndoCount(ed), 1);
    EXPECT_TRUE(HudEditor_Undo(ed));
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, orig_x, 1e-5f);
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_EQ(HudEditor_GetRedoCount(ed), 1);

    // 100 consecutive edits in 64-step ring buffer
    for (int i = 1; i <= 100; ++i) {
        HudEditor_GetMutableProfile(ed)->widgets[0].x.value = (float)i;
        HudEditor_PushUndoSnapshot(ed);
    }
    EXPECT_TRUE(HudEditor_IsDirty(ed));
    EXPECT_EQ(HudEditor_GetUndoCount(ed), HUD_EDITOR_MAX_UNDO);
    EXPECT_EQ(HudEditor_GetRedoCount(ed), 0);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, 100.0f, 1e-5f);

    // Undo 64 times -> reaches edit #36, 65th undo fails
    for (int step = 0; step < HUD_EDITOR_MAX_UNDO; ++step) {
        EXPECT_TRUE(HudEditor_Undo(ed));
    }
    EXPECT_FALSE(HudEditor_Undo(ed));
    EXPECT_EQ(HudEditor_GetUndoCount(ed), 0);
    EXPECT_EQ(HudEditor_GetRedoCount(ed), HUD_EDITOR_MAX_UNDO);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, 36.0f, 1e-5f);

    // Redo 64 times -> returns to edit #100, 65th redo fails
    for (int step = 0; step < HUD_EDITOR_MAX_UNDO; ++step) {
        EXPECT_TRUE(HudEditor_Redo(ed));
    }
    EXPECT_FALSE(HudEditor_Redo(ed));
    EXPECT_EQ(HudEditor_GetUndoCount(ed), HUD_EDITOR_MAX_UNDO);
    EXPECT_EQ(HudEditor_GetRedoCount(ed), 0);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, 100.0f, 1e-5f);

    // Branch truncation: undo 5 steps, make a new edit -> redo cleared
    for (int step = 0; step < 5; ++step) {
        EXPECT_TRUE(HudEditor_Undo(ed));
    }
    EXPECT_EQ(HudEditor_GetRedoCount(ed), 5);
    HudEditor_GetMutableProfile(ed)->widgets[0].x.value = 777.0f;
    HudEditor_PushUndoSnapshot(ed);
    EXPECT_EQ(HudEditor_GetRedoCount(ed), 0);
    EXPECT_FALSE(HudEditor_CanRedo(ed));
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, 777.0f, 1e-5f);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_undo, CreateDestroySaveValidationAndRender)
{
    // Null destroy safety
    HudEditor_Destroy(nullptr);
    EXPECT_TRUE(HudEditor_Create(nullptr, "default", false) == nullptr);

    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;

    // Provide a valid native profile to load
    vfs.preset_read_path = "huds/default.hud";
    vfs.preset_read_data =
        "hud \"DefaultTest\"\n"
        "{\n"
        "    widget health { type health; pos 10 -10; size 80 16; }\n"
        "    widget zoom { type zoom; safe_area 0; pos 0px 0px; size 100% 100%; texture \"gfx/hud/zoom\"; }\n"
        "}\n";

    MockSaveCallbackState save_cb;
    hud_editor_t *ed = HudEditor_Create(&host, "default", true, MockOnSaveCb, &save_cb);
    ASSERT_TRUE(ed != nullptr);
    EXPECT_EQ(HudEditor_GetProfile(ed)->num_widgets, 2);
    EXPECT_STREQ(HudEditor_GetProfileName(ed), "default");

    // Save must reject overwriting built-in "default"
    char err[128] = { 0 };
    EXPECT_FALSE(HudEditor_Save(ed, err, sizeof(err)));
    EXPECT_EQ(save_cb.calls, 0);

    // SaveAs rejects traversal, slashes, built-in names, empty
    EXPECT_FALSE(HudEditor_SaveAs(ed, "../evil", err, sizeof(err)));
    EXPECT_FALSE(HudEditor_SaveAs(ed, "sub/name", err, sizeof(err)));
    EXPECT_FALSE(HudEditor_SaveAs(ed, "spec", err, sizeof(err)));
    EXPECT_FALSE(HudEditor_SaveAs(ed, "", err, sizeof(err)));
    EXPECT_EQ(save_cb.calls, 0);

    // SaveAs accepts valid custom name, writes parseable .hud, invokes callback, clears dirty
    HudEditor_GetMutableProfile(ed)->widgets[0].x.value = 24.0f;
    HudEditor_PushUndoSnapshot(ed);
    EXPECT_TRUE(HudEditor_IsDirty(ed));

    EXPECT_TRUE(HudEditor_SaveAs(ed, "my_test_hud", err, sizeof(err)));
    EXPECT_EQ(save_cb.calls, 1);
    EXPECT_STREQ(save_cb.last_name.c_str(), "my_test_hud");
    EXPECT_STREQ(HudEditor_GetProfileName(ed), "my_test_hud");
    EXPECT_STREQ(vfs.last_written_path.c_str(), "huds/my_test_hud.hud");
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_TRUE(HudIsNativeFormat(vfs.last_written_data.data(), vfs.last_written_data.size()));

    // Reparse written file to confirm valid round-trip
    std::unique_ptr<hud_profile_t> reparsed(new hud_profile_t);
    ASSERT_TRUE(HudParseProfile(vfs.last_written_data.data(), vfs.last_written_data.size(), reparsed.get()));
    EXPECT_EQ(reparsed->num_widgets, 2);
    EXPECT_NEAR(reparsed->widgets[0].x.value, 24.0f, 1e-4f);

    // Subsequent Save on custom name succeeds directly
    HudEditor_GetMutableProfile(ed)->widgets[0].x.value = 30.0f;
    HudEditor_PushUndoSnapshot(ed);
    EXPECT_TRUE(HudEditor_IsDirty(ed));
    EXPECT_TRUE(HudEditor_Save(ed, err, sizeof(err)));
    EXPECT_EQ(save_cb.calls, 2);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    // Revert & ResetDefault
    HudEditor_GetMutableProfile(ed)->widgets[0].x.value = 99.0f;
    HudEditor_PushUndoSnapshot(ed);
    EXPECT_TRUE(HudEditor_Revert(ed));
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, 30.0f, 1e-4f);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    HudEditor_ResetDefault(ed);
    EXPECT_GT(HudEditor_GetProfile(ed)->num_widgets, 10);
    EXPECT_TRUE(HudEditor_IsDirty(ed));

    // Render (main menu & in-game), mouse/key/char events, balanced scissor stack
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;
    HudResetScissorStack();
    HudEditor_MouseMove(ed, 200, 150);
    HudEditor_Render(ed, 1280, 720, 1000u, false);
    EXPECT_EQ(HudGetScissorStackDepth(), 0);
    EXPECT_GT((int)state.pics.size(), 0);

    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, 1016u, true);
    EXPECT_EQ(HudGetScissorStackDepth(), 0);
    EXPECT_GT((int)state.pics.size(), 0);

    // Tab selection + arrow nudge + dirty-state Escape confirmation -> Revert -> clean Escape close
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true));
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_RIGHTARROW, true));
    HudEditor_CharEvent(ed, (wchar_t)'a');
    EXPECT_TRUE(HudEditor_IsDirty(ed));
    EXPECT_FALSE(HudEditor_IsCloseRequested(ed));
    EXPECT_FALSE(HudEditor_GetDirtyConfirmOpen(ed));

    // Escape while dirty opens dirty confirmation modal without closing
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true));
    EXPECT_TRUE(HudEditor_GetDirtyConfirmOpen(ed));
    EXPECT_FALSE(HudEditor_IsCloseRequested(ed));

    // Second Escape cancels the dirty confirmation modal
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true));
    EXPECT_FALSE(HudEditor_GetDirtyConfirmOpen(ed));
    EXPECT_FALSE(HudEditor_IsCloseRequested(ed));

    // Revert to clean state, then Escape requests close immediately
    EXPECT_TRUE(HudEditor_Revert(ed));
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_FALSE(HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true));
    EXPECT_TRUE(HudEditor_IsCloseRequested(ed));

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, TextInputCommitEnterEscapeCrossBlurClipboardAndSaveAsModal)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    host.GetClipboardText = MockGetClipboardText;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    hud_ui_ctx_t ctx;
    HudUiInit(&ctx, &host);
    qfontface_s *font = MockRegisterFont("default", 0, 14);
    qfontface_s *font_b = MockRegisterFont("default", 2, 14);

    char buf[64] = "orig";
    const hud_rect_t btn_r = { 10, 10, 80, 24 };
    const hud_rect_t inp_r = { 10, 44, 180, 24 };
    const std::uint32_t btn_id = HudUiHashId("early_btn");
    const std::uint32_t inp_id = HudUiHashId("test_inp");

    auto runFrame = [&](bool *out_btn, bool *out_ret, bool *out_comm, bool *out_ent) {
        state.ClearDraws();
        HudUiBeginFrame(&ctx, 1280, 720, 1000u, font, font_b);
        bool b = HudUiButton(&ctx, btn_id, btn_r, "Save", false, true);
        bool comm = false, ent = false;
        bool r = HudUiTextInput(&ctx, inp_id, inp_r, "", buf, sizeof(buf), &comm, &ent);
        HudUiEndFrame(&ctx);
        if (out_btn) *out_btn = b;
        if (out_ret) *out_ret = r;
        if (out_comm) *out_comm = comm;
        if (out_ent) *out_ent = ent;
    };

    // 1. Click inside text input to focus
    ctx.mouse_x = 40; ctx.mouse_y = 56;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    bool b = false, r = false, comm = false, ent = false;
    runFrame(&b, &r, &comm, &ent);
    EXPECT_TRUE(HudUiHasTextFocus(&ctx));
    ctx.mouse_down = false; ctx.mouse_released = true;
    runFrame(&b, &r, &comm, &ent);

    // 2. Type "abc" -> live caller buf must NOT be mutated until commit
    ctx.typed_chars[0] = 'a'; ctx.typed_chars[1] = 'b'; ctx.typed_chars[2] = 'c';
    ctx.num_typed_chars = 3;
    runFrame(&b, &r, &comm, &ent);
    EXPECT_STREQ(buf, "orig");
    EXPECT_FALSE(comm);
    EXPECT_FALSE(ent);

    // 3. Escape reverts edit_buf and keeps caller buf untouched
    ctx.last_key = HUD_ED_KEY_ESCAPE;
    runFrame(&b, &r, &comm, &ent);
    EXPECT_FALSE(HudUiHasTextFocus(&ctx));
    EXPECT_STREQ(buf, "orig");
    EXPECT_FALSE(comm);
    EXPECT_FALSE(ent);

    // 4. Focus again, Ctrl+A + type "new", then click EARLIER-rendered Button (cross-control blur)
    ctx.mouse_x = 40; ctx.mouse_y = 56;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runFrame(&b, &r, &comm, &ent);
    ctx.mouse_down = false; ctx.mouse_released = true;
    runFrame(&b, &r, &comm, &ent);

    ctx.ctrl_down = true; ctx.last_key = 'a';
    runFrame(&b, &r, &comm, &ent);
    ctx.ctrl_down = false;
    ctx.typed_chars[0] = 'n'; ctx.typed_chars[1] = 'e'; ctx.typed_chars[2] = 'w';
    ctx.num_typed_chars = 3;
    runFrame(&b, &r, &comm, &ent);
    EXPECT_STREQ(buf, "orig"); // still unmutated mid-edit

    // Press & release earlier-rendered Save button -> button clicks AND text input commits on blur!
    ctx.mouse_x = 30; ctx.mouse_y = 22;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runFrame(&b, &r, &comm, &ent);
    EXPECT_TRUE(comm);
    EXPECT_FALSE(ent);
    EXPECT_TRUE(r);
    EXPECT_STREQ(buf, "new");
    EXPECT_FALSE(HudUiHasTextFocus(&ctx));
    ctx.mouse_down = false; ctx.mouse_released = true;
    runFrame(&b, &r, &comm, &ent);
    EXPECT_TRUE(b);

    // 5. Focus again, Ctrl+A + Ctrl+V pastes via GetClipboardText, then Enter sets both committed & enter_pressed
    g_mock_clipboard_str = "clip_hud";
    ctx.mouse_x = 40; ctx.mouse_y = 56;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runFrame(&b, &r, &comm, &ent);
    ctx.mouse_down = false; ctx.mouse_released = true;
    runFrame(&b, &r, &comm, &ent);

    ctx.ctrl_down = true; ctx.last_key = 'a';
    runFrame(&b, &r, &comm, &ent);
    ctx.ctrl_down = true; ctx.last_key = 'v';
    runFrame(&b, &r, &comm, &ent);
    ctx.ctrl_down = false;
    EXPECT_STREQ(buf, "new"); // still buffered until Enter

    ctx.last_key = HUD_ED_KEY_ENTER;
    runFrame(&b, &r, &comm, &ent);
    EXPECT_TRUE(comm);
    EXPECT_TRUE(ent);
    EXPECT_TRUE(r);
    EXPECT_STREQ(buf, "clip_hud");
    g_mock_clipboard_str.clear();

    // 6. Save As modal: clicking Cancel blurs text input and MUST NOT submit/write file
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    vfs.preset_read_path = "huds/default.hud";
    vfs.preset_read_data = "hud \"Def\" { widget health { type health; pos 10 -10; size 80 16; } }\n";

    MockSaveCallbackState save_cb;
    hud_editor_t *ed = HudEditor_Create(&host, "default", false, MockOnSaveCb, &save_cb);
    ASSERT_TRUE(ed != nullptr);

    // Ctrl+S on built-in "default" opens Save As modal with auto-focused Name input
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, true);
    HudEditor_KeyEvent(ed, 's', true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, false);
    EXPECT_TRUE(HudEditor_GetSaveAsOpen(ed));

    unsigned int t = 1000u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // Type a valid name into the auto-focused Save As input
    const char *typed_name = "should_not_save_on_cancel";
    for (int i = 0; typed_name[i] != '\0'; ++i) {
        HudEditor_CharEvent(ed, (wchar_t)typed_name[i]);
    }
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    int cancel_x = 0, cancel_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Cancel", true, &cancel_x, &cancel_y));
    EditorClickAt(ed, state, 1280, 720, cancel_x, cancel_y, t, false);
    EXPECT_FALSE(HudEditor_GetSaveAsOpen(ed));
    EXPECT_EQ(save_cb.calls, 0);
    EXPECT_TRUE(vfs.last_written_path.empty());

    // Now open Save As again, type a valid name, press Enter -> DOES submit!
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, true);
    HudEditor_KeyEvent(ed, 's', true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, false);
    EXPECT_TRUE(HudEditor_GetSaveAsOpen(ed));
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    const char *good_name = "enter_saved_hud";
    for (int i = 0; good_name[i] != '\0'; ++i) {
        HudEditor_CharEvent(ed, (wchar_t)good_name[i]);
    }
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_ENTER, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    EXPECT_FALSE(HudEditor_GetSaveAsOpen(ed));
    EXPECT_EQ(save_cb.calls, 1);
    EXPECT_STREQ(save_cb.last_name.c_str(), "enter_saved_hud");
    EXPECT_TRUE(save_cb.last_equip);
    EXPECT_STREQ(vfs.last_written_path.c_str(), "huds/enter_saved_hud.hud");

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, SliderDoubleClickInlineEditAndColorPickerCancelEscape)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    hud_ui_ctx_t ctx;
    HudUiInit(&ctx, &host);
    qfontface_s *font = MockRegisterFont("default", 0, 14);
    qfontface_s *font_b = MockRegisterFont("default", 2, 14);

    float slider_val = 12.0f;
    float swatch_rgba[4] = { 0.2f, 0.4f, 0.6f, 0.8f };
    const hud_rect_t sl_r = { 20, 20, 220, 24 };
    const hud_rect_t sw_r = { 20, 60, 220, 24 };
    const std::uint32_t sl_id = HudUiHashId("sl_edit");
    const std::uint32_t sw_id = HudUiHashId("sw_edit");

    auto runControls = [&](bool *out_sw_chg, bool *out_sw_fin) {
        state.ClearDraws();
        HudUiBeginFrame(&ctx, 1280, 720, 1000u, font, font_b);
        HudUiSliderFloat(&ctx, sl_id, sl_r, "Size", &slider_val, 1.0f, 100.0f, 0.5f, "%.1f");
        bool sw_fin = false;
        bool sw_chg = HudUiColorSwatch(&ctx, sw_id, sw_r, "Color", swatch_rgba, &sw_fin);
        HudUiEndFrame(&ctx);
        if (out_sw_chg) *out_sw_chg = sw_chg;
        if (out_sw_fin) *out_sw_fin = sw_fin;
    };

    // 1. HUD_ED_KEY_MOUSE1DBLCLK on slider track enters inline edit without corrupting mouse_down
    ctx.mouse_x = 160; ctx.mouse_y = 32;
    ctx.mouse_dblclick = true;
    ctx.mouse_down = false;
    runControls(nullptr, nullptr);
    EXPECT_TRUE(HudUiHasTextFocus(&ctx));
    EXPECT_EQ(ctx.focus_text_id, sl_id);
    EXPECT_FALSE(ctx.mouse_down);

    // Type "42.5" and press Enter
    ctx.typed_chars[0] = '4'; ctx.typed_chars[1] = '2'; ctx.typed_chars[2] = '.'; ctx.typed_chars[3] = '5';
    ctx.num_typed_chars = 4;
    runControls(nullptr, nullptr);
    ctx.last_key = HUD_ED_KEY_ENTER;
    runControls(nullptr, nullptr);
    EXPECT_FALSE(HudUiHasTextFocus(&ctx));
    EXPECT_NEAR(slider_val, 42.5f, 1e-4f);

    // Also verify HudEditor_KeyEvent handles MOUSE1DBLCLK down/up without touching mouse_down
    hud_editor_t *ed = HudEditor_Create(&host, "default", false);
    ASSERT_TRUE(ed != nullptr);
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1DBLCLK, true));
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1DBLCLK, false));
    HudEditor_Destroy(ed);

    // 2. Open Color Picker popup -> verify smooth DrawPoly2D rendering -> mutate via swatch -> Escape reverts on next frame
    ctx.mouse_x = 160; ctx.mouse_y = 72;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runControls(nullptr, nullptr);
    EXPECT_TRUE(ctx.color_picker.open);
    EXPECT_GT(state.poly_calls, 0);
    ctx.mouse_down = false; ctx.mouse_released = true;
    runControls(nullptr, nullptr);

    // Drag inside SV square top-right to mutate color to pure hue
    const hud_rect_t &pr = ctx.color_picker.popup_rect;
    ctx.mouse_x = pr.x + 100; ctx.mouse_y = pr.y + 16;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runControls(nullptr, nullptr);
    ctx.mouse_down = false; ctx.mouse_released = true;
    bool chg = false, fin = false;
    runControls(&chg, &fin);
    EXPECT_TRUE(std::fabs(swatch_rgba[0] - 0.2f) > 0.05f || std::fabs(swatch_rgba[1] - 0.4f) > 0.05f);

    // Press Escape -> popup closes and schedules revert; next frame HudUiColorSwatch restores initial_rgba
    ctx.last_key = HUD_ED_KEY_ESCAPE;
    runControls(&chg, &fin);
    EXPECT_FALSE(ctx.color_picker.open);
    runControls(&chg, &fin);
    EXPECT_TRUE(chg);
    EXPECT_NEAR(swatch_rgba[0], 0.2f, 1e-4f);
    EXPECT_NEAR(swatch_rgba[1], 0.4f, 1e-4f);
    EXPECT_NEAR(swatch_rgba[2], 0.6f, 1e-4f);
    EXPECT_NEAR(swatch_rgba[3], 0.8f, 1e-4f);

    // 3. Reopen Color Picker, mutate via SV drag, click Cancel button -> reverts caller rgba on next frame
    ctx.mouse_x = 160; ctx.mouse_y = 72;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runControls(nullptr, nullptr);
    ctx.mouse_down = false; ctx.mouse_released = true;
    runControls(nullptr, nullptr);
    ASSERT_TRUE(ctx.color_picker.open);

    ctx.mouse_x = pr.x + 110; ctx.mouse_y = pr.y + 20;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runControls(nullptr, nullptr);
    ctx.mouse_down = false; ctx.mouse_released = true;
    runControls(nullptr, nullptr);
    EXPECT_TRUE(std::fabs(swatch_rgba[0] - 0.2f) > 0.05f || std::fabs(swatch_rgba[1] - 0.4f) > 0.05f);

    int cbtn_x = 0, cbtn_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Cancel", true, &cbtn_x, &cbtn_y));
    ctx.mouse_x = cbtn_x; ctx.mouse_y = cbtn_y;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runControls(nullptr, nullptr);
    ctx.mouse_down = false; ctx.mouse_released = true;
    runControls(nullptr, nullptr);
    EXPECT_FALSE(ctx.color_picker.open);
    runControls(&chg, &fin);
    EXPECT_NEAR(swatch_rgba[0], 0.2f, 1e-4f);
    EXPECT_NEAR(swatch_rgba[1], 0.4f, 1e-4f);
    EXPECT_NEAR(swatch_rgba[2], 0.6f, 1e-4f);
    EXPECT_NEAR(swatch_rgba[3], 0.8f, 1e-4f);
}

UTEST(hud_editor_ux, LegacyFallbackTemplateGuard)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;

    // Legacy non-native .hud file
    vfs.preset_read_path = "huds/legacy_custom.hud";
    vfs.preset_read_data = "// legacy script\nsetAlign 1 3\nsetCursor 0 #HEIGHT\n";

    MockSaveCallbackState save_cb;
    hud_editor_t *ed = HudEditor_Create(&host, "legacy_custom", false, MockOnSaveCb, &save_cb, false);
    ASSERT_TRUE(ed != nullptr);
    EXPECT_TRUE(HudEditor_IsLoadedAsTemplate(ed));
    EXPECT_STREQ(HudEditor_GetProfileName(ed), "");

    char err[128] = { 0 };
    EXPECT_FALSE(HudEditor_Save(ed, err, sizeof(err)));
    EXPECT_TRUE(vfs.last_written_path.empty());
    EXPECT_EQ(save_cb.calls, 0);

    // SaveAs writes new file, clears loaded_as_template, updates profile name
    EXPECT_TRUE(HudEditor_SaveAs(ed, "migrated_custom", err, sizeof(err), true));
    EXPECT_FALSE(HudEditor_IsLoadedAsTemplate(ed));
    EXPECT_STREQ(HudEditor_GetProfileName(ed), "migrated_custom");
    EXPECT_STREQ(vfs.last_written_path.c_str(), "huds/migrated_custom.hud");
    EXPECT_EQ(save_cb.calls, 1);
    EXPECT_STREQ(save_cb.last_name.c_str(), "migrated_custom");
    EXPECT_TRUE(save_cb.last_equip);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, CoordinatePreservingUnitConversionAndAnchorPivotParent)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;

    vfs.preset_read_path = "huds/default.hud";
    vfs.preset_read_data =
        "hud \"CoordTest\"\n"
        "{\n"
        "    safe_aspect 16:9; safe_margin 6\n"
        "    widget parent_box { type custom_box; safe_area 1; anchor center middle; pivot center middle; pos 20 -10; size 160 90; }\n"
        "    widget target { type health; safe_area 1; anchor left bottom; pivot left bottom; pos 24 -18; size 80 16; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "default", true);
    ASSERT_TRUE(ed != nullptr);

    // Render once at 3440x1440 (ultrawide where safe_area != full screen!) to establish viewport
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 3440; state.cur_scissor.h = 1440;
    HudEditor_Render(ed, 3440, 1440, 1000u, true);

    const hud_widget_t &orig = HudEditor_GetProfile(ed)->widgets[1];
    const int orig_x = orig.resolved_x;
    const int orig_y = orig.resolved_y;
    const int orig_w = orig.resolved_w;
    const int orig_h = orig.resolved_h;
    ASSERT_GT(orig_w, 0);
    ASSERT_GT(orig_h, 0);

    // 1. Unit conversions: hu -> % -> px -> hu for X, Y, W, H
    const hud_unit_t units[3] = { HUD_UNIT_PCT, HUD_UNIT_PX, HUD_UNIT_HU };
    for (int u = 0; u < 3; ++u) {
        EXPECT_TRUE(HudEditor_ConvertWidgetDimUnit(ed, 1, true,  false, units[u]));
        EXPECT_TRUE(HudEditor_ConvertWidgetDimUnit(ed, 1, false, false, units[u]));
        EXPECT_TRUE(HudEditor_ConvertWidgetDimUnit(ed, 1, true,  true,  units[u]));
        EXPECT_TRUE(HudEditor_ConvertWidgetDimUnit(ed, 1, false, true,  units[u]));
        const hud_widget_t &cur = HudEditor_GetProfile(ed)->widgets[1];
        EXPECT_LE(std::abs(cur.resolved_x - orig_x), 1);
        EXPECT_LE(std::abs(cur.resolved_y - orig_y), 1);
        EXPECT_LE(std::abs(cur.resolved_w - orig_w), 1);
        EXPECT_LE(std::abs(cur.resolved_h - orig_h), 1);
    }

    // 2. Anchor, Pivot, and safe_area toggles with preserve_screen_pos = true
    const hud_anchor_h_t ah_list[3] = { HUD_ANCHOR_LEFT, HUD_ANCHOR_CENTER, HUD_ANCHOR_RIGHT };
    const hud_anchor_v_t av_list[3] = { HUD_ANCHOR_TOP, HUD_ANCHOR_MIDDLE, HUD_ANCHOR_BOTTOM };
    for (int sa = 0; sa < 2; ++sa) {
        for (int a = 0; a < 3; ++a) {
            EXPECT_TRUE(HudEditor_SetWidgetAnchorPivotSafeArea(
                ed, 1, ah_list[a], av_list[(a + 1) % 3],
                ah_list[(a + 2) % 3], av_list[a], (sa == 0), true));
            const hud_widget_t &cur = HudEditor_GetProfile(ed)->widgets[1];
            EXPECT_LE(std::abs(cur.resolved_x - orig_x), 1);
            EXPECT_LE(std::abs(cur.resolved_y - orig_y), 1);
            EXPECT_LE(std::abs(cur.resolved_w - orig_w), 1);
            EXPECT_LE(std::abs(cur.resolved_h - orig_h), 1);
        }
    }

    // 3. Parent change to "parent_box" and back to "" with preserve_screen_pos = true
    EXPECT_TRUE(HudEditor_SetWidgetParent(ed, 1, "parent_box", true));
    EXPECT_STREQ(HudEditor_GetProfile(ed)->widgets[1].parent_id, "parent_box");
    EXPECT_LE(std::abs(HudEditor_GetProfile(ed)->widgets[1].resolved_x - orig_x), 1);
    EXPECT_LE(std::abs(HudEditor_GetProfile(ed)->widgets[1].resolved_y - orig_y), 1);

    EXPECT_TRUE(HudEditor_SetWidgetParent(ed, 1, "", true));
    EXPECT_STREQ(HudEditor_GetProfile(ed)->widgets[1].parent_id, "");
    EXPECT_LE(std::abs(HudEditor_GetProfile(ed)->widgets[1].resolved_x - orig_x), 1);
    EXPECT_LE(std::abs(HudEditor_GetProfile(ed)->widgets[1].resolved_y - orig_y), 1);

    // Self-parenting must be rejected
    EXPECT_FALSE(HudEditor_SetWidgetParent(ed, 1, "target", true));

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, DirtyCloseConfirmFlowAndMultiSelectColorRulesUndoRedo)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"MyHud\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget w1 { type health; anchor left top; pivot left top; pos 40 40; size 60 20; }\n"
        "    widget w2 { type armor;  anchor left top; pivot left top; pos 120 70; size 40 20; }\n"
        "    widget w3 { type ammo;   anchor left top; pivot left top; pos 200 100; size 50 20; }\n"
        "}\n";

    MockSaveCallbackState save_cb;
    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", true, MockOnSaveCb, &save_cb);
    ASSERT_TRUE(ed != nullptr);
    HudEditor_SetFitMode(ed, false); // 100% mode so canvas coords == screen coords

    unsigned int t = 1000u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, true);
    t += 16u;

    // 1. Marquee select all 3 widgets on canvas (start below toolbar+banner at y=55)
    HudEditor_MouseMove(ed, 20, 55);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, true);
    t += 16u;
    HudEditor_MouseMove(ed, 520, 260);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, true);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, true);
    t += 16u;

    int hdr_x = 0, hdr_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "3 widgets selected", true, &hdr_x, &hdr_y));

    const float orig_w2_x = HudEditor_GetProfile(ed)->widgets[1].x.value;
    const float orig_w3_x = HudEditor_GetProfile(ed)->widgets[2].x.value;

    // Click Align Left ("L") -> aligns w2 & w3 left edge to w1
    int lx = 0, ly = 0;
    ASSERT_TRUE(FindMockTextPos(state, "L", true, &lx, &ly));
    EditorClickAt(ed, state, 1280, 720, lx, ly, t, true);
    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[1].resolved_x, HudEditor_GetProfile(ed)->widgets[0].resolved_x);
    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[2].resolved_x, HudEditor_GetProfile(ed)->widgets[0].resolved_x);
    EXPECT_TRUE(HudEditor_IsDirty(ed));

    // Undo restores original positions cleanly; Redo re-aligns
    EXPECT_TRUE(HudEditor_Undo(ed));
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[1].x.value, orig_w2_x, 1e-4f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[2].x.value, orig_w3_x, 1e-4f);
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_TRUE(HudEditor_Redo(ed));
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[1].x.value, HudEditor_GetProfile(ed)->widgets[0].x.value, 1e-4f);

    // Undo back to original spread, then click "Dist H" (Distribute Horizontal)
    EXPECT_TRUE(HudEditor_Undo(ed));
    int dhx = 0, dhy = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Dist H", true, &dhx, &dhy));
    EditorClickAt(ed, state, 1280, 720, dhx, dhy, t, true);
    const hud_profile_t *dp = HudEditor_GetProfile(ed);
    const int gap1 = dp->widgets[1].resolved_x - (dp->widgets[0].resolved_x + dp->widgets[0].resolved_w);
    const int gap2 = dp->widgets[2].resolved_x - (dp->widgets[1].resolved_x + dp->widgets[1].resolved_w);
    EXPECT_LE(std::abs(gap1 - gap2), 1);

    // Undo Distribute H
    EXPECT_TRUE(HudEditor_Undo(ed));
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[1].x.value, orig_w2_x, 1e-4f);

    // 2. Color Rules reorder & override_bg Undo/Redo integrity
    hud_widget_t &w0 = HudEditor_GetMutableProfile(ed)->widgets[0];
    w0.style.num_rules = 2;
    std::memset(w0.style.rules, 0, sizeof(w0.style.rules));
    w0.style.rules[0].stat_id = HUD_STAT_HEALTH;
    w0.style.rules[0].op = RULE_LE;
    w0.style.rules[0].threshold = 25.0f;
    w0.style.rules[0].override_fg = true;
    w0.style.rules[0].fg_color[0] = 1.0f; w0.style.rules[0].fg_color[3] = 1.0f;

    w0.style.rules[1].stat_id = HUD_STAT_HEALTH;
    w0.style.rules[1].op = RULE_GT;
    w0.style.rules[1].threshold = 100.0f;
    w0.style.rules[1].override_bg = true;
    w0.style.rules[1].bg_color[1] = 0.8f; w0.style.rules[1].bg_color[3] = 0.9f;
    HudEditor_PushUndoSnapshot(ed);

    // Reorder rules (swap 0 <-> 1) and push snapshot
    const hud_color_rule_t tmp_rule = HudEditor_GetProfile(ed)->widgets[0].style.rules[0];
    HudEditor_GetMutableProfile(ed)->widgets[0].style.rules[0] = HudEditor_GetProfile(ed)->widgets[0].style.rules[1];
    HudEditor_GetMutableProfile(ed)->widgets[0].style.rules[1] = tmp_rule;
    HudEditor_PushUndoSnapshot(ed);

    EXPECT_TRUE(HudEditor_GetProfile(ed)->widgets[0].style.rules[0].override_bg);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.rules[0].threshold, 100.0f, 1e-4f);

    EXPECT_TRUE(HudEditor_Undo(ed));
    EXPECT_FALSE(HudEditor_GetProfile(ed)->widgets[0].style.rules[0].override_bg);
    EXPECT_TRUE(HudEditor_GetProfile(ed)->widgets[0].style.rules[1].override_bg);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.rules[1].bg_color[1], 0.8f, 1e-4f);

    EXPECT_TRUE(HudEditor_Redo(ed));
    EXPECT_TRUE(HudEditor_GetProfile(ed)->widgets[0].style.rules[0].override_bg);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.rules[0].bg_color[1], 0.8f, 1e-4f);

    // 3. Dirty confirmation modal: Escape -> Save & Close writes file and closes
    EXPECT_TRUE(HudEditor_IsDirty(ed));
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true));
    EXPECT_TRUE(HudEditor_GetDirtyConfirmOpen(ed));
    EXPECT_FALSE(HudEditor_IsCloseRequested(ed));
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, true);
    t += 16u;

    int sc_x = 0, sc_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Save & Close", true, &sc_x, &sc_y));
    EditorClickAt(ed, state, 1280, 720, sc_x, sc_y, t, true);
    EXPECT_FALSE(HudEditor_GetDirtyConfirmOpen(ed));
    EXPECT_TRUE(HudEditor_IsCloseRequested(ed));
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_EQ(save_cb.calls, 1);
    EXPECT_STREQ(vfs.last_written_path.c_str(), "huds/my_hud.hud");

    HudEditor_Destroy(ed);

    // 4. Dirty confirmation modal: Discard closes without saving
    hud_editor_t *ed2 = HudEditor_Create(&host, "my_hud", true, MockOnSaveCb, &save_cb);
    ASSERT_TRUE(ed2 != nullptr);
    HudEditor_GetMutableProfile(ed2)->widgets[0].x.value += 10.0f;
    HudEditor_PushUndoSnapshot(ed2);
    EXPECT_TRUE(HudEditor_KeyEvent(ed2, HUD_ED_KEY_ESCAPE, true));
    EXPECT_TRUE(HudEditor_GetDirtyConfirmOpen(ed2));
    state.ClearDraws();
    HudEditor_Render(ed2, 1280, 720, t, true);
    t += 16u;
    int disc_x = 0, disc_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Discard", true, &disc_x, &disc_y));
    EditorClickAt(ed2, state, 1280, 720, disc_x, disc_y, t, true);
    EXPECT_FALSE(HudEditor_GetDirtyConfirmOpen(ed2));
    EXPECT_TRUE(HudEditor_IsCloseRequested(ed2));
    EXPECT_EQ(save_cb.calls, 1); // no additional save

    HudEditor_Destroy(ed2);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, NestedScrollWheelIsolationAndScrollbarDrag)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    hud_ui_ctx_t ctx;
    HudUiInit(&ctx, &host);
    qfontface_s *font = MockRegisterFont("default", 0, 14);
    qfontface_s *font_b = MockRegisterFont("default", 2, 14);

    const hud_rect_t outer_r = { 20, 20, 300, 300 };
    const hud_rect_t inner_r = { 30, 40, 240, 150 };
    float outer_scroll = 0.0f;
    float inner_scroll = 0.0f;

    auto renderNested = [&]() {
        HudUiBeginFrame(&ctx, 1280, 720, 1000u, font, font_b);
        if (HudUiBeginScrollArea(&ctx, HudUiHashId("outer_sc"), outer_r, &outer_scroll, 800.0f)) {
            if (HudUiBeginScrollArea(&ctx, HudUiHashId("inner_sc"), inner_r, &inner_scroll, 450.0f)) {
                HudUiEndScrollArea(&ctx, inner_r, &inner_scroll, 450.0f);
            }
            HudUiEndScrollArea(&ctx, outer_r, &outer_scroll, 800.0f);
        }
        HudUiEndFrame(&ctx);
        EXPECT_EQ(HudGetScissorStackDepth(), 0);
    };

    // 1. Wheel inside inner scroll area must scroll ONLY inner (outer_scroll remains 0)
    ctx.mouse_x = 100; ctx.mouse_y = 100;
    ctx.wheel_delta = -2;
    renderNested();
    EXPECT_GT(inner_scroll, 0.0f);
    EXPECT_NEAR(outer_scroll, 0.0f, 1e-6f);

    // 2. Wheel inside outer but outside inner scrolls outer without changing inner
    const float saved_inner = inner_scroll;
    ctx.mouse_x = 100; ctx.mouse_y = 240;
    ctx.wheel_delta = -2;
    renderNested();
    EXPECT_GT(outer_scroll, 0.0f);
    EXPECT_NEAR(inner_scroll, saved_inner, 1e-6f);

    // 3. Interactive scrollbar thumb drag on inner scroll area
    inner_scroll = 0.0f;
    renderNested();
    ctx.mouse_x = inner_r.x + inner_r.w - 4;
    ctx.mouse_y = inner_r.y + 8; // inside thumb at top
    ctx.mouse_pressed = true;
    ctx.mouse_down = true;
    renderNested();

    ctx.mouse_y = inner_r.y + 68; // drag thumb down 60px
    renderNested();
    EXPECT_GT(inner_scroll, 100.0f);

    ctx.mouse_down = false;
    ctx.mouse_released = true;
    renderNested();
    EXPECT_EQ(ctx.scrollbar_drag_id, 0u);
}

UTEST(hud_editor_ux, ViewportCoordinateMappingFitAndZoomPan)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/default.hud";
    vfs.preset_read_data =
        "hud \"VpTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget clock { type clock; anchor center top; pivot center top; pos 0 2; size 48 16; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "default", false);
    ASSERT_TRUE(ed != nullptr);
    EXPECT_TRUE(HudEditor_IsFitMode(ed));

    // Render in Fit mode at 1280x720
    HudEditor_Render(ed, 1280, 720, 1000u, false);

    // Top-edge clock widget (y=2hu -> 4px in canvas) must map well below top toolbar in Fit mode
    float clock_sx = 0.0f, clock_sy = 0.0f;
    HudEditor_CanvasToScreen(ed, 640.0f, 4.0f, &clock_sx, &clock_sy);
    EXPECT_GT(clock_sy, 30.0f);
    EXPECT_LT(clock_sy, 200.0f);

    // Round-trip ScreenToCanvas <-> CanvasToScreen in Fit mode
    const float test_pts[3][2] = { { 0.0f, 0.0f }, { 640.0f, 360.0f }, { 1279.0f, 719.0f } };
    for (int i = 0; i < 3; ++i) {
        float sx = 0.0f, sy = 0.0f, cx = 0.0f, cy = 0.0f;
        HudEditor_CanvasToScreen(ed, test_pts[i][0], test_pts[i][1], &sx, &sy);
        HudEditor_ScreenToCanvas(ed, sx, sy, &cx, &cy);
        EXPECT_NEAR(cx, test_pts[i][0], 1e-3f);
        EXPECT_NEAR(cy, test_pts[i][1], 1e-3f);
    }

    // Switch to 100% mode, wheel-zoom in and middle-mouse pan
    HudEditor_SetFitMode(ed, false);
    EXPECT_FALSE(HudEditor_IsFitMode(ed));
    HudEditor_Render(ed, 1280, 720, 1016u, false);

    HudEditor_MouseMove(ed, 400, 300);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELUP, true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELUP, true);
    HudEditor_Render(ed, 1280, 720, 1032u, false);

    // Pan with middle mouse
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE3, true);
    HudEditor_Render(ed, 1280, 720, 1048u, false);
    HudEditor_MouseMove(ed, 460, 340);
    HudEditor_Render(ed, 1280, 720, 1064u, false);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE3, false);
    HudEditor_Render(ed, 1280, 720, 1080u, false);

    for (int i = 0; i < 3; ++i) {
        float sx = 0.0f, sy = 0.0f, cx = 0.0f, cy = 0.0f;
        HudEditor_CanvasToScreen(ed, test_pts[i][0], test_pts[i][1], &sx, &sy);
        HudEditor_ScreenToCanvas(ed, sx, sy, &cx, &cy);
        EXPECT_NEAR(cx, test_pts[i][0], 1e-3f);
        EXPECT_NEAR(cy, test_pts[i][1], 1e-3f);
    }

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, DropdownPopupAndModalClickThroughAndOutlinerBlurCommit)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    // 1. HudUiDropdown stays open on opening click and selects item on subsequent click
    hud_ui_ctx_t ctx;
    HudUiInit(&ctx, &host);
    qfontface_s *font = MockRegisterFont("default", 0, 14);
    qfontface_s *font_b = MockRegisterFont("default", 2, 14);
    static const char *const kDdItems[3] = { "Alpha", "Beta", "Gamma" };
    int dd_sel = 0;
    const hud_rect_t dd_r = { 20, 20, 160, 24 };
    const std::uint32_t dd_id = HudUiHashId("dd_open_test");

    auto runDd = [&]() {
        state.ClearDraws();
        HudUiBeginFrame(&ctx, 1280, 720, 1000u, font, font_b);
        bool chg = HudUiDropdown(&ctx, dd_id, dd_r, "", &dd_sel, kDdItems, 3);
        HudUiEndFrame(&ctx);
        return chg;
    };

    ctx.mouse_x = 80; ctx.mouse_y = 32;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    EXPECT_FALSE(runDd());
    EXPECT_TRUE(ctx.dropdown.open);
    ctx.mouse_down = false; ctx.mouse_released = true;
    EXPECT_FALSE(runDd());
    EXPECT_TRUE(ctx.dropdown.open);

    int beta_x = 0, beta_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Beta", true, &beta_x, &beta_y));
    ctx.mouse_x = beta_x; ctx.mouse_y = beta_y;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    EXPECT_FALSE(runDd());
    EXPECT_FALSE(ctx.dropdown.open);
    ctx.mouse_down = false; ctx.mouse_released = true;
    EXPECT_TRUE(runDd());
    EXPECT_EQ(dd_sel, 1);

    // 2. Modal click-through protection + Outliner click blur-commits focused Inspector Name ID
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"MyHud\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget w_alpha { type health; anchor left top; pivot left top; pos 40 60; size 80 30; }\n"
        "    widget w_beta  { type armor;  anchor left top; pivot left top; pos 160 60; size 80 30; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", false);
    ASSERT_TRUE(ed != nullptr);
    HudEditor_SetFitMode(ed, false);

    unsigned int t = 1000u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // Click w_alpha in Outliner
    int ox = 0, oy = 0;
    ASSERT_TRUE(FindMockTextPos(state, "w_alpha  (health)", true, &ox, &oy));
    EditorClickAt(ed, state, 1280, 720, ox + 10, oy + 4, t, false);

    // Focus Inspector "Name ID" text field (label "Name ID" is on the left, text box is on the right)
    int nid_x = 0, nid_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Name ID", false, &nid_x, &nid_y));
    EditorClickAt(ed, state, 1280, 720, nid_x + 140, nid_y + 4, t, false);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, true);
    HudEditor_KeyEvent(ed, 'a', true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, false);
    const char *renamed = "w_renamed";
    for (int i = 0; renamed[i] != '\0'; ++i) {
        HudEditor_CharEvent(ed, (wchar_t)renamed[i]);
    }
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_STREQ(HudEditor_GetProfile(ed)->widgets[0].id, "w_alpha");

    // Click w_beta row in Outliner while Name ID has focus -> commits w_renamed to widget 0!
    int bx = 0, by = 0;
    ASSERT_TRUE(FindMockTextPos(state, "w_beta  (armor)", true, &bx, &by));
    EditorClickAt(ed, state, 1280, 720, bx + 10, by + 4, t, false);
    EXPECT_STREQ(HudEditor_GetProfile(ed)->widgets[0].id, "w_renamed");
    EXPECT_TRUE(HudEditor_IsDirty(ed));

    // Open dirty confirmation modal via Escape, then click toolbar "SaveAs" behind modal -> must NOT open SaveAs
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true));
    EXPECT_TRUE(HudEditor_GetDirtyConfirmOpen(ed));
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    int sax = 0, say = 0;
    if (FindMockTextPos(state, "SaveAs", true, &sax, &say)) {
        EditorClickAt(ed, state, 1280, 720, sax, say, t, false);
    }
    EXPECT_TRUE(HudEditor_GetDirtyConfirmOpen(ed));
    EXPECT_FALSE(HudEditor_GetSaveAsOpen(ed));

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, ScrollClipIsolationAndStatusBarOverlapGuard)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 800; state.cur_scissor.h = 600;

    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"ClipTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget health { type health; anchor left bottom; pivot left bottom; pos 10 -10; size 80 16; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", false);
    ASSERT_TRUE(ed != nullptr);
    unsigned int t = 1000u;

    state.ClearDraws();
    HudEditor_Render(ed, 800, 600, t, false);
    t += 16u;

    // Select health in Outliner (deduplicated display name: "health", not "health  (health)")
    int hx = 0, hy = 0;
    ASSERT_TRUE(FindMockTextPos(state, "health", true, &hx, &hy));
    EditorClickAt(ed, state, 800, 600, hx + 10, hy + 4, t, false);
    ASSERT_TRUE(HudEditor_GetProfile(ed)->widgets[0].enabled);
    ASSERT_FALSE(HudEditor_GetProfile(ed)->widgets[0].style.use_team_color);
    ASSERT_FALSE(HudEditor_IsDirty(ed));

    // 1. At 800x600 with inspector_scroll == 0, click Status Bar [?] help button at bottom-right.
    // Even if Inspector content extends past scroll_r bottom into status bar Y, [?] must open Help
    // without toggling clipped Inspector controls (e.g. use_team_color).
    const float raw_s = 600.0f / 1080.0f;
    const float s = (raw_s < 0.78f) ? 0.78f : ((raw_s > 1.85f) ? 1.85f : raw_s);
    const int status_h = (int)std::lroundf(22.0f * s);
    const int pad = (int)std::lroundf(6.0f * s);
    const int btn_sz = status_h - 4;
    const int help_x = 800 - pad - btn_sz / 2;
    const int help_y = 600 - status_h + 2 + btn_sz / 2;
    EditorClickAt(ed, state, 800, 600, help_x, help_y, t, false);

    int help_hdr_x = 0, help_hdr_y = 0;
    EXPECT_TRUE(FindMockTextPos(state, "HUD Editor Shortcuts", true, &help_hdr_x, &help_hdr_y));
    EXPECT_FALSE(HudEditor_GetProfile(ed)->widgets[0].style.use_team_color);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    // Close Help modal via Escape
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true));
    EXPECT_FALSE(HudEditor_IsCloseRequested(ed));
    state.ClearDraws();
    HudEditor_Render(ed, 800, 600, t, false);
    t += 16u;

    // 2. Scroll Inspector down so "Enabled" (w_en) is scrolled UP into Outliner Y range, then click
    // its clipped coordinates -> must NOT toggle w0.enabled or dirty profile.
    HudEditor_MouseMove(ed, 660, 400);
    for (int i = 0; i < 6; ++i) {
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
        state.ClearDraws();
        HudEditor_Render(ed, 800, 600, t, false);
        t += 16u;
    }

    int en_x = 0, en_y = 0;
    if (FindMockTextPos(state, "Enabled", true, &en_x, &en_y)) {
        // Click at Enabled's unclipped draw coords (which now lie above insp_scroll top, inside Outliner/tabs)
        EditorClickAt(ed, state, 800, 600, en_x + 4, en_y + 4, t, false);
    } else {
        // Fallback: click inside Outliner Y range above Inspector top
        EditorClickAt(ed, state, 800, 600, 580, 140, t, false);
    }
    EXPECT_TRUE(HudEditor_GetProfile(ed)->widgets[0].enabled);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, ColorPickerHexBlurDoesNotOverwriteRgbaBarTap)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    hud_ui_ctx_t ctx;
    HudUiInit(&ctx, &host);
    qfontface_s *font = MockRegisterFont("default", 0, 14);
    qfontface_s *font_b = MockRegisterFont("default", 2, 14);

    float swatch_rgba[4] = { 0.8f, 0.2f, 0.2f, 1.0f };
    const hud_rect_t sw_r = { 20, 60, 220, 24 };
    const std::uint32_t sw_id = HudUiHashId("sw_hex_blur_test");

    auto runSwatch = [&]() {
        state.ClearDraws();
        HudUiBeginFrame(&ctx, 1280, 720, 1000u, font, font_b);
        HudUiColorSwatch(&ctx, sw_id, sw_r, "Color", swatch_rgba);
        HudUiEndFrame(&ctx);
    };

    // Open color picker
    ctx.mouse_x = 160; ctx.mouse_y = 72;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runSwatch();
    ctx.mouse_down = false; ctx.mouse_released = true;
    runSwatch();
    ASSERT_TRUE(ctx.color_picker.open);

    // Click Hex input and type "#00FF00FF" WITHOUT pressing Enter
    int hex_x = 0, hex_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Hex", true, &hex_x, &hex_y));
    ctx.mouse_x = hex_x + 90; ctx.mouse_y = hex_y + 4;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runSwatch();
    ctx.mouse_down = false; ctx.mouse_released = true;
    runSwatch();
    EXPECT_TRUE(HudUiHasTextFocus(&ctx));

    ctx.ctrl_down = true; ctx.last_key = 'a';
    runSwatch();
    ctx.ctrl_down = false;
    const char *green_hex = "#00FF00FF";
    for (int i = 0; green_hex[i] != '\0'; ++i) {
        ctx.typed_chars[i] = green_hex[i];
    }
    ctx.num_typed_chars = (int)std::strlen(green_hex);
    runSwatch();
    EXPECT_STREQ(ctx.edit_buf, "#00FF00FF");

    // Tap Blue RGBA bar (near right end so B > 0.7): mouse_pressed on frame N, mouse_released on frame N+1
    int b_x = 0, b_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "B:", false, &b_x, &b_y));
    ctx.mouse_x = ctx.color_picker.popup_rect.x + ctx.color_picker.popup_rect.w - 16;
    ctx.mouse_y = b_y + 4;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runSwatch();
    ctx.mouse_down = false; ctx.mouse_released = true;
    runSwatch();

    // Blue tap must win (must NOT be overwritten by "#00FF00FF" blur)
    EXPECT_GT(ctx.color_picker.rgba[2], 0.5f);
    EXPECT_LT(ctx.color_picker.rgba[1], 0.5f);
    EXPECT_GT(swatch_rgba[2], 0.5f);
    EXPECT_LT(swatch_rgba[1], 0.5f);
    EXPECT_TRUE(std::strcmp(ctx.color_picker.hex_buf, "#00FF00FF") != 0);
}

UTEST(hud_editor_ux, PreviewGetScissorZeroRectPreservedInFitMode)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;

    vfs.preset_read_path = "huds/default.hud";
    vfs.preset_read_data =
        "hud \"ScissorZeroTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget chat { type chat; anchor left bottom; pivot left bottom; pos 10 -40; size 180 60; }\n"
        "    widget zoom { type zoom; safe_area 0; pos 0px 0px; size 100% 100%; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "default", false);
    ASSERT_TRUE(ed != nullptr);
    HudEditor_SetFitMode(ed, true);

    // Render with a 0x0 screen scissor -> must stay balanced and never expand 0x0 into 1x1
    state.cur_scissor.x = 200; state.cur_scissor.y = 200; state.cur_scissor.w = 0; state.cur_scissor.h = 0;
    state.ClearDraws();
    HudResetScissorStack();
    HudEditor_Render(ed, 1280, 720, 1000u, false);
    EXPECT_EQ(HudGetScissorStackDepth(), 0);
    for (std::size_t i = 0; i < state.set_scissors.size(); ++i) {
        EXPECT_FALSE(state.set_scissors[i].w == 1 && state.set_scissors[i].h == 1);
    }

    // Also render with normal screen scissor and verify Fit mode HUD_W_CHAT / HUD_W_ZOOM scissor depth == 0
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, 1016u, false);
    EXPECT_EQ(HudGetScissorStackDepth(), 0);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, WidgetDisplayNameDedupAndGametypePresetFiltering)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/default.hud";
    vfs.preset_read_data =
        "hud \"GametypeFilterTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget health            { type health;            vis playing chasing !race !postmatch;           pos 10 10; size 60 20; }\n"
        "    widget top_bar           { type custom_icon;       vis team !race !tutorial !postmatch;            pos 10 450; size 80 20; }\n"
        "    widget weapon_bar        { type weapon_bar;        vis playing chasing !race !instagib !postmatch; pos 10 40; size 120 20; }\n"
        "    widget clock             { type clock;             vis !tutorial !postmatch;                       pos 10 70; size 60 20; }\n"
        "    widget scores_team       { type scores_team;       vis team !race !tutorial !postmatch;            pos 10 100; size 80 20; }\n"
        "    widget scores_individual { type scores_individual; vis ffa !race !tutorial !postmatch;             pos 10 130; size 80 20; }\n"
        "    widget team_info         { type team_info;         vis team !race !tutorial !postmatch;            pos 10 160; size 80 40; }\n"
        "    widget teammates         { type teammates;         vis team !race !tutorial !scoreboard !postmatch; pos 10 210; size 80 20; }\n"
        "    widget item_timers       { type item_timers;       vis !race !tutorial !postmatch;                 pos 10 240; size 80 40; }\n"
        "    widget powerups          { type powerups;          vis playing chasing !race !postmatch;           pos 10 290; size 60 20; }\n"
        "    widget pickup            { type pickup;            vis playing chasing !race !postmatch;           pos 10 320; size 60 20; }\n"
        "    widget race_timers       { type race_timers;       vis race !postmatch;                            pos 10 350; size 80 30; }\n"
        "    widget chasing           { type chasing;           vis chasing !postmatch;                         pos 10 390; size 80 20; }\n"
        "    widget help_message      { type help_message;      vis !scoreboard !postmatch;                     pos 10 420; size 80 20; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "default", false);
    ASSERT_TRUE(ed != nullptr);

    // 1. Display name deduplication: "health" omits "(health)", while "top_bar" keeps "(custom_icon)"
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, 1000u, false);
    int tx = 0, ty = 0;
    EXPECT_TRUE(FindMockTextPos(state, "health", true, &tx, &ty));
    EXPECT_FALSE(FindMockTextPos(state, "health  (health)", true, &tx, &ty));
    EXPECT_FALSE(FindMockTextPos(state, "health (health)", true, &tx, &ty));
    EXPECT_TRUE(FindMockTextPos(state, "top_bar  (custom_icon)", true, &tx, &ty));

    // Scroll Outliner or filter for top_bar to verify custom widget keeps its type subtitle
    const hud_profile_t *prof = HudEditor_GetProfile(ed);
    ASSERT_EQ(prof->num_widgets, 14);
    auto findIdx = [&](const char *id) -> int {
        for (int i = 0; i < prof->num_widgets; ++i) {
            if (std::strcmp(prof->widgets[i].id, id) == 0) return i;
        }
        return -1;
    };
    const int idx_health = findIdx("health");
    const int idx_wbar   = findIdx("weapon_bar");
    const int idx_clock  = findIdx("clock");
    const int idx_steam  = findIdx("scores_team");
    const int idx_sind   = findIdx("scores_individual");
    const int idx_tinfo  = findIdx("team_info");
    const int idx_tmates = findIdx("teammates");
    const int idx_itim   = findIdx("item_timers");
    const int idx_pwr    = findIdx("powerups");
    const int idx_pick   = findIdx("pickup");
    const int idx_race   = findIdx("race_timers");
    const int idx_chase  = findIdx("chasing");
    const int idx_help   = findIdx("help_message");
    const int idx_topbar = findIdx("top_bar");
    ASSERT_GE(idx_topbar, 0);

    // 2. TDM (HUD_MOCK_PLAYING)
    HudEditor_SetMockPreset(ed, HUD_MOCK_PLAYING);
    EXPECT_EQ(HudEditor_GetMockPreset(ed), HUD_MOCK_PLAYING);
    EXPECT_TRUE(prof->widgets[idx_health].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_steam].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_sind].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_race].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_chase].resolved_visible);

    // 3. FFA: team widgets hidden, scores_individual visible
    HudEditor_SetMockPreset(ed, HUD_MOCK_FFA);
    EXPECT_FALSE(prof->widgets[idx_steam].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_tinfo].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_tmates].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_topbar].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_sind].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_health].resolved_visible);

    // 4. Duel: both scores_team and scores_individual visible; team_info/teammates/powerups draw 0
    HudEditor_SetMockPreset(ed, HUD_MOCK_DUEL);
    EXPECT_TRUE(prof->widgets[idx_steam].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_sind].resolved_visible);
    {
        std::unique_ptr<hud_telemetry_t> duel_t(new hud_telemetry_t);
        HudTelemetryMakeMock(duel_t.get(), HUD_MOCK_DUEL, 12345u);
        const hud_viewport_t vp = HudComputeViewport(1280, 720, 1.0f);
        std::unique_ptr<hud_profile_t> single(new hud_profile_t);
        InitSingleWidgetProfile(single.get(), HUD_W_TEAMMATES, "teammates", 10.0f, 10.0f, 80.0f, 20.0f);
        state.ClearDraws();
        HudDrawFrame(&host, single.get(), &vp, duel_t.get());
        EXPECT_EQ((int)state.pics.size(), 0);
        EXPECT_EQ((int)state.texts.size(), 0);

        InitSingleWidgetProfile(single.get(), HUD_W_TEAM_INFO, "team_info", 10.0f, 10.0f, 80.0f, 40.0f);
        state.ClearDraws();
        HudDrawFrame(&host, single.get(), &vp, duel_t.get());
        EXPECT_EQ((int)state.pics.size(), 0);
        EXPECT_EQ((int)state.texts.size(), 0);

        InitSingleWidgetProfile(single.get(), HUD_W_POWERUPS, "powerups", 10.0f, 10.0f, 60.0f, 20.0f);
        state.ClearDraws();
        HudDrawFrame(&host, single.get(), &vp, duel_t.get());
        EXPECT_EQ((int)state.pics.size(), 0);
        EXPECT_EQ((int)state.texts.size(), 0);
    }

    // 5. CA: team widgets visible; item_timers/pickup/powerups draw 0
    HudEditor_SetMockPreset(ed, HUD_MOCK_CA);
    EXPECT_TRUE(prof->widgets[idx_steam].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_tinfo].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_sind].resolved_visible);
    {
        std::unique_ptr<hud_telemetry_t> ca_t(new hud_telemetry_t);
        HudTelemetryMakeMock(ca_t.get(), HUD_MOCK_CA, 12345u);
        const hud_viewport_t vp = HudComputeViewport(1280, 720, 1.0f);
        std::unique_ptr<hud_profile_t> single(new hud_profile_t);
        InitSingleWidgetProfile(single.get(), HUD_W_ITEM_TIMERS, "item_timers", 10.0f, 10.0f, 80.0f, 40.0f);
        state.ClearDraws();
        HudDrawFrame(&host, single.get(), &vp, ca_t.get());
        EXPECT_EQ((int)state.pics.size(), 0);
        EXPECT_EQ((int)state.texts.size(), 0);

        InitSingleWidgetProfile(single.get(), HUD_W_PICKUP, "pickup", 10.0f, 10.0f, 80.0f, 20.0f);
        state.ClearDraws();
        HudDrawFrame(&host, single.get(), &vp, ca_t.get());
        EXPECT_EQ((int)state.pics.size(), 0);
        EXPECT_EQ((int)state.texts.size(), 0);
    }

    // 6. Race: race_timers visible; combat/scores/team/item_timers hidden
    HudEditor_SetMockPreset(ed, HUD_MOCK_RACE);
    EXPECT_TRUE(prof->widgets[idx_race].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_health].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_steam].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_sind].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_itim].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_pwr].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_pick].resolved_visible);

    // 7. Instagib: weapon_bar hidden
    HudEditor_SetMockPreset(ed, HUD_MOCK_INSTAGIB);
    EXPECT_FALSE(prof->widgets[idx_wbar].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_health].resolved_visible);

    // 8. Tutorial: clock/scores/item_timers hidden; help_message & health visible
    HudEditor_SetMockPreset(ed, HUD_MOCK_TUTORIAL);
    EXPECT_FALSE(prof->widgets[idx_clock].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_steam].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_sind].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_itim].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_help].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_health].resolved_visible);

    // 9. Free-Cam Spec: POV widgets (health, weapon_bar, chasing) hidden; clock/scores_team/item_timers visible
    HudEditor_SetMockPreset(ed, HUD_MOCK_FREE_SPEC);
    EXPECT_FALSE(prof->widgets[idx_health].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_wbar].resolved_visible);
    EXPECT_FALSE(prof->widgets[idx_chase].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_clock].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_steam].resolved_visible);
    EXPECT_TRUE(prof->widgets[idx_itim].resolved_visible);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, CanvasClickScrollsOutlinerPreviewEyeAndAllFullRender)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/default.hud";
    vfs.preset_read_data =
        "hud \"PreviewEyeTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget health      { type health;      vis playing chasing !race !postmatch; pos 20 60;  size 80 24; }\n"
        "    widget race_timers { type race_timers; vis race !postmatch;                  pos 20 110; size 100 32; }\n"
        "    widget zoom        { type zoom;        safe_area 0; pos 0px 0px; size 100% 100%; }\n"
        "    widget box01       { type custom_box;  pos 140 60;  size 24 16; }\n"
        "    widget box02       { type custom_box;  pos 170 60;  size 24 16; }\n"
        "    widget box03       { type custom_box;  pos 200 60;  size 24 16; }\n"
        "    widget box04       { type custom_box;  pos 230 60;  size 24 16; }\n"
        "    widget box05       { type custom_box;  pos 260 60;  size 24 16; }\n"
        "    widget box06       { type custom_box;  pos 290 60;  size 24 16; }\n"
        "    widget box07       { type custom_box;  pos 320 60;  size 24 16; }\n"
        "    widget box08       { type custom_box;  pos 350 60;  size 24 16; }\n"
        "    widget box09       { type custom_box;  pos 380 60;  size 24 16; }\n"
        "    widget box10       { type custom_box;  pos 410 60;  size 24 16; }\n"
        "    widget box11       { type custom_box;  pos 440 60;  size 24 16; }\n"
        "    widget box12       { type custom_box;  pos 470 60;  size 24 16; }\n"
        "    widget target_box  { type custom_box;  pos 140 160; size 60 28; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "default", false);
    ASSERT_TRUE(ed != nullptr);
    HudEditor_SetFitMode(ed, false);

    unsigned int t = 1000u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // 1. target_box (index 15) starts scrolled below the visible Outliner list
    int tx = 0, ty = 0;
    EXPECT_FALSE(FindMockTextPos(state, "target_box  (custom_box)", true, &tx, &ty));

    // Click target_box directly on the Canvas -> selects it AND auto-scrolls Outliner into view!
    const hud_profile_t *prof = HudEditor_GetProfile(ed);
    const hud_widget_t &tb = prof->widgets[15];
    float bsx = 0.0f, bsy = 0.0f;
    HudEditor_CanvasToScreen(ed, (float)(tb.resolved_x + tb.resolved_w / 2),
                             (float)(tb.resolved_y + tb.resolved_h / 2), &bsx, &bsy);
    EditorClickAt(ed, state, 1280, 720, (int)bsx, (int)bsy, t, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_TRUE(FindMockTextPos(state, "target_box  (custom_box)", true, &tx, &ty));
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    // 2. Switch to Race: health is hidden by gametype, clicking health's Outliner eye force-shows it
    // without mutating saved w.enabled or marking profile dirty, and renders health ("125") on Canvas!
    HudEditor_SetMockPreset(ed, HUD_MOCK_RACE);
    // Scroll Outliner back to top by clicking health's position after resetting via Tab or scrolling
    HudEditor_MouseMove(ed, 1100, 140);
    for (int i = 0; i < 12; ++i) {
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELUP, true);
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
    }
    int hx = 0, hy = 0;
    ASSERT_TRUE(FindMockTextPos(state, "health", true, &hx, &hy));
    EXPECT_FALSE(HasTextContaining(state, "125"));

    // Compute health's Outliner eye button X (panel right edge - pad - scrollbar - lock - eye)
    const float s = (720.0f / 1080.0f < 0.78f) ? 0.78f : (720.0f / 1080.0f);
    const int pad = (int)std::lroundf(6.0f * s);
    const int tog_w = (int)std::lroundf(20.0f * s);
    const int eye_cx = 1280 - pad - 1 - 9 - 2 - tog_w - 2 - tog_w / 2;
    EditorClickAt(ed, state, 1280, 720, eye_cx, hy + 4, t, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    EXPECT_TRUE(HasTextContaining(state, "125"));
    EXPECT_TRUE(prof->widgets[0].enabled);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    // Switching back to TDM resets preview override cleanly
    HudEditor_SetMockPreset(ed, HUD_MOCK_PLAYING);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_TRUE(HasTextContaining(state, "125"));
    EXPECT_FALSE(HasTextContaining(state, "00:24.8")); // race_timers hidden in TDM

    // 3. Clicking health's eye in TDM hides it in editor preview WITHOUT mutating w.enabled or dirty
    ASSERT_TRUE(FindMockTextPos(state, "health", true, &hx, &hy));
    EditorClickAt(ed, state, 1280, 720, eye_cx, hy + 4, t, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_FALSE(HasTextContaining(state, "125"));
    EXPECT_TRUE(prof->widgets[0].enabled);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    // 4. Toggling "All" renders full preview graphics for gametype-hidden race_timers ("00:24.8")
    // without flooding the screen with HUD_W_ZOOM ("gfx/hud/zoom")
    int all_x = 0, all_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "All", true, &all_x, &all_y));
    EditorClickAt(ed, state, 1280, 720, all_x, all_y, t, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_TRUE(HasTextContaining(state, "00:24.8"));
    bool drew_zoom = false;
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        if (state.pics[i].shader_name.find("zoom") != std::string::npos) {
            drew_zoom = true;
            break;
        }
    }
    EXPECT_FALSE(drew_zoom);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, ShadowColorStripCustomTokensThemeAndOverrideHints)
{
    // 1. HudStripColorCodes strips ^0..^9 and unescapes ^^ -> ^
    {
        char out[64];
        HudStripColorCodes("^7PlayerOne: ^2gl hf ^^5", out, sizeof(out));
        EXPECT_STREQ(out, "PlayerOne: gl hf ^5");
        HudStripColorCodes("^1Red^9Nine^XKeep", out, sizeof(out));
        EXPECT_STREQ(out, "RedNine^XKeep");
    }

    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1280, 720, 1.0f);

    // 2. HudDrawText shadow pass strips Quake color codes while foreground keeps them
    {
        qfontface_s *font = MockRegisterFont("default", 0, 14);
        const float fg[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        const float sc[4] = { 0.0f, 0.0f, 0.0f, 0.85f };
        state.ClearDraws();
        HudDrawText(&host, 20, 20, HUD_ALIGN_LEFT_TOP, "^7PlayerOne: ^2gl hf", font, fg, true, 1.0f, sc, 0);
        ASSERT_EQ((int)state.texts.size(), 2);
        EXPECT_STREQ(state.texts[0].text.c_str(), "PlayerOne: gl hf");
        EXPECT_STREQ(state.texts[1].text.c_str(), "^7PlayerOne: ^2gl hf");
    }

    // 3. HUD_W_CHAT mock preview renders cleanly without drop-shadow duplication
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
        HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING, 12345u);
        InitSingleWidgetProfile(prof.get(), HUD_W_CHAT, "chat", 10.0f, 10.0f, 300.0f, 80.0f);
        prof->widgets[0].style.text_shadow = true;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_EQ((int)state.texts.size(), 2); // 2 sample chat lines, no shadow duplicates
    }

    // 4. HUD_W_CUSTOM_TEXT multi-token interpolation + format-string safety
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
        HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING, 12345u);
        telem->health = 125;
        telem->armor = 75;
        telem->speed = 540;
        telem->fps = 250;
        telem->score_alpha = 5;
        telem->score_beta = 3;
        telem->clock_ms = 512000;
        InitSingleWidgetProfile(prof.get(), HUD_W_CUSTOM_TEXT, "ct", 10.0f, 10.0f, 320.0f, 30.0f);
        CopyId(prof->widgets[0].param_str, sizeof(prof->widgets[0].param_str),
               "HP:{health} AP:{armor} TOT:{hp_ap} SPD:{speed} {alpha}-{beta} {clock} %s%n");
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_TRUE(HasExactText(state, "HP:125 AP:75 TOT:200 SPD:540 5-3 08:32 %s%n"));
    }

    // 5. Inspector override hints + Theme tab batch apply + Undo
    {
        MockEditorVfs vfs;
        g_mock_vfs = &vfs;
        host.FS_FOpenFile = MockVfsOpen;
        host.FS_Read = MockVfsRead;
        host.FS_Write = MockVfsWrite;
        host.FS_FCloseFile = MockVfsClose;
        state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

        vfs.preset_read_path = "huds/default.hud";
        vfs.preset_read_data =
            "hud \"HintThemeTest\"\n"
            "{\n"
            "    safe_margin 0\n"
            "    widget health {\n"
            "        type health; pos 10 10; size 120 24;\n"
            "        font con_fontSystem 12 bold;\n"
            "        bar_mode horizontal; show_bar 1; bar_texture \"gfx/2d/progressbar\";\n"
            "        numeric_sprites 1;\n"
            "        rule health > 100 { fg 1.0 0.0 1.0 1.0; }\n"
            "    }\n"
            "    widget fps { type fps; pos 10 50; size 80 20; font con_fontSystem 10 bold; numeric_sprites 1; }\n"
            "}\n";

        hud_editor_t *ed = HudEditor_Create(&host, "default", false);
        ASSERT_TRUE(ed != nullptr);
        HudEditor_SetMockPreset(ed, HUD_MOCK_PLAYING);
        unsigned int t = 1000u;
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // Select health in Outliner and scroll Inspector to Typography & Colors to verify override hints
        int hx = 0, hy = 0;
        ASSERT_TRUE(FindMockTextPos(state, "health", true, &hx, &hy));
        EditorClickAt(ed, state, 1280, 720, hx + 8, hy + 4, t, false);

        HudEditor_MouseMove(ed, 1120, 500);
        bool saw_fg_hint = false;
        bool saw_bar_hint = false;
        for (int step = 0; step < 18; ++step) {
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
            if (HasTextContaining(state, "Overridden by Color Rule #1")) saw_fg_hint = true;
            if (HasTextContaining(state, "Inactive with Bar Texture")) saw_bar_hint = true;
            if (saw_fg_hint && saw_bar_hint) break;
            HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
        }
        EXPECT_TRUE(saw_fg_hint);
        EXPECT_TRUE(saw_bar_hint);

        // Switch to Theme tab, click "TTF Digits" -> updates both health & clock in one undoable step
        int thx = 0, thy = 0;
        ASSERT_TRUE(FindMockTextPos(state, "Theme", true, &thx, &thy));
        EditorClickAt(ed, state, 1280, 720, thx, thy, t, false);
        // Scroll Theme tab to top
        HudEditor_MouseMove(ed, 1120, 500);
        for (int i = 0; i < 18; ++i) {
            HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELUP, true);
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
        }
        int ttfx = 0, ttfy = 0;
        ASSERT_TRUE(FindMockTextPos(state, "TTF Digits", true, &ttfx, &ttfy));
        EditorClickAt(ed, state, 1280, 720, ttfx, ttfy, t, false);

        const hud_profile_t *prof = HudEditor_GetProfile(ed);
        EXPECT_FALSE(prof->widgets[0].style.numeric_sprites);
        EXPECT_FALSE(prof->widgets[1].style.numeric_sprites);
        EXPECT_TRUE(HudEditor_IsDirty(ed));

        // Undo reverts both widgets cleanly
        EXPECT_TRUE(HudEditor_Undo(ed));
        EXPECT_TRUE(prof->widgets[0].style.numeric_sprites);
        EXPECT_TRUE(prof->widgets[1].style.numeric_sprites);
        EXPECT_FALSE(HudEditor_IsDirty(ed));

        HudEditor_Destroy(ed);
        g_mock_vfs = nullptr;
    }
}

UTEST(hud_editor_ux, InGameFitDefaultAndPanBoundsClamping)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/default.hud";
    vfs.preset_read_data =
        "hud \"FitPanTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget health { type health; anchor left top; pivot left top; pos 40 40; size 80 24; }\n"
        "}\n";

    // In-live-match defaults to Fit mode
    hud_editor_t *ed = HudEditor_Create(&host, "default", true);
    ASSERT_TRUE(ed != nullptr);
    EXPECT_TRUE(HudEditor_IsFitMode(ed));

    unsigned int t = 1000u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, true);
    t += 16u;
    EXPECT_TRUE(HudEditor_IsFitMode(ed));

    // Switch to 100% mode and pan to extreme positive and negative offsets; canvas must clamp within reach
    HudEditor_SetFitMode(ed, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, true);
    t += 16u;

    auto panBy = [&](int dx, int dy) {
        HudEditor_MouseMove(ed, 400, 300);
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE3, true);
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, true);
        t += 16u;
        HudEditor_MouseMove(ed, 400 + dx, 300 + dy);
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, true);
        t += 16u;
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE3, false);
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, true);
        t += 16u;
    };

    panBy(50000, 50000);
    float sx0 = 0.0f, sy0 = 0.0f, sx1 = 0.0f, sy1 = 0.0f;
    HudEditor_CanvasToScreen(ed, 0.0f, 0.0f, &sx0, &sy0);
    HudEditor_CanvasToScreen(ed, 1280.0f, 720.0f, &sx1, &sy1);
    EXPECT_LT(sx0, 1280.0f);
    EXPECT_LT(sy0, 720.0f);
    EXPECT_GT(sx1, 0.0f);
    EXPECT_GT(sy1, 0.0f);

    panBy(-100000, -100000);
    HudEditor_CanvasToScreen(ed, 0.0f, 0.0f, &sx0, &sy0);
    HudEditor_CanvasToScreen(ed, 1280.0f, 720.0f, &sx1, &sy1);
    EXPECT_LT(sx0, 1280.0f);
    EXPECT_LT(sy0, 720.0f);
    EXPECT_GT(sx1, 0.0f);
    EXPECT_GT(sy1, 0.0f);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, PopupKeyboardIsolationDropdownNavAndSwatchIdIsolation)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"PopupTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget health { type health; fg 1 0 0 1; anchor left top; pivot left top; pos 40 60; size 80 24; }\n"
        "    widget armor  { type armor;  fg 0 1 0 1; anchor left top; pivot left top; pos 40 120; size 80 24; }\n"
        "}\n";

    MockSaveCallbackState save_cb;
    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", false, MockOnSaveCb, &save_cb);
    ASSERT_TRUE(ed != nullptr);
    unsigned int t = 1000u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // 1. Open Widget Type dropdown and navigate with keyboard (stationary cursor)
    int wtx = 0, wty = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Widget Type", true, &wtx, &wty));
    EditorClickAt(ed, state, 1280, 720, wtx + 120, wty + 2, t, false);
    EXPECT_TRUE(HasExactText(state, "ammo"));

    const float orig_x = HudEditor_GetProfile(ed)->widgets[0].x.value;
    // Stationary cursor + DOWN, UP, DOWN -> highlights armor (index 1); DEL/RIGHT must NOT affect widget
    HudEditor_KeyEvent(ed, HUD_ED_KEY_KP_DOWNARROW, true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_UPARROW, true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_DOWNARROW, true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_DEL, true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_RIGHTARROW, true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_ENTER, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[0].type, HUD_W_ARMOR);
    EXPECT_EQ(HudEditor_GetProfile(ed)->num_widgets, 2);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, orig_x, 1e-4f);
    EXPECT_TRUE(HudEditor_Undo(ed));
    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[0].type, HUD_W_HEALTH);

    // 2. File dropdown index 0 ("Save") triggers save cleanly
    HudEditor_GetMutableProfile(ed)->widgets[0].x.value = 52.0f;
    HudEditor_PushUndoSnapshot(ed);
    EXPECT_TRUE(HudEditor_IsDirty(ed));

    int fx = 0, fy = 0;
    ASSERT_TRUE(FindMockTextPos(state, "File", true, &fx, &fy));
    EditorClickAt(ed, state, 1280, 720, fx + 4, fy, t, false);
    EXPECT_TRUE(HasExactText(state, "Save As..."));

    // index 0 is pre-highlighted when fixed_label != nullptr; Enter commits index 0 ("Save")
    HudEditor_KeyEvent(ed, HUD_ED_KEY_ENTER, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_EQ(save_cb.calls, 1);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    // 3. Swatch ID isolation & Tab blocking while Color Picker is open
    HudEditor_MouseMove(ed, 1120, 500);
    int fgx = 0, fgy = 0;
    for (int step = 0; step < 16; ++step) {
        if (FindMockTextPos(state, "Foreground", true, &fgx, &fgy) && fgy >= 300 && fgy <= 670) break;
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
    }
    ASSERT_TRUE(FindMockTextPos(state, "Foreground", true, &fgx, &fgy));
    ASSERT_GE(fgy, 300);
    ASSERT_LE(fgy, 670);
    EditorClickAt(ed, state, 1280, 720, fgx + 120, fgy + 4, t, false);
    EXPECT_TRUE(HasExactText(state, "Cancel"));

    // Tab while Color Picker open must be blocked (must not switch to widget 1)
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_TRUE(HasExactText(state, "Cancel"));

    // Escape closes Color Picker synchronously
    HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_FALSE(HasExactText(state, "Cancel"));

    // Now Tab to widget 1 (armor), open its Foreground swatch, click Red RGBA bar and Done
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    ASSERT_TRUE(FindMockTextPos(state, "Foreground", true, &fgx, &fgy));
    EditorClickAt(ed, state, 1280, 720, fgx + 120, fgy + 4, t, false);
    ASSERT_TRUE(HasExactText(state, "Done"));

    int rx = 0, ry = 0;
    ASSERT_TRUE(FindMockTextPos(state, "R:", false, &rx, &ry));
    EditorClickAt(ed, state, 1280, 720, rx + 120, ry + 4, t, false);
    int dx = 0, dy = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Done", true, &dx, &dy));
    EditorClickAt(ed, state, 1280, 720, dx, dy, t, false);

    // Widget 0's fg_color must remain untouched pure red; widget 1's fg_color changed
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[0], 1.0f, 1e-4f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[1], 0.0f, 1e-4f);
    EXPECT_GT(HudEditor_GetProfile(ed)->widgets[1].style.fg_color[0], 0.4f);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, ColorPickerCancelEscapeCleanHistoryAndCommitDirty)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"CpHistoryTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget health { type health; fg 0.2 0.4 0.6 0.8; anchor left top; pivot left top; pos 40 40; size 80 24; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", false);
    ASSERT_TRUE(ed != nullptr);
    unsigned int t = 1000u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // Scroll Inspector to Foreground
    HudEditor_MouseMove(ed, 1120, 500);
    int fgx = 0, fgy = 0;
    for (int step = 0; step < 16; ++step) {
        if (FindMockTextPos(state, "Foreground", true, &fgx, &fgy) && fgy >= 300 && fgy <= 670) break;
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
    }
    // Settle one render frame so scroll_y applied at EndScrollArea is reflected in recorded text positions
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    ASSERT_TRUE(FindMockTextPos(state, "Foreground", true, &fgx, &fgy));
    ASSERT_GE(fgy, 300);
    ASSERT_LE(fgy, 670);

    // 1. Open ColorPicker, drag SV square + Alpha bar, press Cancel -> clean & 0 undo
    EditorClickAt(ed, state, 1280, 720, fgx + 120, fgy + 4, t, false);
    int rx = 0, ry = 0, ax = 0, ay = 0;
    ASSERT_TRUE(FindMockTextPos(state, "R:", false, &rx, &ry));
    ASSERT_TRUE(FindMockTextPos(state, "A:", false, &ax, &ay));
    // SV square sits directly above R: bar
    EditorClickAt(ed, state, 1280, 720, rx + 80, ry - 40, t, false);
    EditorClickAt(ed, state, 1280, 720, ax + 10, ay + 4, t, false);
    EXPECT_TRUE(std::fabs(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[0] - 0.2f) > 0.05f ||
                std::fabs(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[3] - 0.8f) > 0.05f);

    int cx = 0, cy = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Cancel", true, &cx, &cy));
    EditorClickAt(ed, state, 1280, 720, cx, cy, t, false);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[0], 0.2f, 1e-4f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[1], 0.4f, 1e-4f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[2], 0.6f, 1e-4f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[3], 0.8f, 1e-4f);
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_EQ(HudEditor_GetUndoCount(ed), 0);

    // 2. Reopen, drag SV + Alpha, press Escape -> synchronous revert, clean & 0 undo
    EditorClickAt(ed, state, 1280, 720, fgx + 120, fgy + 4, t, false);
    ASSERT_TRUE(FindMockTextPos(state, "R:", false, &rx, &ry));
    EditorClickAt(ed, state, 1280, 720, rx + 90, ry - 50, t, false);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true);
    // Reverted synchronously immediately after KeyEvent before next render
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[0], 0.2f, 1e-4f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].style.fg_color[1], 0.4f, 1e-4f);
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_EQ(HudEditor_GetUndoCount(ed), 0);

    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // 3. Reopen, drag SV, click Done -> immediate Escape opens dirty confirm (undo_count == 1)
    EditorClickAt(ed, state, 1280, 720, fgx + 120, fgy + 4, t, false);
    ASSERT_TRUE(FindMockTextPos(state, "R:", false, &rx, &ry));
    EditorClickAt(ed, state, 1280, 720, rx + 95, ry - 50, t, false);
    int dx = 0, dy = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Done", true, &dx, &dy));
    EditorClickAt(ed, state, 1280, 720, dx, dy, t, false);

    // Immediate Escape on the same frame flushes ColorPicker synchronously
    EXPECT_TRUE(HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true));
    EXPECT_EQ(HudEditor_GetUndoCount(ed), 1);
    EXPECT_TRUE(HudEditor_IsDirty(ed));
    EXPECT_TRUE(HudEditor_GetDirtyConfirmOpen(ed));

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, ParentChildMultiMoveNoDoubleTransform)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"ParentChildMoveTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget health { type health; anchor left top; pivot left top; pos 40 40; size 80 24; }\n"
        "    widget armor  { type armor; parent health; anchor left top; pivot left top; pos 10 28; size 60 20; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", false);
    ASSERT_TRUE(ed != nullptr);
    HudEditor_SetFitMode(ed, false);

    unsigned int t = 1000u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // Marquee select both parent (health) and child (armor)
    HudEditor_MouseMove(ed, 30, 50);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_MouseMove(ed, 320, 260);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    int sel_x = 0, sel_y = 0;
    ASSERT_TRUE(FindMockTextPos(state, "2 widgets selected", true, &sel_x, &sel_y));

    const hud_profile_t *prof = HudEditor_GetProfile(ed);
    const float orig_px = prof->widgets[0].x.value;
    const float orig_py = prof->widgets[0].y.value;
    const float orig_cx = prof->widgets[1].x.value;
    const float orig_cy = prof->widgets[1].y.value;
    const int orig_dx = prof->widgets[1].resolved_x - prof->widgets[0].resolved_x;
    const int orig_dy = prof->widgets[1].resolved_y - prof->widgets[0].resolved_y;

    // 1. Arrow key nudge: parent moves +1hu, child local offset stays constant (no double move)
    HudEditor_KeyEvent(ed, HUD_ED_KEY_RIGHTARROW, true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_DOWNARROW, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_NEAR(prof->widgets[0].x.value, orig_px + 1.0f, 1e-4f);
    EXPECT_NEAR(prof->widgets[0].y.value, orig_py + 1.0f, 1e-4f);
    EXPECT_NEAR(prof->widgets[1].x.value, orig_cx, 1e-4f);
    EXPECT_NEAR(prof->widgets[1].y.value, orig_cy, 1e-4f);
    EXPECT_EQ(prof->widgets[1].resolved_x - prof->widgets[0].resolved_x, orig_dx);
    EXPECT_EQ(prof->widgets[1].resolved_y - prof->widgets[0].resolved_y, orig_dy);

    // 2. Canvas drag move on parent: child local offset still preserved (1x move, not 2x)
    const int drag_start_x = prof->widgets[0].resolved_x + 20;
    const int drag_start_y = prof->widgets[0].resolved_y + 12;
    HudEditor_MouseMove(ed, drag_start_x, drag_start_y);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_MouseMove(ed, drag_start_x + 30, drag_start_y + 20);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    EXPECT_GT(prof->widgets[0].x.value, orig_px + 5.0f);
    EXPECT_NEAR(prof->widgets[1].x.value, orig_cx, 1e-4f);
    EXPECT_NEAR(prof->widgets[1].y.value, orig_cy, 1e-4f);
    EXPECT_EQ(prof->widgets[1].resolved_x - prof->widgets[0].resolved_x, orig_dx);
    EXPECT_EQ(prof->widgets[1].resolved_y - prof->widgets[0].resolved_y, orig_dy);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, TextInputKeyQueueFastCtrlATapPendingFocusAndHorizontalScroll)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    host.GetClipboardText = MockGetClipboardText;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    hud_ui_ctx_t ctx;
    HudUiInit(&ctx, &host);
    qfontface_s *font = MockRegisterFont("default", 0, 14);
    qfontface_s *font_b = MockRegisterFont("default", 2, 14);

    char buf1[128] = "initial_text";
    char buf2[128] = "second_field";
    const hud_rect_t r1 = { 10, 20, 90, 24 };
    const hud_rect_t r2 = { 10, 52, 180, 24 };
    const std::uint32_t id1 = HudUiHashId("ti_narrow");
    const std::uint32_t id2 = HudUiHashId("ti_second");

    auto runPair = [&]() {
        state.ClearDraws();
        HudUiBeginFrame(&ctx, 1280, 720, 1000u, font, font_b);
        HudUiTextInput(&ctx, id1, r1, "", buf1, sizeof(buf1));
        HudUiTextInput(&ctx, id2, r2, "", buf2, sizeof(buf2));
        HudUiEndFrame(&ctx);
    };

    // 1. Focus inp2, then click earlier-rendered inp1 -> pending_text_focus prevents 1-frame dead zone
    ctx.mouse_x = 50; ctx.mouse_y = 64;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runPair();
    ctx.mouse_down = false; ctx.mouse_released = true;
    runPair();
    EXPECT_EQ(ctx.focus_text_id, id2);
    EXPECT_TRUE(HudUiHasTextFocus(&ctx));

    ctx.mouse_x = 40; ctx.mouse_y = 32;
    ctx.mouse_pressed = true; ctx.mouse_down = true;
    runPair();
    EXPECT_EQ(ctx.focus_text_id, 0u);
    EXPECT_TRUE(ctx.pending_text_focus);
    EXPECT_TRUE(HudUiHasTextFocus(&ctx)); // No 1-frame dead zone

    ctx.mouse_down = false; ctx.mouse_released = true;
    runPair();
    EXPECT_EQ(ctx.focus_text_id, id1);
    EXPECT_TRUE(HudUiHasTextFocus(&ctx));

    // 2. Same-frame key queue: Ctrl+A + Ctrl+V via HudUiPushKeyEvent (with ctrl_down released before render)
    g_mock_clipboard_str = "fast_paste";
    HudUiPushKeyEvent(&ctx, 'a', true, false);
    HudUiPushKeyEvent(&ctx, 'v', true, false);
    ctx.ctrl_down = false;
    runPair();
    EXPECT_STREQ(buf1, "initial_text"); // still unmutated until commit
    EXPECT_STREQ(ctx.edit_buf, "fast_paste");
    g_mock_clipboard_str.clear();

    // 3. Same-frame Ctrl+A + typed chars + horizontal scroll on long string in narrow box (w=90)
    HudUiPushKeyEvent(&ctx, 'a', true, false);
    const char *long_shader = "gfx/hud/default/very_long_shader_name_test";
    const int long_len = (int)std::strlen(long_shader);
    int pos = 0;
    while (pos < long_len) {
        const int chunk = (std::min)(HUD_UI_MAX_TYPED_CHARS, long_len - pos);
        for (int i = 0; i < chunk; ++i) {
            ctx.typed_chars[i] = long_shader[pos + i];
        }
        ctx.num_typed_chars = chunk;
        runPair();
        pos += chunk;
    }
    EXPECT_STREQ(ctx.edit_buf, long_shader);
    EXPECT_GT(ctx.edit_scroll_x, 0);

    // KP_HOME resets horizontal scroll back to 0
    HudUiPushKeyEvent(&ctx, HUD_ED_KEY_KP_HOME, false, false);
    runPair();
    EXPECT_EQ(ctx.edit_scroll_x, 0);

    // Commit with Enter
    HudUiPushKeyEvent(&ctx, HUD_ED_KEY_KP_ENTER, false, false);
    runPair();
    EXPECT_STREQ(buf1, long_shader);
    EXPECT_FALSE(HudUiHasTextFocus(&ctx));
}

UTEST(hud_editor_ux, AnchorCheckboxBlurCommitRaceAndResizeConstraints)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"BlurResizeTest\"\n"
        "{\n"
        "    safe_margin 6\n"
        "    widget health { type health; vis playing !race; safe_area 1; anchor left top; pivot left top; pos 40 40; size 80 24; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", false);
    ASSERT_TRUE(ed != nullptr);
    HudEditor_SetFitMode(ed, false);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    unsigned int t = 1000u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // 1. Focus Pos X without Enter, type "80", then press+release Safe Area checkbox (earlier-rendered)
    // Pos X must blur-commit 80.0f BEFORE Safe Area preserves screen pos (so resolved_x == 12 + 80*2 = 172)
    int num_x = 0, num_y = 0;
    bool found_px_val = false;
    for (std::size_t i = 0; i + 1 < state.texts.size(); ++i) {
        if (state.texts[i].text == "Pos X" && state.texts[i + 1].text == "40.0") {
            num_x = state.texts[i + 1].x;
            num_y = state.texts[i + 1].y;
            found_px_val = true;
            break;
        }
    }
    ASSERT_TRUE(found_px_val);
    EditorClickAt(ed, state, 1280, 720, num_x, num_y, t, false);
    HudEditor_CharEvent(ed, '8');
    HudEditor_CharEvent(ed, '0');
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    int sax = 0, say = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Safe Area", true, &sax, &say));
    EditorClickAt(ed, state, 1280, 720, sax + 4, say, t, false);
    EXPECT_FALSE(HudEditor_GetProfile(ed)->widgets[0].use_safe_area);
    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[0].resolved_x, 172);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, 86.0f, 1e-3f);

    // Undo back to clean baseline (x=40, safe_area=1)
    EXPECT_TRUE(HudEditor_Undo(ed));
    EXPECT_TRUE(HudEditor_Undo(ed));
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    // 2. Hidden widget resize blocked (Race hides "playing" health)
    const int orig_rx = HudEditor_GetProfile(ed)->widgets[0].resolved_x;
    const int orig_ry = HudEditor_GetProfile(ed)->widgets[0].resolved_y;
    const int orig_rw = HudEditor_GetProfile(ed)->widgets[0].resolved_w;
    const int orig_rh = HudEditor_GetProfile(ed)->widgets[0].resolved_h;
    HudEditor_SetMockPreset(ed, HUD_MOCK_RACE);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    HudEditor_MouseMove(ed, orig_rx + orig_rw, orig_ry + orig_rh);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_MouseMove(ed, orig_rx + orig_rw + 60, orig_ry + orig_rh + 40);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[0].resolved_w, orig_rw);
    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[0].resolved_h, orig_rh);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    // 3. Fast NW resize drag past SE corner clamps size >= 4px without drifting opposite SE edge
    HudEditor_SetMockPreset(ed, HUD_MOCK_PLAYING);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    const int se_x = orig_rx + orig_rw;
    const int se_y = orig_ry + orig_rh;
    HudEditor_MouseMove(ed, orig_rx, orig_ry);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_MouseMove(ed, se_x + 200, se_y + 200);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    const hud_widget_t &w_after = HudEditor_GetProfile(ed)->widgets[0];
    EXPECT_GE(w_after.resolved_w, 4);
    EXPECT_GE(w_after.resolved_h, 4);
    EXPECT_EQ(w_after.resolved_x + w_after.resolved_w, se_x);
    EXPECT_EQ(w_after.resolved_y + w_after.resolved_h, se_y);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, PerTabInspectorScrollScaledToolbarAndCtrlDLockedDelete)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"TabScrollToolbarTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget health { type health; anchor left top; pivot left top; pos 40 40; size 80 24; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", false);
    ASSERT_TRUE(ed != nullptr);
    unsigned int t = 1000u;

    // 1. Scaled toolbar breakpoint: 1920x1080 shows expanded preset buttons ("FFA", "Duel"),
    //    800x600 collapses presets into dropdown (no standalone "FFA"/"Duel" buttons).
    state.cur_scissor.w = 1920; state.cur_scissor.h = 1080;
    state.ClearDraws();
    HudEditor_Render(ed, 1920, 1080, t, false);
    t += 16u;
    EXPECT_TRUE(HasExactText(state, "FFA"));
    EXPECT_TRUE(HasExactText(state, "Duel"));

    state.cur_scissor.w = 800; state.cur_scissor.h = 600;
    state.ClearDraws();
    HudEditor_Render(ed, 800, 600, t, false);
    t += 16u;
    EXPECT_FALSE(HasExactText(state, "FFA"));
    EXPECT_FALSE(HasExactText(state, "Duel"));

    // Restore 1280x720 and test per-tab inspector scroll
    state.cur_scissor.w = 1280; state.cur_scissor.h = 720;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    int name_x = 0, name_y_top = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Name ID", true, &name_x, &name_y_top));
    ASSERT_GE(name_y_top, 285);

    HudEditor_MouseMove(ed, 1120, 500);
    for (int i = 0; i < 12; ++i) {
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
    }
    // Name ID scrolled up out of visible scroll_r on Widget tab
    int name_y_scrolled = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Name ID", true, &name_x, &name_y_scrolled));
    EXPECT_LT(name_y_scrolled, 250);

    // Switch to Profile tab -> starts at top (Safe Aspect visible inside scroll_r)
    int ptx = 0, pty = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Profile", true, &ptx, &pty));
    EditorClickAt(ed, state, 1280, 720, ptx, pty, t, false);
    int safe_x = 0, safe_y = 0;
    EXPECT_TRUE(FindMockTextPos(state, "Safe Aspect", true, &safe_x, &safe_y));
    EXPECT_GE(safe_y, 285);
    EXPECT_LE(safe_y, 680);

    // Switch back to Widget tab -> preserves scrolled position
    int wtx = 0, wty = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Widget", true, &wtx, &wty));
    EditorClickAt(ed, state, 1280, 720, wtx, wty, t, false);
    int name_y_back = 0;
    ASSERT_TRUE(FindMockTextPos(state, "Name ID", true, &name_x, &name_y_back));
    EXPECT_EQ(name_y_back, name_y_scrolled);

    // 2. Ctrl+D duplicates selected widget (+4hu offset, undoable)
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, true);
    HudEditor_KeyEvent(ed, 'd', true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, false);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    ASSERT_EQ(HudEditor_GetProfile(ed)->num_widgets, 2);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[1].x.value, 44.0f, 1e-4f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[1].y.value, 44.0f, 1e-4f);
    EXPECT_TRUE(HudEditor_IsDirty(ed));

    // Undo Ctrl+D returns to clean 1-widget state
    EXPECT_TRUE(HudEditor_Undo(ed));
    EXPECT_EQ(HudEditor_GetProfile(ed)->num_widgets, 1);
    EXPECT_FALSE(HudEditor_IsDirty(ed));

    // 3. Del on locked widget preserves widget and leaves dirty == false
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    HudEditor_GetMutableProfile(ed)->widgets[0].locked = true;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_DEL, true);
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;
    EXPECT_EQ(HudEditor_GetProfile(ed)->num_widgets, 1);
    EXPECT_FALSE(HudEditor_IsDirty(ed));
    EXPECT_TRUE(HasTextContaining(state, "Unlock widget before deleting"));

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, VisCategoryRowsContrastAndWidgetSpecificCoverage)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    vfs.preset_read_path = "huds/my_hud.hud";
    vfs.preset_read_data =
        "hud \"CoverageTest\"\n"
        "{\n"
        "    safe_margin 0\n"
        "    widget stunned  { type stunned;  vis playing !race; pos 10 10; size 80 24; }\n"
        "    widget keystate { type keystate; pos 10 50; size 80 40; }\n"
        "    widget ammo     { type ammo;     pos 10 100; size 80 24; overlay 0; value_offset_x 12; value_offset_y -8; }\n"
        "    widget health   { type health;   pos 10 140; size 80 24; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "my_hud", false);
    ASSERT_TRUE(ed != nullptr);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    unsigned int t = 1000u;
    state.ClearDraws();
    HudEditor_Render(ed, 1280, 720, t, false);
    t += 16u;

    auto scrollToFind = [&](const char *lbl, int *ox, int *oy) -> bool {
        HudEditor_MouseMove(ed, 1120, 500);
        for (int i = 0; i < 30; ++i) {
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
            if (FindMockTextPos(state, lbl, true, ox, oy) && *oy >= 300 && *oy <= 670) return true;
            HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
        }
        return false;
    };
    auto scrollToTop = [&]() {
        HudEditor_MouseMove(ed, 1120, 500);
        for (int i = 0; i < 32; ++i) {
            HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELUP, true);
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
        }
    };

    // 1. HUD_W_STUNNED exposes Font Controls & Vis category rows with high-contrast white chip text
    int dummy_x = 0, dummy_y = 0;
    EXPECT_TRUE(scrollToFind("Font Family", &dummy_x, &dummy_y));
    int vis_x = 0, vis_y = 0;
    ASSERT_TRUE(scrollToFind("Visibility Rules (vis)", &vis_x, &vis_y));
    EditorClickAt(ed, state, 1280, 720, vis_x + 10, vis_y + 4, t, false);
    EXPECT_TRUE(scrollToFind("Viewer (any)", &dummy_x, &dummy_y));
    EXPECT_TRUE(scrollToFind("Mode (any)", &dummy_x, &dummy_y));
    EXPECT_TRUE(scrollToFind("State (all)", &dummy_x, &dummy_y));

    bool saw_pos_white = false, saw_neg_white = false;
    for (std::size_t i = 0; i < state.texts.size(); ++i) {
        const MockTextCall &tc = state.texts[i];
        if (tc.text == "+playing" && tc.color[0] > 0.85f && tc.color[1] > 0.85f && tc.color[2] > 0.85f) {
            saw_pos_white = true;
        }
        if (tc.text == "!race" && tc.color[0] > 0.85f && tc.color[1] > 0.85f && tc.color[2] > 0.85f) {
            saw_neg_white = true;
        }
    }
    EXPECT_TRUE(saw_pos_white);
    EXPECT_TRUE(saw_neg_white);

    // 2. HUD_W_KEYSTATE omits Font Controls
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    scrollToTop();
    EXPECT_FALSE(scrollToFind("Font Family", &dummy_x, &dummy_y));

    // 3. HUD_W_AMMO switches Widget Options on Overlay Mode and clears offsets when toggled OFF
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    scrollToTop();
    int ov_x = 0, ov_y = 0;
    ASSERT_TRUE(scrollToFind("Overlay Mode", &ov_x, &ov_y));
    EXPECT_TRUE(HasExactText(state, "Max"));
    EXPECT_TRUE(HasExactText(state, "Digits"));
    EXPECT_FALSE(HasExactText(state, "Val Off X"));

    // Toggle Overlay Mode ON -> shows Val Off X / Val Off Y, hides Max
    EditorClickAt(ed, state, 1280, 720, ov_x + 4, ov_y + 4, t, false);
    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[2].param_int[0], 1);
    EXPECT_TRUE(HasExactText(state, "Val Off X"));
    EXPECT_TRUE(HasExactText(state, "Val Off Y"));
    EXPECT_FALSE(HasExactText(state, "Max"));

    // Toggle Overlay Mode OFF -> clears leftover param_float[2..3]
    ASSERT_TRUE(FindMockTextPos(state, "Overlay Mode", true, &ov_x, &ov_y));
    EditorClickAt(ed, state, 1280, 720, ov_x + 4, ov_y + 4, t, false);
    EXPECT_EQ(HudEditor_GetProfile(ed)->widgets[2].param_int[0], 0);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[2].param_float[2], 0.0f, 1e-5f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[2].param_float[3], 0.0f, 1e-5f);

    // 4. HUD_W_HEALTH default bar_alpha (0.0f) displays 1.00 on Alpha slider without mutating raw value
    HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
    scrollToTop();
    int ax = 0, ay = 0;
    ASSERT_TRUE(scrollToFind("Alpha", &ax, &ay));
    bool saw_100 = false;
    for (std::size_t i = 0; i + 1 < state.texts.size(); ++i) {
        if (state.texts[i].text == "Alpha" && state.texts[i + 1].text == "1.00") {
            saw_100 = true;
            break;
        }
    }
    EXPECT_TRUE(saw_100);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[3].param_float[3], 0.0f, 1e-5f);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, Pow2GridHotkeysAndSafeOriginPivotSnapping)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 3440; state.cur_scissor.h = 1440;

    vfs.preset_read_path = "huds/grid_test.hud";
    vfs.preset_read_data =
        "hud \"GridTest\"\n"
        "{\n"
        "    safe_aspect 16:9\n"
        "    safe_margin 0\n"
        "    grid 2.0\n"
        "    widget left_box   { type custom_box; anchor left top;   pivot left top;   pos 16 16; size 40 20; }\n"
        "    widget center_box { type custom_box; anchor center top; pivot center top; pos 0 80;  size 41 20; }\n"
        "}\n";

    hud_editor_t *ed = HudEditor_Create(&host, "grid_test", false);
    ASSERT_TRUE(ed != nullptr);
    HudEditor_SetFitMode(ed, false);

    unsigned int t = 1000u;
    HudEditor_Render(ed, 3440, 1440, t, false);
    t += 16u;

    // 1. '[' and ']' step strictly across power-of-2 HUD units {0.5, 1, 2, 4, 8, 16, 32} and clamp
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 2.0f, 1e-5f);
    HudEditor_KeyEvent(ed, ']', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 4.0f, 1e-5f);
    HudEditor_KeyEvent(ed, ']', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 8.0f, 1e-5f);
    HudEditor_KeyEvent(ed, ']', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 16.0f, 1e-5f);
    HudEditor_KeyEvent(ed, ']', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 32.0f, 1e-5f);
    HudEditor_KeyEvent(ed, ']', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 32.0f, 1e-5f);

    HudEditor_KeyEvent(ed, '[', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 16.0f, 1e-5f);
    HudEditor_KeyEvent(ed, '[', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 8.0f, 1e-5f);
    HudEditor_KeyEvent(ed, '[', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 4.0f, 1e-5f);
    HudEditor_KeyEvent(ed, '[', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 2.0f, 1e-5f);
    HudEditor_KeyEvent(ed, '[', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 1.0f, 1e-5f);
    HudEditor_KeyEvent(ed, '[', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 0.5f, 1e-5f);
    HudEditor_KeyEvent(ed, '[', true);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 0.5f, 1e-5f);

    // Step back to 8 hu for drag-snap verification on ultrawide 3440x1440 (unit_px = 4, safe_x = 440)
    for (int i = 0; i < 4; ++i) {
        HudEditor_KeyEvent(ed, ']', true);
    }
    ASSERT_NEAR(HudEditor_GetProfile(ed)->editor_grid_size, 8.0f, 1e-5f);
    HudEditor_Render(ed, 3440, 1440, t, false);
    t += 16u;

    // 2. Drag left_box (anchor/pivot left top, pos 16 16 -> resolved_x = 440 + 64 = 504) by +35px (+8.75hu)
    // Should snap cleanly to 16 + 8 = 24hu relative to safe_x (not origin 0 which would be off by 16px!)
    const hud_widget_t w0 = HudEditor_GetProfile(ed)->widgets[0];
    const int mx0 = w0.resolved_x + w0.resolved_w / 2;
    const int my0 = w0.resolved_y + w0.resolved_h / 2;
    HudEditor_MouseMove(ed, mx0, my0);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
    HudEditor_Render(ed, 3440, 1440, t, false);
    t += 16u;
    HudEditor_MouseMove(ed, mx0 + 35, my0 + 29);
    HudEditor_Render(ed, 3440, 1440, t, false);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
    HudEditor_Render(ed, 3440, 1440, t, false);
    t += 16u;
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].x.value, 24.0f, 1e-3f);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[0].y.value, 24.0f, 1e-3f);

    // 3. Drag odd-width center_box (width 41hu, anchor/pivot center top, pos 0 80) by +34px (+8.5hu)
    // Pivot-aware snapping snaps center to +8hu cleanly (no +/-0.5hu odd-width shift!)
    const hud_widget_t w1 = HudEditor_GetProfile(ed)->widgets[1];
    const int mx1 = w1.resolved_x + w1.resolved_w / 2;
    const int my1 = w1.resolved_y + w1.resolved_h / 2;
    HudEditor_MouseMove(ed, mx1, my1);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
    HudEditor_Render(ed, 3440, 1440, t, false);
    t += 16u;
    HudEditor_MouseMove(ed, mx1 + 34, my1);
    HudEditor_Render(ed, 3440, 1440, t, false);
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
    HudEditor_Render(ed, 3440, 1440, t, false);
    EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[1].x.value, 8.0f, 1e-3f);

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, TextInputFocusQueryTracksSaveAsFocus)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    // Loading a non-existent profile opens as template so Ctrl+S opens the Save As modal
    hud_editor_t *ed = HudEditor_Create(&host, "missing_template_for_focus_test", false);
    ASSERT_TRUE(ed != nullptr);
    ASSERT_TRUE(HudEditor_IsLoadedAsTemplate(ed));

    unsigned int t = 100u;
    HudEditor_Render(ed, 1280, 720, t, false);
    EXPECT_FALSE(HudEditor_IsTextInputFocused(ed));

    // Ctrl+S opens Save As and arms text focus on the Save As name input
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, true);
    HudEditor_KeyEvent(ed, 's', true);
    HudEditor_KeyEvent(ed, 's', false);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_LCTRL, false);
    ASSERT_TRUE(HudEditor_GetSaveAsOpen(ed));
    HudEditor_Render(ed, 1280, 720, t, false);
    EXPECT_TRUE(HudEditor_IsTextInputFocused(ed));

    // Escape blurs the text input first (then a second Escape closes the modal)
    t += 16u;
    HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true);
    HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, false);
    HudEditor_Render(ed, 1280, 720, t, false);
    EXPECT_FALSE(HudEditor_IsTextInputFocused(ed));

    HudEditor_Destroy(ed);
    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, EffectiveHealthWidgetAndFullscreenCanvasUx)
{
    // 1. Exact Warfork armor-protection EHP math (ARMOR_PROTECTION = 0.66, ARMOR_DEGRADATION = 0.66)
    {
        hud_telemetry_t t;
        HudTelemetryInit(&t);
        t.health = HUD_STAT_NOTSET; t.armor = 100;
        EXPECT_EQ(HudComputeEffectiveHealth(&t), HUD_STAT_NOTSET);

        t.health = 0; t.armor = 100;
        EXPECT_EQ(HudComputeEffectiveHealth(&t), 0);

        t.health = 100; t.armor = 0;
        EXPECT_EQ(HudComputeEffectiveHealth(&t), 100);

        t.health = 100; t.armor = 100;
        EXPECT_EQ(HudComputeEffectiveHealth(&t), 200);

        t.health = 100; t.armor = 150;
        EXPECT_EQ(HudComputeEffectiveHealth(&t), 250);

        // Health-limited cases: health reaches 0 before armor is depleted
        t.health = 50; t.armor = 150;
        EXPECT_EQ(HudComputeEffectiveHealth(&t), 147);

        t.health = 25; t.armor = 100;
        EXPECT_EQ(HudComputeEffectiveHealth(&t), 74);

        // Instagib ignores armor
        t.health = 100; t.armor = 100; t.instagib = true;
        EXPECT_EQ(HudComputeEffectiveHealth(&t), 100);
    }

    // 2. HUD_W_EFFECTIVE_HEALTH rendering, effective_health color rule, and .hud round-trip
    {
        MockHostState state;
        hud_host_t host = MakeMockHost(&state);
        hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);

        const char *ehp_hud =
            "hud \"EhpTest\"\n"
            "{\n"
            "    widget ehp {\n"
            "        type effective_health;\n"
            "        anchor center bottom;\n"
            "        pivot center bottom;\n"
            "        pos 0hu -20hu;\n"
            "        size 64hu 20hu;\n"
            "        show_icon 0;\n"
            "        show_bar 0;\n"
            "        show_value 1;\n"
            "        max_value 200;\n"
            "        fg 1.0 1.0 1.0 1.0;\n"
            "        rule effective_health < 150 { fg 1.0 0.2 0.2 1.0; }\n"
            "    }\n"
            "}\n";
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(ehp_hud, std::strlen(ehp_hud), prof.get()));
        ASSERT_EQ(prof->num_widgets, 1);
        EXPECT_EQ(prof->widgets[0].type, HUD_W_EFFECTIVE_HEALTH);
        EXPECT_EQ(prof->widgets[0].style.rules[0].stat_id, HUD_STAT_EFFECTIVE_HEALTH);

        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_CA, 12345u);
        telem.health = 50;
        telem.armor = 150;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        EXPECT_TRUE(HasExactText(state, "147"));
        ASSERT_GE((int)state.texts.size(), 1);
        EXPECT_NEAR(state.texts[0].color[0], 1.0f, 1e-3f);
        EXPECT_NEAR(state.texts[0].color[1], 0.2f, 1e-3f);

        std::vector<char> ser(64u * 1024u, '\0');
        std::size_t n = 0;
        ASSERT_TRUE(HudFormatProfile(prof.get(), ser.data(), ser.size(), &n));
        std::unique_ptr<hud_profile_t> parsed(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(ser.data(), n, parsed.get()));
        ASSERT_EQ(parsed->num_widgets, 1);
        EXPECT_EQ(parsed->widgets[0].type, HUD_W_EFFECTIVE_HEALTH);
        EXPECT_EQ(parsed->widgets[0].style.rules[0].stat_id, HUD_STAT_EFFECTIVE_HEALTH);
    }

    // 3. Default editor mock preset is CA, and clicking blank space over fullscreen overlays does NOT select them
    {
        MockHostState state;
        hud_host_t host = MakeMockHost(&state);
        MockEditorVfs vfs;
        g_mock_vfs = &vfs;
        host.FS_FOpenFile = MockVfsOpen;
        host.FS_Read = MockVfsRead;
        host.FS_Write = MockVfsWrite;
        host.FS_FCloseFile = MockVfsClose;
        state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

        vfs.preset_read_path = "huds/fs_ux_test.hud";
        vfs.preset_read_data =
            "hud \"FsUxTest\"\n"
            "{\n"
            "    widget zoom   { type zoom; safe_area 0; pos 0px 0px; size 100% 100%; }\n"
            "    widget strafe { type strafe; safe_area 0; pos 0px 0px; size 100% 100%; fullscreen 1; }\n"
            "    widget box    { type custom_box; anchor left top; pivot left top; pos 40hu 40hu; size 30hu 20hu; }\n"
            "}\n";

        hud_editor_t *ed = HudEditor_Create(&host, "fs_ux_test", false);
        ASSERT_TRUE(ed != nullptr);
        EXPECT_EQ(HudEditor_GetMockPreset(ed), HUD_MOCK_CA);
        HudEditor_SetFitMode(ed, false);

        unsigned int t = 100u;
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // Click blank canvas area (x=400, y=400) where only fullscreen overlays exist
        HudEditor_MouseMove(ed, 400, 400);
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        EXPECT_TRUE(HasTextContaining(state, "Sel: 0"));

        HudEditor_Destroy(ed);
        g_mock_vfs = nullptr;
    }
}

UTEST(hud_editor_ux, SegmentedTexturedBarOverflowColorAndVerticalAlign)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);

    // 1. Segmented textured bar uses gfx/2d/progressbar sub-icons and accent_color for overflow (> 100)
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_HEALTH, "health", 10.0f, 10.0f, 300.0f, 44.0f);
        hud_widget_t &w = prof->widgets[0];
        w.style.show_icon = false;
        w.style.show_bar = true;
        w.style.bar_mode = HUD_BAR_SEGMENTED;
        w.style.show_value = false;
        w.style.fg_color[0] = 0.0f; w.style.fg_color[1] = 0.8f; w.style.fg_color[2] = 0.2f; w.style.fg_color[3] = 1.0f;
        w.style.accent_color[0] = 0.1f; w.style.accent_color[1] = 0.5f; w.style.accent_color[2] = 1.0f; w.style.accent_color[3] = 1.0f;
        CopyId(w.param_str, sizeof(w.param_str), "gfx/2d/progressbar");

        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_CA, 12345u);
        telem.health = 150;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        EXPECT_EQ(CountPicShader(state, "*white"), 0);
        EXPECT_GE(CountPicShader(state, "gfx/2d/progressbar"), 25); // 10 track + 10 base + 5 overflow
        bool found_overflow_accent = false;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (state.pics[i].shader_name == "gfx/2d/progressbar" &&
                RgbNear(state.pics[i].color, w.style.accent_color)) {
                found_overflow_accent = true;
                break;
            }
        }
        EXPECT_TRUE(found_overflow_accent);
    }

    // 2. Continuous textured bar uses custom accent_color for overflow slice
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_ARMOR, "armor", 10.0f, 10.0f, 300.0f, 44.0f);
        hud_widget_t &w = prof->widgets[0];
        w.style.show_icon = false;
        w.style.show_bar = true;
        w.style.bar_mode = HUD_BAR_HORIZONTAL;
        w.style.show_value = false;
        w.style.accent_color[0] = 1.0f; w.style.accent_color[1] = 0.4f; w.style.accent_color[2] = 0.0f; w.style.accent_color[3] = 1.0f;
        CopyId(w.param_str, sizeof(w.param_str), "gfx/2d/progressbar");

        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_CA, 12345u);
        telem.armor = 150;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        bool found_custom_overflow = false;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (state.pics[i].shader_name == "gfx/2d/progressbar" &&
                RgbNear(state.pics[i].color, w.style.accent_color)) {
                found_custom_overflow = true;
                break;
            }
        }
        EXPECT_TRUE(found_custom_overflow);
    }

    // 3. text_valign (top / middle / bottom) shifts value Y and round-trips through .hud
    {
        const char *va_hud =
            "hud \"VAlignTest\"\n"
            "{\n"
            "    widget health {\n"
            "        type health;\n"
            "        anchor left top; pivot left top;\n"
            "        pos 10px 10px; size 120px 60px;\n"
            "        show_icon 0; show_bar 0; show_value 1; numeric_sprites 0;\n"
            "        text_align center; text_valign top;\n"
            "    }\n"
            "}\n";
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(va_hud, std::strlen(va_hud), prof.get()));
        EXPECT_EQ((int)prof->widgets[0].style.text_valign, 1);

        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_CA, 12345u);
        telem.health = 100;

        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        ASSERT_EQ((int)state.texts.size(), 1);
        const int y_top = state.texts[0].y;

        prof->widgets[0].style.text_valign = 0; // middle
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        ASSERT_EQ((int)state.texts.size(), 1);
        const int y_mid = state.texts[0].y;

        prof->widgets[0].style.text_valign = 2; // bottom
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        ASSERT_EQ((int)state.texts.size(), 1);
        const int y_bot = state.texts[0].y;

        EXPECT_LT(y_top, y_mid);
        EXPECT_LT(y_mid, y_bot);

        std::vector<char> ser(32u * 1024u, '\0');
        std::size_t n = 0;
        ASSERT_TRUE(HudFormatProfile(prof.get(), ser.data(), ser.size(), &n));
        std::unique_ptr<hud_profile_t> rt(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(ser.data(), n, rt.get()));
        EXPECT_EQ((int)rt->widgets[0].style.text_valign, 2);
    }
}

UTEST(hud_editor_ux, OverlapPreservingDragAndLegacyHudImport)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    MockEditorVfs vfs;
    g_mock_vfs = &vfs;
    host.FS_FOpenFile = MockVfsOpen;
    host.FS_Read = MockVfsRead;
    host.FS_Write = MockVfsWrite;
    host.FS_FCloseFile = MockVfsClose;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    // 1. Selecting an underlying widget (as from Outliner) and dragging over an overlapping top widget moves the selected one
    {
        vfs.preset_read_path = "huds/overlap_drag.hud";
        vfs.preset_read_data =
            "hud \"OverlapDrag\"\n"
            "{\n"
            "    grid 0.5\n"
            "    widget under_box { type custom_box; z_order 5;  anchor left top; pivot left top; pos 40hu 40hu; size 40hu 20hu; }\n"
            "    widget top_box   { type custom_box; z_order 10; anchor left top; pivot left top; pos 40hu 40hu; size 40hu 20hu; }\n"
            "}\n";
        hud_editor_t *ed = HudEditor_Create(&host, "overlap_drag", false);
        ASSERT_TRUE(ed != nullptr);
        HudEditor_SetFitMode(ed, false);

        unsigned int t = 100u;
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // Click 'under_box' in Outliner to select it
        int ox = 0, oy = 0;
        ASSERT_TRUE(FindMockTextPos(state, "under_box", false, &ox, &oy));
        EditorClickAt(ed, state, 1280, 720, ox + 6, oy + 4, t, false);

        // Now drag on the overlapping canvas center of under_box/top_box
        const float orig_under_x = HudEditor_GetProfile(ed)->widgets[0].x.value;
        const float orig_top_x   = HudEditor_GetProfile(ed)->widgets[1].x.value;
        float sx = 0.0f, sy = 0.0f;
        HudEditor_CanvasToScreen(ed,
                                 (float)HudEditor_GetProfile(ed)->widgets[0].resolved_x + 20.0f,
                                 (float)HudEditor_GetProfile(ed)->widgets[0].resolved_y + 10.0f,
                                 &sx, &sy);
        const int mx = (int)std::lroundf(sx);
        const int my = (int)std::lroundf(sy);
        HudEditor_MouseMove(ed, mx, my);
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        HudEditor_MouseMove(ed, mx + 40, my);
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
        HudEditor_Render(ed, 1280, 720, t, false);

        // under_box moved, top_box stayed put!
        EXPECT_GT(HudEditor_GetProfile(ed)->widgets[0].x.value, orig_under_x + 10.0f);
        EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[1].x.value, orig_top_x, 1e-3f);
        HudEditor_Destroy(ed);
    }

    // 2. Opening a legacy .hud auto-offers conversion modal, and converting produces valid round-tripping native profile
    {
        vfs.preset_read_path = "huds/legacy_sample.hud";
        vfs.preset_read_data =
            "setFontFamily con_fontSystem\n"
            "setFontSize con_fontSystemSmall\n"
            "setScale #DEFAULTSCALE\n"
            "drawCrossHair\n"
            "setAlign #CENTER #TOP\n"
            "setCursor 400 10\n"
            "drawClock\n"
            "if %RACE == 0\n"
            "if %HEALTH != #NOTSET\n"
            "setAlign #LEFT #BOTTOM\n"
            "setCursor 10 580\n"
            "setSize 180 24\n"
            "if %HEALTH < 25\n"
            "setColor 1 0.1 0.1 1\n"
            "endif\n"
            "drawPicBar %HEALTH 100 gfx/2d/progressbar\n"
            "drawNum %HEALTH\n"
            "endif\n"
            "endif\n"
            "if %SCOREBOARD == 1\n"
            "setCursor 0 0\n"
            "setAlign 0 0\n"
            "setSize 800 600\n"
            "setColor 0 0 0 0.3\n"
            "drawPicByName *whiteImage\n"
            "endif\n";

        hud_editor_t *ed = HudEditor_Create(&host, "legacy_sample", false);
        ASSERT_TRUE(ed != nullptr);
        EXPECT_TRUE(HudEditor_IsLoadedAsTemplate(ed));
        EXPECT_TRUE(HudEditor_GetLegacyImportModalOpen(ed));

        char summary[256] = { 0 };
        ASSERT_TRUE(HudEditor_ConvertCurrentLegacy(ed, summary, sizeof(summary)));
        EXPECT_FALSE(HudEditor_GetLegacyImportModalOpen(ed));
        EXPECT_TRUE(HudEditor_IsLoadedAsTemplate(ed)); // safe: Save prompts Save As
        EXPECT_TRUE(HudEditor_IsDirty(ed));

        const hud_profile_t *p = HudEditor_GetProfile(ed);
        ASSERT_GE(p->num_widgets, 4);
        bool has_crosshair = false, has_clock = false, has_health = false, has_sb = false;
        for (int i = 0; i < p->num_widgets; ++i) {
            if (p->widgets[i].type == HUD_W_CROSSHAIR) has_crosshair = true;
            if (p->widgets[i].type == HUD_W_CLOCK)     has_clock = true;
            if (p->widgets[i].type == HUD_W_HEALTH) {
                has_health = true;
                EXPECT_TRUE(p->widgets[i].style.show_bar);
                EXPECT_TRUE(p->widgets[i].style.show_value);
                EXPECT_STREQ(p->widgets[i].param_str, "gfx/2d/progressbar");
                EXPECT_GE((int)p->widgets[i].style.num_rules, 1);
                EXPECT_TRUE((p->widgets[i].vis_forbid & HUD_VIS_RACE_MODE) != 0u);
            }
            if (p->widgets[i].type == HUD_W_CUSTOM_BOX &&
                (p->widgets[i].vis_state_all & HUD_VIS_SCOREBOARD) != 0u) {
                has_sb = true;
            }
        }
        EXPECT_TRUE(has_crosshair);
        EXPECT_TRUE(has_clock);
        EXPECT_TRUE(has_health);
        EXPECT_TRUE(has_sb);

        // Verify converted profile serializes & parses cleanly
        std::vector<char> ser(128u * 1024u, '\0');
        std::size_t n = 0;
        ASSERT_TRUE(HudFormatProfile(p, ser.data(), ser.size(), &n));
        std::unique_ptr<hud_profile_t> rt(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(ser.data(), n, rt.get()));
        EXPECT_EQ(rt->num_widgets, p->num_widgets);

        HudEditor_Destroy(ed);
    }

    g_mock_vfs = nullptr;
}

UTEST(hud_editor_ux, SegmentedBarSegmentSizeAndGapControl)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);

    // 1. Parse & canonical format round-trip for bar_segments and bar_segment_gap
    {
        const char *src =
            "hud \"SegRoundTrip\"\n"
            "{\n"
            "    widget health { type health; show_bar 1; bar_mode segmented; bar_segments 4; bar_segment_gap 2.0; pos 10hu 10hu; size 100hu 20hu; }\n"
            "    widget armor  { type armor;  show_bar 1; bar_mode segmented; pos 10hu 40hu; size 100hu 20hu; }\n"
            "}\n";
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(src, std::strlen(src), prof.get()));
        ASSERT_EQ(prof->num_widgets, 2);
        EXPECT_EQ((int)prof->widgets[0].style.bar_segments, 4);
        EXPECT_NEAR(prof->widgets[0].style.bar_segment_gap, 2.0f, 1e-4f);
        EXPECT_EQ((int)prof->widgets[1].style.bar_segments, 10);
        EXPECT_NEAR(prof->widgets[1].style.bar_segment_gap, 0.5f, 1e-4f);

        std::vector<char> ser(16u * 1024u, '\0');
        std::size_t n = 0;
        ASSERT_TRUE(HudFormatProfile(prof.get(), ser.data(), ser.size(), &n));
        std::string out(ser.data(), n);
        EXPECT_NE(out.find("bar_segments    4"), std::string::npos);
        EXPECT_NE(out.find("bar_segment_gap 2"), std::string::npos);

        std::unique_ptr<hud_profile_t> rt(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(out.c_str(), out.size(), rt.get()));
        EXPECT_EQ((int)rt->widgets[0].style.bar_segments, 4);
        EXPECT_NEAR(rt->widgets[0].style.bar_segment_gap, 2.0f, 1e-4f);
        EXPECT_EQ((int)rt->widgets[1].style.bar_segments, 10);
        EXPECT_NEAR(rt->widgets[1].style.bar_segment_gap, 0.5f, 1e-4f);
    }

    // 2. Textured segmented bar respects bar_segments (4 wide vs 20 narrow) & bar_segment_gap
    {
        auto renderSegTextured = [&](int segs, float gap_hu, int *out_track_count, int *out_seg_w) {
            std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
            InitSingleWidgetProfile(prof.get(), HUD_W_HEALTH, "health", 10.0f, 10.0f, 300.0f, 40.0f);
            hud_widget_t &w = prof->widgets[0];
            w.style.show_icon = false;
            w.style.show_bar = true;
            w.style.bar_mode = HUD_BAR_SEGMENTED;
            w.style.bar_segments = (std::uint8_t)segs;
            w.style.bar_segment_gap = gap_hu;
            w.style.show_value = false;
            w.style.fg_color[0] = 0.0f; w.style.fg_color[1] = 0.9f; w.style.fg_color[2] = 0.2f; w.style.fg_color[3] = 1.0f;
            CopyId(w.param_str, sizeof(w.param_str), "gfx/2d/progressbar");

            hud_telemetry_t telem;
            HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING, 1000u);
            telem.health = 0; // draw track slices only for unambiguous count/width check

            state.ClearDraws();
            HudDrawFrame(&host, prof.get(), &vp, &telem);

            int cnt = 0;
            int first_w = 0;
            for (std::size_t i = 0; i < state.pics.size(); ++i) {
                if (state.pics[i].shader_name == "gfx/2d/progressbar") {
                    if (cnt == 0) first_w = state.pics[i].w;
                    ++cnt;
                }
            }
            *out_track_count = cnt;
            *out_seg_w = first_w;
        };

        int cnt4 = 0, w4_tight = 0, cnt4_wide = 0, w4_wide = 0, cnt20 = 0, w20 = 0;
        renderSegTextured(4, 0.5f, &cnt4, &w4_tight);
        renderSegTextured(4, 3.0f, &cnt4_wide, &w4_wide);
        renderSegTextured(20, 0.5f, &cnt20, &w20);
        EXPECT_EQ(cnt4, 4);
        EXPECT_EQ(cnt4_wide, 4);
        EXPECT_EQ(cnt20, 20);
        EXPECT_GT(w4_tight, w20 * 3);     // 4 segments are much wider than 20 segments
        EXPECT_LT(w4_wide, w4_tight);     // larger gap shrinks each segment width
    }

    // 3. Vector segmented bars across effective_health, speed, custom_bar, download honor bar_segments
    {
        const hud_widget_type_t types[4] = {
            HUD_W_EFFECTIVE_HEALTH, HUD_W_SPEED, HUD_W_CUSTOM_BAR, HUD_W_DOWNLOAD
        };
        for (int ti = 0; ti < 4; ++ti) {
            std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
            InitSingleWidgetProfile(prof.get(), types[ti], "seg_w", 10.0f, 10.0f, 240.0f, 30.0f);
            hud_widget_t &w = prof->widgets[0];
            w.style.show_icon = false;
            w.style.show_bar = true;
            w.style.bar_mode = HUD_BAR_SEGMENTED;
            w.style.bar_segments = 5;
            w.style.bar_segment_gap = 1.0f;
            w.style.show_value = false;
            w.style.fg_color[0] = 0.2f; w.style.fg_color[1] = 0.8f; w.style.fg_color[2] = 0.3f; w.style.fg_color[3] = 1.0f;
            w.style.accent_color[3] = 0.0f; // no overflow layer so fill rect count == segment count
            if (types[ti] == HUD_W_CUSTOM_BAR) {
                w.param_int[0] = HUD_STAT_HEALTH;
                w.param_float[0] = 100.0f;
            } else if (types[ti] == HUD_W_EFFECTIVE_HEALTH) {
                w.param_float[0] = 100.0f;
            }
            hud_telemetry_t telem;
            HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING, 1000u);
            telem.health = 100;
            telem.armor = 0;
            telem.show_speed = 1;
            telem.speed = 1000;
            telem.download_active = true;
            telem.download_percent = 100.0f;

            state.ClearDraws();
            HudDrawFrame(&host, prof.get(), &vp, &telem);

            int fill_rects = 0;
            for (std::size_t i = 0; i < state.pics.size(); ++i) {
                if (state.pics[i].shader_name == "*white" &&
                    state.pics[i].color[1] > 0.7f && state.pics[i].color[0] < 0.3f) {
                    ++fill_rects;
                }
            }
            EXPECT_EQ(fill_rects, 5);
        }
    }

    // 4. Editor Inspector shows "Segments" and "Seg Gap" only when bar_mode == segmented
    {
        MockEditorVfs vfs;
        g_mock_vfs = &vfs;
        host.FS_FOpenFile = MockVfsOpen;
        host.FS_Read = MockVfsRead;
        host.FS_Write = MockVfsWrite;
        host.FS_FCloseFile = MockVfsClose;
        state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

        vfs.preset_read_path = "huds/seg_ui.hud";
        vfs.preset_read_data =
            "hud \"SegUi\"\n"
            "{\n"
            "    widget health { type health; show_bar 1; bar_mode segmented; bar_segments 4; pos 20hu 20hu; size 120hu 24hu; }\n"
            "}\n";
        hud_editor_t *ed = HudEditor_Create(&host, "seg_ui", false);
        ASSERT_TRUE(ed != nullptr);
        unsigned int t = 100u;
        HudEditor_KeyEvent(ed, HUD_ED_KEY_TAB, true);
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // Scroll inspector to "Elements & Layout" and expand it
        HudEditor_MouseMove(ed, 1120, 500);
        int ex = 0, ey = 0;
        for (int step = 0; step < 24; ++step) {
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
            if (FindMockTextPos(state, "Elements & Layout", true, &ex, &ey) && ey >= 300 && ey <= 660) break;
            HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
        }
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        ASSERT_TRUE(FindMockTextPos(state, "Elements & Layout", true, &ex, &ey));
        EditorClickAt(ed, state, 1280, 720, ex + 20, ey + 4, t, false);

        bool saw_segments = false, saw_gap = false;
        HudEditor_MouseMove(ed, 1120, 500);
        for (int step = 0; step < 12; ++step) {
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
            int tx = 0, ty = 0;
            if (FindMockTextPos(state, "Segments", true, &tx, &ty)) saw_segments = true;
            if (FindMockTextPos(state, "Seg Gap", true, &tx, &ty))  saw_gap = true;
            if (saw_segments && saw_gap) break;
            HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
        }
        EXPECT_TRUE(saw_segments);
        EXPECT_TRUE(saw_gap);
        HudEditor_Destroy(ed);

        // Horizontal bar_mode hides Segments & Seg Gap even when Elements & Layout is expanded
        vfs.preset_read_path = "huds/horiz_ui.hud";
        vfs.preset_read_data =
            "hud \"HorizUi\"\n"
            "{\n"
            "    widget health { type health; show_bar 1; bar_mode horizontal; pos 20hu 20hu; size 120hu 24hu; }\n"
            "}\n";
        hud_editor_t *ed2 = HudEditor_Create(&host, "horiz_ui", false);
        ASSERT_TRUE(ed2 != nullptr);
        HudEditor_KeyEvent(ed2, HUD_ED_KEY_TAB, true);
        HudEditor_Render(ed2, 1280, 720, t, false);
        t += 16u;
        HudEditor_MouseMove(ed2, 1120, 500);
        for (int step = 0; step < 24; ++step) {
            state.ClearDraws();
            HudEditor_Render(ed2, 1280, 720, t, false);
            t += 16u;
            if (FindMockTextPos(state, "Elements & Layout", true, &ex, &ey) && ey >= 300 && ey <= 660) break;
            HudEditor_KeyEvent(ed2, HUD_ED_KEY_MWHEELDOWN, true);
        }
        state.ClearDraws();
        HudEditor_Render(ed2, 1280, 720, t, false);
        t += 16u;
        ASSERT_TRUE(FindMockTextPos(state, "Elements & Layout", true, &ex, &ey));
        EditorClickAt(ed2, state, 1280, 720, ex + 20, ey + 4, t, false);

        bool saw_seg_h = false, saw_gap_h = false;
        HudEditor_MouseMove(ed2, 1120, 500);
        for (int step = 0; step < 12; ++step) {
            state.ClearDraws();
            HudEditor_Render(ed2, 1280, 720, t, false);
            t += 16u;
            int tx = 0, ty = 0;
            if (FindMockTextPos(state, "Segments", true, &tx, &ty)) saw_seg_h = true;
            if (FindMockTextPos(state, "Seg Gap", true, &tx, &ty))  saw_gap_h = true;
            HudEditor_KeyEvent(ed2, HUD_ED_KEY_MWHEELDOWN, true);
        }
        EXPECT_FALSE(saw_seg_h);
        EXPECT_FALSE(saw_gap_h);

        HudEditor_Destroy(ed2);
        g_mock_vfs = nullptr;
    }
}

#endif // HUD_TEST_WITH_EDITOR

UTEST(hud_visual_parity, ScoresTeamColorFlagAndPickupClockPrefix)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);

    // 1. scores_team honors team_color 0 (uses fg color) vs team_color 1 (uses team colors)
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
        HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING, 12345u);
        telem->team_based = true;
        telem->team = HUD_TEAM_ALPHA;
        telem->score_alpha = 7;
        telem->score_beta = 4;
        telem->team_alpha_color[0] = 1.0f; telem->team_alpha_color[1] = 0.2f; telem->team_alpha_color[2] = 0.2f; telem->team_alpha_color[3] = 1.0f;
        telem->team_beta_color[0]  = 0.2f; telem->team_beta_color[1]  = 0.4f; telem->team_beta_color[2]  = 1.0f; telem->team_beta_color[3]  = 1.0f;

        InitSingleWidgetProfile(prof.get(), HUD_W_SCORES_TEAM, "scores_team", 0.0f, 0.0f, 220.0f, 20.0f);
        prof->widgets[0].style.numeric_sprites = false;
        prof->widgets[0].style.text_shadow = false;
        prof->widgets[0].style.use_team_color = false;
        prof->widgets[0].style.fg_color[0] = 1.0f; prof->widgets[0].style.fg_color[1] = 1.0f;
        prof->widgets[0].style.fg_color[2] = 1.0f; prof->widgets[0].style.fg_color[3] = 1.0f;

        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        ASSERT_EQ((int)state.texts.size(), 2);
        EXPECT_NEAR(state.texts[0].color[0], 1.0f, 1e-4f);
        EXPECT_NEAR(state.texts[0].color[1], 1.0f, 1e-4f);
        EXPECT_NEAR(state.texts[0].color[2], 1.0f, 1e-4f);
        EXPECT_NEAR(state.texts[1].color[0], 1.0f, 1e-4f);
        EXPECT_NEAR(state.texts[1].color[1], 1.0f, 1e-4f);
        EXPECT_NEAR(state.texts[1].color[2], 1.0f, 1e-4f);

        prof->widgets[0].style.use_team_color = true;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        ASSERT_EQ((int)state.texts.size(), 2);
        EXPECT_NEAR(state.texts[0].color[0], 1.0f, 1e-4f);
        EXPECT_NEAR(state.texts[0].color[1], 0.2f, 1e-4f);
        EXPECT_NEAR(state.texts[1].color[2], 1.0f, 1e-4f);
        EXPECT_NEAR(state.texts[1].color[0], 0.2f, 1e-4f);
    }

    // 2. pickup honors show_label 1 (prepends MM:SS clock) vs show_label 0 (item name only)
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        std::unique_ptr<hud_telemetry_t> telem(new hud_telemetry_t);
        HudTelemetryMakeMock(telem.get(), HUD_MOCK_PLAYING, 12345u);
        telem->show_pickup = 1;
        telem->pickup_item = HUD_ITEM_ARMOR_GA;
        CopyId(telem->pickup_name, sizeof(telem->pickup_name), "Green Armor");
        telem->clock_ms = 65000; // 01:05

        InitSingleWidgetProfile(prof.get(), HUD_W_PICKUP, "pickup", 10.0f, 10.0f, 220.0f, 20.0f);
        prof->widgets[0].style.show_icon = false;
        prof->widgets[0].style.text_shadow = false;
        prof->widgets[0].style.show_label = false;

        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_TRUE(HasExactText(state, "Green Armor"));

        prof->widgets[0].style.show_label = true;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, telem.get());
        EXPECT_TRUE(HasExactText(state, "01:05  Green Armor"));
    }
}

// ============================================================================
// Round 1 Adversarial & Regression Tests
// ============================================================================

namespace {

static int g_r1_regpic_calls = 0;
static int g_r1_regpic_gen = 0;
static std::string g_r1_last_regpic_name;

shader_s *R1MockRegisterPic(const char *name)
{
    ++g_r1_regpic_calls;
    g_r1_last_regpic_name = name ? name : "";
    std::uintptr_t h = 0x10000u + static_cast<std::uintptr_t>(g_r1_regpic_gen) * 0x1000u;
    if (name) {
        for (const char *p = name; *p; ++p) {
            h = (h * 131u) ^ static_cast<unsigned char>(*p);
        }
    }
    h = (h & 0x7FFFFFu) | 0x2000000u;
    return reinterpret_cast<shader_s *>(h);
}

static int g_r1_regfont_calls = 0;
static int g_r1_regspecial_calls = 0;
static std::string g_r1_last_font_family;
static std::string g_r1_sys_font_cvar = "Droid Sans";

qfontface_s *R1MockRegisterFont(const char *family, int style, unsigned int size)
{
    (void)style;
    ++g_r1_regfont_calls;
    g_r1_last_font_family = family ? family : "";
    std::uintptr_t h = 0x1000u + size;
    if (family) {
        for (const char *p = family; *p; ++p) {
            h += static_cast<unsigned char>(*p) * 31u;
        }
    }
    return reinterpret_cast<qfontface_s *>(h);
}

qfontface_s *R1MockRegisterSpecialFont(const char *family, int style, unsigned int size)
{
    (void)style;
    ++g_r1_regspecial_calls;
    std::uintptr_t h = 0x20000u + size;
    if (family) {
        for (const char *p = family; *p; ++p) {
            h += static_cast<unsigned char>(*p) * 17u;
        }
    }
    return reinterpret_cast<qfontface_s *>(h);
}

const char *R1MockCvarString(const char *name)
{
    if (name && std::strcmp(name, "con_fontSystemFamily") == 0) {
        return g_r1_sys_font_cvar.c_str();
    }
    if (name && std::strcmp(name, "con_fontSystemMonoFamily") == 0) {
        return "Droid Sans Mono";
    }
    return "";
}

} // namespace

UTEST(hud_round1, InvalidateShaderCacheRefreshesCoreAndInfoWidgets)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    host.RegisterPic = R1MockRegisterPic;
    g_r1_regpic_calls = 0;
    g_r1_regpic_gen = 1;

    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);
    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    HudProfileInitEmpty(prof.get());
    prof->num_widgets = 2;

    // Core textured widget: health icon
    HudWidgetInitDefault(&prof->widgets[0], HUD_W_HEALTH);
    CopyId(prof->widgets[0].id, sizeof(prof->widgets[0].id), "hp");
    prof->widgets[0].anchor_h = HUD_ANCHOR_LEFT; prof->widgets[0].anchor_v = HUD_ANCHOR_TOP;
    prof->widgets[0].pivot_h = HUD_ANCHOR_LEFT;  prof->widgets[0].pivot_v = HUD_ANCHOR_TOP;
    prof->widgets[0].x = HudDimPx(10.0f); prof->widgets[0].y = HudDimPx(10.0f);
    prof->widgets[0].w = HudDimPx(120.0f); prof->widgets[0].h = HudDimPx(32.0f);
    prof->widgets[0].style.show_icon = true;
    prof->widgets[0].style.show_bar = false;
    prof->widgets[0].style.show_value = false;

    // Info textured widget: net icon (gfx/hud/net)
    HudWidgetInitDefault(&prof->widgets[1], HUD_W_NET_ICON);
    CopyId(prof->widgets[1].id, sizeof(prof->widgets[1].id), "net");
    prof->widgets[1].anchor_h = HUD_ANCHOR_LEFT; prof->widgets[1].anchor_v = HUD_ANCHOR_TOP;
    prof->widgets[1].pivot_h = HUD_ANCHOR_LEFT;  prof->widgets[1].pivot_v = HUD_ANCHOR_TOP;
    prof->widgets[1].x = HudDimPx(150.0f); prof->widgets[1].y = HudDimPx(10.0f);
    prof->widgets[1].w = HudDimPx(32.0f);  prof->widgets[1].h = HudDimPx(32.0f);
    HudResolveParents(prof.get());

    hud_telemetry_t telem;
    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.health = 100;
    telem.demo_playing = false;
    telem.net_lagging = true;

    HudInvalidateShaderCache();
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, &telem);
    ASSERT_EQ((int)state.pics.size(), 2);
    const shader_s *core_sh1 = state.pics[0].shader;
    const shader_s *info_sh1 = state.pics[1].shader;
    EXPECT_EQ(g_r1_regpic_calls, 2);

    // Steady-state second frame uses cached shader pointers (0 new RegisterPic calls)
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, &telem);
    ASSERT_EQ((int)state.pics.size(), 2);
    EXPECT_EQ(g_r1_regpic_calls, 2);
    EXPECT_EQ(state.pics[0].shader, core_sh1);
    EXPECT_EQ(state.pics[1].shader, info_sh1);

    // Bump generation while keeping host / user / RegisterPic pointers identical, then invalidate
    g_r1_regpic_gen = 2;
    HudInvalidateShaderCache();
    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, &telem);
    ASSERT_EQ((int)state.pics.size(), 2);
    EXPECT_EQ(g_r1_regpic_calls, 4);
    EXPECT_TRUE(state.pics[0].shader != core_sh1);
    EXPECT_TRUE(state.pics[1].shader != info_sh1);
}

UTEST(hud_round1, ZoomWidgetBalancedAtFullScissorStack)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1920; state.cur_scissor.h = 1080;

    HudResetScissorStack();
    for (int i = 0; i < HUD_MAX_SCISSOR_DEPTH; ++i) {
        ASSERT_TRUE(HudPushScissor(&host, 0, 0, 1920, 1080));
    }
    ASSERT_EQ(HudGetScissorStackDepth(), HUD_MAX_SCISSOR_DEPTH);

    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    InitSingleWidgetProfile(prof.get(), HUD_W_ZOOM, "zoom", 0.0f, 0.0f, 1920.0f, 1080.0f);
    prof->widgets[0].use_safe_area = false;
    prof->widgets[0].style.fg_color[3] = 1.0f;

    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);
    hud_telemetry_t telem;
    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.zoomed = true;
    telem.show_zoom_effect = 1;

    state.ClearDraws();
    HudDrawFrame(&host, prof.get(), &vp, &telem);
    EXPECT_EQ(HudGetScissorStackDepth(), HUD_MAX_SCISSOR_DEPTH);
    EXPECT_GE((int)state.pics.size(), 1);

    HudResetScissorStack();
    EXPECT_EQ(HudGetScissorStackDepth(), 0);
}

UTEST(hud_round1, NumericOverflowNaNSubnormalAndLongWrappedTextHardening)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const float bg[4]   = { 0.1f, 0.1f, 0.1f, 0.5f };
    const float fill[4] = { 0.2f, 0.8f, 0.2f, 1.0f };
    const float over[4] = { 0.2f, 0.8f, 1.0f, 1.0f };
    const float nan_val = std::numeric_limits<float>::quiet_NaN();
    const float inf_val = std::numeric_limits<float>::infinity();

    // 1. HudDrawProgressBar: segments=100000000 (capped <= 256) and w=16777216, segments=200 (no int32 overflow)
    state.ClearDraws();
    HudDrawProgressBar(&host, 0, 0, 400, 20, 100.0f, 100.0f, bg, fill, over, false, true, 100000000, 1);
    EXPECT_LE((int)state.pics.size(), 260);
    EXPECT_GT((int)state.pics.size(), 2);

    state.ClearDraws();
    HudDrawProgressBar(&host, 0, 0, 16777216, 20, 50.0f, 100.0f, bg, fill, over, false, true, 200, 1);
    EXPECT_GT((int)state.pics.size(), 10);
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        EXPECT_GT(state.pics[i].w, 0);
        EXPECT_GE(state.pics[i].x, 0);
    }

    // NaN value/max_value progress bar must not draw fill or overstack
    state.ClearDraws();
    HudDrawProgressBar(&host, 0, 0, 200, 20, nan_val, 100.0f, bg, fill, over);
    HudDrawProgressBar(&host, 0, 0, 200, 20, 50.0f, nan_val, bg, fill, over);
    for (std::size_t i = 0; i < state.pics.size(); ++i) {
        EXPECT_FALSE(ColorNear(state.pics[i].color, fill));
        EXPECT_FALSE(ColorNear(state.pics[i].color, over));
    }

    // 2. HudDrawBorder with INT_MAX must not signed-overflow (2 * border_px)
    state.ClearDraws();
    HudDrawBorder(&host, 10, 20, 100, 50, INT_MAX, fill);
    ASSERT_EQ((int)state.pics.size(), 1);
    EXPECT_EQ(state.pics[0].x, 10);
    EXPECT_EQ(state.pics[0].y, 20);
    EXPECT_EQ(state.pics[0].w, 100);
    EXPECT_EQ(state.pics[0].h, 50);

    // 3. HudDrawLine with 1e15f and NaN
    state.ClearDraws();
    HudDrawLine(&host, 1e15f, 0.0f, 1e15f, 100.0f, 2.0f, fill);
    HudDrawLine(&host, nan_val, 0.0f, 50.0f, 50.0f, 2.0f, fill);
    HudDrawLine(&host, 0.0f, 0.0f, 50.0f, 50.0f, nan_val, fill);
    HudDrawLine(&host, 0.0f, 0.0f, 1e15f, 1e15f, 2.0f, fill);
    EXPECT_TRUE(true);

    // 4. Clamp01(NaN) in damage indicator & HUD_W_EFFECTIVE_HEALTH / HUD_W_CUSTOM_BAR with NaN/Inf/1e12f
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_DAMAGE_INDICATOR, "dmg", 0.0f, 0.0f, 1920.0f, 1080.0f);
        prof->widgets[0].style.fg_color[3] = nan_val;
        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
        telem.damage_dir[0] = 0.5f;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            EXPECT_TRUE(std::isfinite(state.pics[i].color[3]));
            EXPECT_NEAR(state.pics[i].color[3], 0.0f, 1e-6f);
        }
    }
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_EFFECTIVE_HEALTH, "ehp", 10.0f, 10.0f, 200.0f, 40.0f);
        prof->widgets[0].style.show_bar = true;
        prof->widgets[0].style.bar_mode = HUD_BAR_HORIZONTAL;
        prof->widgets[0].style.show_value = true;
        prof->widgets[0].style.numeric_sprites = false;
        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
        telem.health = 100; telem.armor = 100;

        const float bad_vals[3] = { nan_val, inf_val, 1e12f };
        for (int i = 0; i < 3; ++i) {
            prof->widgets[0].param_float[0] = bad_vals[i];
            state.ClearDraws();
            HudDrawFrame(&host, prof.get(), &vp, &telem);
            EXPECT_GE((int)state.texts.size(), 1);
        }

        InitSingleWidgetProfile(prof.get(), HUD_W_CUSTOM_BAR, "cbar", 10.0f, 10.0f, 200.0f, 40.0f);
        prof->widgets[0].param_int[0] = HUD_STAT_NONE;
        prof->widgets[0].style.show_value = true;
        for (int i = 0; i < 3; ++i) {
            prof->widgets[0].param_float[1] = bad_vals[i];
            state.ClearDraws();
            HudDrawFrame(&host, prof.get(), &vp, &telem);
            EXPECT_GE((int)state.texts.size(), 1);
        }
    }

    // 5. DrawWrappedTextBlock (via HUD_W_HELP_MESSAGE) with 400-byte single-line string does not drop >255B tail
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_HELP_MESSAGE, "help", 10.0f, 10.0f, 400.0f, 800.0f);
        prof->widgets[0].style.font_size = 6.0f;
        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
        telem.scoreboard_shown = false;
        telem.demo_playing = false;
        // Build 400-char single-line string with a unique sentinel at the tail (>255 bytes)
        std::string msg(380, 'A');
        for (std::size_t i = 20; i < 380; i += 20) msg[i] = ' ';
        msg += " TAIL_MARKER_400";
        std::snprintf(telem.help_message, sizeof(telem.help_message), "%s", msg.c_str());

        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        std::string combined;
        for (std::size_t i = 0; i < state.texts.size(); ++i) {
            combined += state.texts[i].text;
            combined.push_back(' ');
        }
        EXPECT_TRUE(combined.find("TAIL_MARKER_400") != std::string::npos);
        EXPECT_GT((int)state.texts.size(), 2);
    }

    // 6. HudPhysicalToVirtual with subnormal unit_px = 1e-38f stays finite
    {
        hud_viewport_t sub_vp = HudComputeViewport(1920, 1080, 1.0f);
        sub_vp.unit_px = 1e-38f;
        float hu_x = 0.0f, hu_y = 0.0f;
        HudPhysicalToVirtual(&sub_vp, 1920.0f, 1080.0f, &hu_x, &hu_y);
        EXPECT_TRUE(std::isfinite(hu_x));
        EXPECT_TRUE(std::isfinite(hu_y));

        const hud_viewport_t tiny_vp = HudComputeViewport(1920, 1080, 1e-30f);
        EXPECT_GE(tiny_vp.unit_px, 1e-4f);
        HudPhysicalToVirtual(&tiny_vp, 1920.0f, 1080.0f, &hu_x, &hu_y);
        EXPECT_TRUE(std::isfinite(hu_x));
        EXPECT_TRUE(std::isfinite(hu_y));
    }
}

UTEST(hud_round1, ParseCrossLineMissingOperandAndEmbeddedNul)
{
    // 1. Cross-line missing operand must not consume the next line's directive
    const char *src =
        "hud \"CrossLine\"\n"
        "{\n"
        "    widget w1 {\n"
        "        type health\n"
        "        pos 10\n"
        "        size 80 16\n"
        "        padding 4\n"
        "        fg 1 1 1 1\n"
        "    }\n"
        "}\n";
    hud_profile_t p;
    LogCapture logs;
    EXPECT_TRUE(HudParseProfile(src, std::strlen(src), &p, CaptureLogFn, &logs));
    EXPECT_GE((int)logs.messages.size(), 2);
    ASSERT_EQ(p.num_widgets, 1);
    EXPECT_NEAR(p.widgets[0].w.value, 80.0f, 1e-4f);
    EXPECT_NEAR(p.widgets[0].h.value, 16.0f, 1e-4f);
    EXPECT_NEAR(p.widgets[0].style.fg_color[0], 1.0f, 1e-4f);
    EXPECT_NEAR(p.widgets[0].style.fg_color[1], 1.0f, 1e-4f);
    EXPECT_NEAR(p.widgets[0].style.fg_color[2], 1.0f, 1e-4f);
    EXPECT_NEAR(p.widgets[0].style.fg_color[3], 1.0f, 1e-4f);

    // 2. Embedded '\0' bytes must be rejected safely by both HudIsNativeFormat & HudParseProfile
    const char nul_native[] = "hud \"X\" {\0 widget h { type health } }";
    EXPECT_FALSE(HudIsNativeFormat(nul_native, sizeof(nul_native) - 1));
    logs.messages.clear();
    EXPECT_FALSE(HudParseProfile(nul_native, sizeof(nul_native) - 1, &p, CaptureLogFn, &logs));

    const char nul_lead[] = "hud\0{ }";
    EXPECT_FALSE(HudIsNativeFormat(nul_lead, sizeof(nul_lead) - 1));
}

UTEST(hud_round1, HotPathFontCachingCrosshairClockSublabelAndCvarSwitch)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    host.RegisterFont = R1MockRegisterFont;
    host.RegisterSpecialFont = R1MockRegisterSpecialFont;
    host.CvarString = R1MockCvarString;
    g_r1_regfont_calls = 0;
    g_r1_regspecial_calls = 0;
    g_r1_sys_font_cvar = "Droid Sans";

    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);
    std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
    HudProfileInitEmpty(prof.get());
    prof->num_widgets = 3;

    // 0: Crosshair (strong + regular)
    HudWidgetInitDefault(&prof->widgets[0], HUD_W_CROSSHAIR);
    CopyId(prof->widgets[0].id, sizeof(prof->widgets[0].id), "xhair");
    prof->widgets[0].w = HudDimPx(48.0f); prof->widgets[0].h = HudDimPx(48.0f);

    // 1: Warmup clock (triggers sublabel font cache)
    HudWidgetInitDefault(&prof->widgets[1], HUD_W_CLOCK);
    CopyId(prof->widgets[1].id, sizeof(prof->widgets[1].id), "clk");
    prof->widgets[1].w = HudDimPx(120.0f); prof->widgets[1].h = HudDimPx(48.0f);
    prof->widgets[1].style.show_label = true;

    // 2: FPS widget using con_fontSystem
    HudWidgetInitDefault(&prof->widgets[2], HUD_W_FPS);
    CopyId(prof->widgets[2].id, sizeof(prof->widgets[2].id), "fps");
    prof->widgets[2].w = HudDimPx(80.0f); prof->widgets[2].h = HudDimPx(24.0f);
    CopyId(prof->widgets[2].style.font_family, sizeof(prof->widgets[2].style.font_family), "con_fontSystem");
    HudResolveParents(prof.get());

    hud_telemetry_t telem;
    HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
    telem.warmup = true;
    telem.crosshair_is_strong = true;
    telem.crosshair_strong_index = 2;
    telem.crosshair_strong_size = 24;
    telem.crosshair_index = 1;
    telem.crosshair_size = 20;
    telem.fps = 250;

    HudInvalidateFontCache(prof.get());

    // Frame 1: warms caches
    HudDrawFrame(&host, prof.get(), &vp, &telem);
    const int after_f1_font = g_r1_regfont_calls;
    const int after_f1_spec = g_r1_regspecial_calls;
    EXPECT_GT(after_f1_font, 0);
    EXPECT_GT(after_f1_spec, 0);

    // Steady-state frames 2..5: zero extra RegisterFont/RegisterSpecialFont calls
    for (int f = 0; f < 4; ++f) {
        HudDrawFrame(&host, prof.get(), &vp, &telem);
    }
    EXPECT_EQ(g_r1_regfont_calls, after_f1_font);
    EXPECT_EQ(g_r1_regspecial_calls, after_f1_spec);

    // Runtime con_fontSystemFamily cvar change triggers re-registration on next frame
    g_r1_sys_font_cvar = "Virtue";
    HudDrawFrame(&host, prof.get(), &vp, &telem);
    EXPECT_GT(g_r1_regfont_calls, after_f1_font);
    EXPECT_STREQ(g_r1_last_font_family.c_str(), "Virtue");

    // Steady-state after cvar change: zero extra calls again
    const int after_switch = g_r1_regfont_calls;
    HudDrawFrame(&host, prof.get(), &vp, &telem);
    EXPECT_EQ(g_r1_regfont_calls, after_switch);
}

#ifdef HUD_TEST_WITH_EDITOR

namespace {

struct R1VfsFile {
    std::string path;
    std::string data;
};

struct R1MultiVfs {
    std::vector<R1VfsFile> files;
    std::vector<std::string> opened_reads;
    std::string last_written_path;
    std::string last_written_data;
    int read_pos[8];
    int read_idx[8];
    int next_handle;

    R1MultiVfs() : next_handle(1)
    {
        for (int i = 0; i < 8; ++i) { read_pos[i] = 0; read_idx[i] = -1; }
    }

    void SetFile(const char *path, const std::string &data)
    {
        for (std::size_t i = 0; i < files.size(); ++i) {
            if (files[i].path == path) { files[i].data = data; return; }
        }
        R1VfsFile f;
        f.path = path;
        f.data = data;
        files.push_back(f);
    }
};

static R1MultiVfs *g_r1_vfs = nullptr;

int R1VfsOpen(const char *filename, int *filenum, int mode)
{
    if (!g_r1_vfs || !filename || !filenum) {
        if (filenum) *filenum = 0;
        return -1;
    }
    if (mode == HUD_ED_FS_WRITE) {
        g_r1_vfs->last_written_path = filename;
        g_r1_vfs->last_written_data.clear();
        *filenum = 99;
        return 0;
    }
    g_r1_vfs->opened_reads.push_back(filename);
    for (std::size_t i = 0; i < g_r1_vfs->files.size(); ++i) {
        if (g_r1_vfs->files[i].path == filename) {
            const int h = (g_r1_vfs->next_handle++ % 7) + 1;
            g_r1_vfs->read_idx[h] = (int)i;
            g_r1_vfs->read_pos[h] = 0;
            *filenum = h;
            return (int)g_r1_vfs->files[i].data.size();
        }
    }
    *filenum = 0;
    return -1;
}

int R1VfsRead(void *buffer, std::size_t len, int file)
{
    if (!g_r1_vfs || file < 1 || file > 7 || !buffer) return 0;
    const int idx = g_r1_vfs->read_idx[file];
    if (idx < 0 || idx >= (int)g_r1_vfs->files.size()) return 0;
    const std::string &d = g_r1_vfs->files[(std::size_t)idx].data;
    const std::size_t avail = d.size() - (std::size_t)g_r1_vfs->read_pos[file];
    const std::size_t n = (len < avail) ? len : avail;
    if (n > 0) {
        std::memcpy(buffer, d.data() + g_r1_vfs->read_pos[file], n);
        g_r1_vfs->read_pos[file] += (int)n;
    }
    return (int)n;
}

int R1VfsWrite(const void *buffer, std::size_t len, int file)
{
    if (!g_r1_vfs || file != 99 || !buffer) return 0;
    g_r1_vfs->last_written_data.append(static_cast<const char *>(buffer), len);
    return (int)len;
}

void R1VfsClose(int file)
{
    (void)file;
}

int R1VfsGetFileList(const char *dir, const char *ext, char *buf, std::size_t bufsize, int start, int end)
{
    (void)dir; (void)ext; (void)start;
    if (!g_r1_vfs) return 0;
    int total = 0;
    std::size_t off = 0;
    for (std::size_t i = 0; i < g_r1_vfs->files.size(); ++i) {
        const std::string &p = g_r1_vfs->files[i].path;
        if (p.compare(0, 5, "huds/") != 0) continue;
        std::string fname = p.substr(5);
        if (fname.find('/') != std::string::npos) continue;
        if (!buf || bufsize == 0) {
            ++total;
            continue;
        }
        if (end > 0 && total >= end) break;
        if (off + fname.size() + 1 < bufsize) {
            std::memcpy(buf + off, fname.c_str(), fname.size() + 1);
            off += fname.size() + 1;
            ++total;
        }
    }
    if (buf && off < bufsize) {
        buf[off] = '\0';
    }
    return total;
}

} // namespace

UTEST(hud_round1, LegacyImporterHardeningSuite)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    R1MultiVfs vfs;
    g_r1_vfs = &vfs;
    host.FS_FOpenFile = R1VfsOpen;
    host.FS_Read = R1VfsRead;
    host.FS_Write = R1VfsWrite;
    host.FS_FCloseFile = R1VfsClose;

    // 1. 10,000 nested '(' / unary '-' recursion depth guard (must not overflow stack)
    {
        std::string deep = "setCursor ";
        for (int i = 0; i < 10000; ++i) deep += "(-";
        deep += "1";
        for (int i = 0; i < 10000; ++i) deep += ")";
        deep += " 20\ndrawClock\n";
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        hud_legacy_import_report_t rep = {};
        EXPECT_TRUE(HudImportLegacyBuffer(&host, "deep_expr", deep.data(), deep.size(), prof.get(), &rep));
        EXPECT_GE(prof->num_widgets, 1);
        EXPECT_TRUE(std::isfinite(prof->widgets[0].x.value));
    }

    // 2. (1e38 * 1e38) & 1 and NaN / Inf numeric guards
    {
        const char *num_script =
            "setCursor (1e38*1e38)&1 (1e38*1e38)|2\n"
            "setSize nan inf\n"
            "setAlign (1e38*1e38) -1e38\n"
            "drawClock\n";
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        EXPECT_TRUE(HudImportLegacyBuffer(&host, "num_guard", num_script, std::strlen(num_script), prof.get()));
        ASSERT_GE(prof->num_widgets, 1);
        EXPECT_TRUE(std::isfinite(prof->widgets[0].x.value));
        EXPECT_TRUE(std::isfinite(prof->widgets[0].y.value));
        EXPECT_TRUE(std::isfinite(prof->widgets[0].w.value));
        EXPECT_TRUE(std::isfinite(prof->widgets[0].h.value));
    }

    // 3. Path traversal rejection & aliased include cycle detection
    {
        vfs.SetFile("secret.hud", "drawClock\n");
        vfs.SetFile("huds/secret.hud", "drawClock\n");
        vfs.SetFile("huds/inc/a.hud", "include a.hud\ninclude inc/a\ninclude ../inc/a\ndrawNum %FPS\n");
        vfs.SetFile("huds/b.hud", "include b.hud\ndrawClock\n");

        const char *trav_script =
            "include ../../secret\n"
            "include ..\\secret\n"
            "include C:/secret\n"
            "include a\n"
            "include b\n";
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        vfs.opened_reads.clear();
        hud_legacy_import_report_t rep = {};
        EXPECT_TRUE(HudImportLegacyBuffer(&host, "trav", trav_script, std::strlen(trav_script), prof.get(), &rep));

        for (std::size_t i = 0; i < vfs.opened_reads.size(); ++i) {
            EXPECT_TRUE(vfs.opened_reads[i].find("secret") == std::string::npos);
            EXPECT_TRUE(vfs.opened_reads[i].find("..") == std::string::npos);
            EXPECT_TRUE(vfs.opened_reads[i].find(':') == std::string::npos);
        }
        EXPECT_LE(rep.includes_expanded, 4);
        EXPECT_GE(prof->num_widgets, 2);

        // base_name traversal must fail
        EXPECT_FALSE(HudImportLegacyProfile(&host, "../secret", prof.get()));
        EXPECT_FALSE(HudImportLegacyProfile(&host, "C:/secret", prof.get()));
    }

    // 4. Space-separated negative 2nd+ args: `setCursor 10 -20`
    {
        const char *neg_script =
            "setAlign #LEFT #TOP\n"
            "setCursor 10 -20\n"
            "setSize 100 30\n"
            "drawClock\n";
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        EXPECT_TRUE(HudImportLegacyBuffer(&host, "neg_arg", neg_script, std::strlen(neg_script), prof.get()));
        ASSERT_EQ(prof->num_widgets, 1);
        // If -20 had been parsed as 10 - 20 = -10 (only 1 arg), y would stay 0 instead of converting -20
        EXPECT_LT(prof->widgets[0].y.value, -1.0f);
    }

    // 5. 18 nested if/endif blocks: cond_overflow keeps outer if active until 18th endif
    {
        std::string nested = "if %RACE == 0\n";
        for (int i = 0; i < 17; ++i) nested += "if %TEAM != 0\n";
        for (int i = 0; i < 17; ++i) nested += "endif\n";
        nested += "drawClock\n"; // still inside outer `if %RACE == 0` -> must have HUD_VIS_RACE_MODE in vis_forbid
        nested += "endif\n";
        nested += "drawNum %FPS\n"; // outside all `if`s -> must NOT have HUD_VIS_RACE_MODE in vis_forbid

        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        EXPECT_TRUE(HudImportLegacyBuffer(&host, "cond18", nested.data(), nested.size(), prof.get()));
        ASSERT_GE(prof->num_widgets, 2);
        bool clock_forbids_race = false;
        bool fps_forbids_race = false;
        for (int i = 0; i < prof->num_widgets; ++i) {
            if (prof->widgets[i].type == HUD_W_CLOCK) {
                clock_forbids_race = (prof->widgets[i].vis_forbid & HUD_VIS_RACE_MODE) != 0u;
            }
            if (prof->widgets[i].type == HUD_W_FPS) {
                fps_forbids_race = (prof->widgets[i].vis_forbid & HUD_VIS_RACE_MODE) != 0u;
            }
        }
        EXPECT_TRUE(clock_forbids_race);
        EXPECT_FALSE(fps_forbids_race);
    }

    g_r1_vfs = nullptr;
}

UTEST(hud_round1, EditorDirtyEnterModal54CharListAndInspectorHardening)
{
    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    R1MultiVfs vfs;
    g_r1_vfs = &vfs;
    host.FS_FOpenFile = R1VfsOpen;
    host.FS_Read = R1VfsRead;
    host.FS_Write = R1VfsWrite;
    host.FS_FCloseFile = R1VfsClose;
    host.FS_GetFileList = R1VfsGetFileList;
    state.cur_scissor.x = 0; state.cur_scissor.y = 0; state.cur_scissor.w = 1280; state.cur_scissor.h = 720;

    const std::string name54(54, 'z');
    const std::string path54 = "huds/" + name54 + ".hud";
    vfs.SetFile("huds/default.hud",
                "hud \"Def\"\n{\n"
                "    widget zero_parent { type custom_box; anchor left top; pivot left top; pos 10hu 10hu; size 0hu 0hu; }\n"
                "    widget child_w     { type custom_text; parent zero_parent; anchor left top; pivot left top; pos 20px 10px; size 40px 20px; }\n"
                "    widget cbar_w      { type custom_bar;  anchor left top; pivot left top; pos 60hu 20hu; size 80hu 20hu; }\n"
                "}\n");
    vfs.SetFile(path54.c_str(), "hud \"Long54\" { widget health { type health; pos 10 10; size 60 20; } }\n");

    // 1. DrawDirtyConfirmModal Enter -> opens SaveAsModal without auto-submitting on the same frame
    {
        hud_editor_t *ed = HudEditor_Create(&host, "default", false);
        ASSERT_TRUE(ed != nullptr);
        HudEditor_GetMutableProfile(ed)->widgets[0].x.value = 15.0f;
        HudEditor_PushUndoSnapshot(ed);
        ASSERT_TRUE(HudEditor_IsDirty(ed));

        unsigned int t = 100u;
        HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true);
        ASSERT_TRUE(HudEditor_GetDirtyConfirmOpen(ed));
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // Press Enter on DirtyConfirmModal -> should open SaveAsModal with Name input focused, NOT save & close on same frame
        vfs.last_written_path.clear();
        HudEditor_KeyEvent(ed, HUD_ED_KEY_ENTER, true);
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        EXPECT_FALSE(HudEditor_GetDirtyConfirmOpen(ed));
        EXPECT_TRUE(HudEditor_GetSaveAsOpen(ed));
        EXPECT_TRUE(HudEditor_IsTextInputFocused(ed));
        EXPECT_TRUE(vfs.last_written_path.empty());
        EXPECT_FALSE(HudEditor_IsCloseRequested(ed));

        // Typing a valid name + Enter on the following frame submits cleanly
        const char *save_name = "dirty_enter_saved";
        for (int i = 0; save_name[i] != '\0'; ++i) {
            HudEditor_CharEvent(ed, (wchar_t)save_name[i]);
        }
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        HudEditor_KeyEvent(ed, HUD_ED_KEY_ENTER, true);
        HudEditor_Render(ed, 1280, 720, t, false);
        EXPECT_FALSE(HudEditor_GetSaveAsOpen(ed));
        EXPECT_STREQ(vfs.last_written_path.c_str(), "huds/dirty_enter_saved.hud");
        EXPECT_TRUE(HudEditor_IsCloseRequested(ed));
        HudEditor_Destroy(ed);
    }

    // 2. 54-char saved name appears intact (untruncated) in RefreshProfileList / profile switcher
    {
        hud_editor_t *ed = HudEditor_Create(&host, name54.c_str(), false);
        ASSERT_TRUE(ed != nullptr);
        EXPECT_STREQ(HudEditor_GetProfileName(ed), name54.c_str());

        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, 200u, false);
        // Profile switcher button renders the selected profile name (54 chars) without 48-char truncation
        EXPECT_TRUE(HasExactText(state, name54.c_str()));
        HudEditor_Destroy(ed);
    }

    // 3. HUD_W_CUSTOM_TEXT & HUD_W_CUSTOM_BAR inspector exposes "effective_health" in Stat Source dropdown
    {
        hud_editor_t *ed = HudEditor_Create(&host, "default", false);
        ASSERT_TRUE(ed != nullptr);
        unsigned int t = 300u;
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        auto verifyStatDropdownHasEffectiveHealth = [&](const char *widget_name) {
            int ox = 0, oy = 0;
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
            ASSERT_TRUE(FindMockTextPos(state, widget_name, false, &ox, &oy));
            EditorClickAt(ed, state, 1280, 720, ox + 6, oy + 4, t, false);

            // Scroll inspector down until "Stat Source" is visible in the viewport
            HudEditor_MouseMove(ed, 1120, 520);
            int sx = 0, sy = 0;
            bool found_stat = false;
            for (int step = 0; step < 32; ++step) {
                state.ClearDraws();
                HudEditor_Render(ed, 1280, 720, t, false);
                t += 16u;
                if (FindMockTextPos(state, "Stat Source", true, &sx, &sy) && sy >= 300 && sy <= 680) {
                    found_stat = true;
                    break;
                }
                HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
            }
            ASSERT_TRUE(found_stat);
            // Render one settled frame with wheel_delta == 0 to read post-scroll coordinates
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
            ASSERT_TRUE(FindMockTextPos(state, "Stat Source", true, &sx, &sy));
            // Click the dropdown button to the right of the "Stat Source" label
            EditorClickAt(ed, state, 1280, 720, sx + 150, sy + 6, t, false);
            EXPECT_TRUE(HasExactText(state, "effective_health"));
            // Close popup
            HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, true);
            HudEditor_KeyEvent(ed, HUD_ED_KEY_ESCAPE, false);
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
        };

        verifyStatDropdownHasEffectiveHealth("child_w");
        verifyStatDropdownHasEffectiveHealth("cbar_w");
        HudEditor_Destroy(ed);
    }

    // 4. font_pending_apply / font_drag_active cleared on Undo and DeleteSelected
    {
        hud_editor_t *ed = HudEditor_Create(&host, "default", false);
        ASSERT_TRUE(ed != nullptr);
        unsigned int t = 1000u;
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // Select child_w (index 1, custom_text)
        int ox = 0, oy = 0;
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        ASSERT_TRUE(FindMockTextPos(state, "child_w", false, &ox, &oy));
        EditorClickAt(ed, state, 1280, 720, ox + 6, oy + 4, t, false);

        // Locate Font Size slider in Appearance & Colors
        HudEditor_MouseMove(ed, 1120, 520);
        int fx = 0, fy = 0;
        bool found_fs = false;
        for (int step = 0; step < 30; ++step) {
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
            if (FindMockTextPos(state, "Font Size", true, &fx, &fy) && fy >= 300 && fy <= 650) {
                found_fs = true;
                break;
            }
            HudEditor_KeyEvent(ed, HUD_ED_KEY_MWHEELDOWN, true);
        }
        ASSERT_TRUE(found_fs);

        // Drag font size slider (arms font_drag_active / font_pending_apply) without releasing yet, then DeleteSelected
        const int track_x = fx + 150;
        HudEditor_MouseMove(ed, track_x, fy);
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, true);
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        HudEditor_MouseMove(ed, track_x + 40, fy);
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // DeleteSelected while font_pending_apply could be armed, then advance >200ms and render
        HudEditor_KeyEvent(ed, HUD_ED_KEY_DEL, true);
        HudEditor_KeyEvent(ed, HUD_ED_KEY_MOUSE1, false);
        t += 200u;
        HudEditor_Render(ed, 1280, 720, t, false);
        EXPECT_EQ(HudEditor_GetProfile(ed)->num_widgets, 2);

        // Undo deletion; font_size must remain original and not be clobbered by stale font_drag_size
        const float orig_fs = HudEditor_GetProfile(ed)->widgets[1].style.font_size;
        ASSERT_TRUE(HudEditor_Undo(ed));
        t += 200u;
        HudEditor_Render(ed, 1280, 720, t, false);
        EXPECT_NEAR(HudEditor_GetProfile(ed)->widgets[1].style.font_size, orig_fs, 1e-4f);
        HudEditor_Destroy(ed);
    }

    // 5. HudUiSectionHeader toggles on release so focused TextInput commits on press
    //    & HudUiSliderFloat inline edit_buf is clean numeric without unit suffix
    {
        hud_ui_ctx_t ctx;
        HudUiInit(&ctx, &host);
        qfontface_s *font = MockRegisterFont("default", 0, 14);
        qfontface_s *font_b = MockRegisterFont("default", 2, 14);

        char text_buf[64] = "initial";
        bool expanded = true;
        float slider_v = 12.5f;
        const hud_rect_t inp_r = { 20, 20, 180, 24 };
        const hud_rect_t hdr_r = { 20, 52, 180, 24 };
        const hud_rect_t sl_r  = { 20, 84, 180, 24 };

        auto runUi = [&]() {
            state.ClearDraws();
            HudUiBeginFrame(&ctx, 1280, 720, 1000u, font, font_b);
            HudUiTextInput(&ctx, HudUiHashId("r1_inp"), inp_r, "", text_buf, sizeof(text_buf));
            HudUiSectionHeader(&ctx, HudUiHashId("r1_hdr"), hdr_r, "Section", &expanded);
            HudUiSliderFloat(&ctx, HudUiHashId("r1_sl"), sl_r, "Size", &slider_v, 1.0f, 50.0f, 0.5f, "%.1f hu");
            HudUiEndFrame(&ctx);
        };

        // Focus text input and type "edited"
        ctx.mouse_x = 60; ctx.mouse_y = 32;
        ctx.mouse_pressed = true; ctx.mouse_down = true;
        runUi();
        ctx.mouse_down = false; ctx.mouse_released = true;
        runUi();
        ctx.ctrl_down = true; ctx.last_key = 'a';
        runUi();
        ctx.ctrl_down = false;
        const char *ed_str = "edited";
        for (int i = 0; ed_str[i]; ++i) ctx.typed_chars[i] = ed_str[i];
        ctx.num_typed_chars = 6;
        runUi();
        EXPECT_STREQ(text_buf, "initial");

        // Press on SectionHeader: blurs & commits TextInput, does NOT toggle expanded yet!
        ctx.mouse_x = 60; ctx.mouse_y = 64;
        ctx.mouse_pressed = true; ctx.mouse_down = true;
        runUi();
        EXPECT_STREQ(text_buf, "edited");
        EXPECT_TRUE(expanded);

        // Release on SectionHeader: NOW toggles expanded!
        ctx.mouse_down = false; ctx.mouse_released = true;
        runUi();
        EXPECT_FALSE(expanded);

        // Double-click slider with "%.1f hu" format: edit_buf must be clean numeric ("12.5", no "hu")
        ctx.mouse_x = 120; ctx.mouse_y = 96;
        ctx.mouse_dblclick = true;
        runUi();
        EXPECT_TRUE(HudUiHasTextFocus(&ctx));
        EXPECT_STREQ(ctx.edit_buf, "12.5");
        EXPECT_TRUE(std::strstr(ctx.edit_buf, "hu") == nullptr);
    }

    // 6. InspectorConvertDimUnitCb with zero-sized parent falls back cleanly without exploding
    {
        hud_editor_t *ed = HudEditor_Create(&host, "default", false);
        ASSERT_TRUE(ed != nullptr);
        unsigned int t = 100u;
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // Select child_w (index 1, parented to 0x0 zero_parent, w=40px -> unit pill "px" cycles px->hu->%)
        int ox = 0, oy = 0;
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        ASSERT_TRUE(FindMockTextPos(state, "child_w", false, &ox, &oy));
        EditorClickAt(ed, state, 1280, 720, ox + 6, oy + 4, t, false);
        ASSERT_EQ(HudEditor_GetProfile(ed)->widgets[1].resolved_w, 40);

        // Locate "Width" field in Layout & Geometry and click its "px" unit pill twice (px -> hu -> %)
        int wx = 0, wy = 0;
        ASSERT_TRUE(FindMockTextPos(state, "Width", true, &wx, &wy));
        int px_pill_x = 0, px_pill_y = 0;
        for (std::size_t i = 0; i < state.texts.size(); ++i) {
            if (state.texts[i].text == "px" &&
                state.texts[i].x > wx && state.texts[i].x < wx + 130 &&
                state.texts[i].y >= wy && state.texts[i].y <= wy + 16) {
                px_pill_x = state.texts[i].x;
                px_pill_y = state.texts[i].y;
                break;
            }
        }
        ASSERT_GT(px_pill_x, 0);
        EditorClickAt(ed, state, 1280, 720, px_pill_x, px_pill_y, t, false); // px -> hu
        EditorClickAt(ed, state, 1280, 720, px_pill_x, px_pill_y, t, false); // hu -> %

        const hud_widget_t &cw = HudEditor_GetProfile(ed)->widgets[1];
        EXPECT_EQ(cw.w.unit, HUD_UNIT_PCT);
        EXPECT_TRUE(std::isfinite(cw.w.value));
        EXPECT_GT(cw.w.value, 0.5f);
        EXPECT_LT(cw.w.value, 10.0f); // 40 / 1280 * 100 = 3.125%, NOT 4000%
        HudEditor_Destroy(ed);
    }

    // 7. HudEditor_ConvertWidgetDimUnit with 0x0 parent does not explode % values
    {
        hud_editor_t *ed = HudEditor_Create(&host, "default", false);
        ASSERT_TRUE(ed != nullptr);
        HudEditor_Render(ed, 1280, 720, 100u, false);
        ASSERT_EQ(HudEditor_GetProfile(ed)->widgets[1].resolved_w, 40);
        EXPECT_TRUE(HudEditor_ConvertWidgetDimUnit(ed, 1, true, true, HUD_UNIT_PCT));
        const hud_widget_t &cw = HudEditor_GetProfile(ed)->widgets[1];
        EXPECT_EQ(cw.w.unit, HUD_UNIT_PCT);
        EXPECT_TRUE(std::isfinite(cw.w.value));
        EXPECT_GT(cw.w.value, 0.5f);
        EXPECT_LT(cw.w.value, 10.0f);
        HudEditor_Destroy(ed);
    }

    // 8. Enter in DrawDirtyConfirmModal when switching to a legacy HUD opens DrawLegacyImportModal without auto-converting on same frame
    {
        vfs.SetFile("huds/writable_hud.hud", "hud \"Writable\" { widget health { type health; pos 10 10; size 60 20; } }\n");
        vfs.SetFile("huds/legacy_switch.hud", "setCursor 10 10\ndrawClock\n");
        hud_editor_t *ed = HudEditor_Create(&host, "writable_hud", false);
        ASSERT_TRUE(ed != nullptr);
        HudEditor_GetMutableProfile(ed)->widgets[0].x.value = 25.0f;
        HudEditor_PushUndoSnapshot(ed);
        ASSERT_TRUE(HudEditor_IsDirty(ed));

        unsigned int t = 100u;
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        // Open top-left profile switcher dropdown (tb_prof_sw)
        int px = 0, py = 0;
        ASSERT_TRUE(FindMockTextPos(state, "writable_hud", true, &px, &py));
        EditorClickAt(ed, state, 1280, 720, px + 10, py + 2, t, false);

        // Click "legacy_switch" in the dropdown list
        int lx = 0, ly = 0;
        ASSERT_TRUE(FindMockTextPos(state, "legacy_switch", true, &lx, &ly));
        EditorClickAt(ed, state, 1280, 720, lx + 10, ly + 4, t, false);
        ASSERT_TRUE(HudEditor_GetDirtyConfirmOpen(ed));

        // Press Enter on DirtyConfirmModal -> saves writable_hud, switches to legacy_switch, opens LegacyImportModal WITHOUT auto-converting
        vfs.last_written_path.clear();
        HudEditor_KeyEvent(ed, HUD_ED_KEY_ENTER, true);
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;
        EXPECT_FALSE(HudEditor_GetDirtyConfirmOpen(ed));
        EXPECT_STREQ(vfs.last_written_path.c_str(), "huds/writable_hud.hud");
        EXPECT_TRUE(HudEditor_GetLegacyImportModalOpen(ed));
        EXPECT_FALSE(HudEditor_IsDirty(ed));
        EXPECT_TRUE(HudEditor_IsLoadedAsTemplate(ed));
        HudEditor_Destroy(ed);
    }

    // 9. Theme-tab staging swatches (th_shdc, th_bg, th_bc) flushed via HudEditor_FlushColorPicker do NOT push undo or set dirty
    {
        hud_editor_t *ed = HudEditor_Create(&host, "default", false);
        ASSERT_TRUE(ed != nullptr);
        unsigned int t = 100u;
        state.ClearDraws();
        HudEditor_Render(ed, 1280, 720, t, false);
        t += 16u;

        int tx = 0, ty = 0;
        ASSERT_TRUE(FindMockTextPos(state, "Theme", true, &tx, &ty));
        EditorClickAt(ed, state, 1280, 720, tx + 6, ty + 2, t, false);

        const char *swatch_labels[3] = { "Shd Col", "Panel BG", "Border Col" };
        for (int s = 0; s < 3; ++s) {
            state.ClearDraws();
            HudEditor_Render(ed, 1280, 720, t, false);
            t += 16u;
            int sx = 0, sy = 0;
            ASSERT_TRUE(FindMockTextPos(state, swatch_labels[s], true, &sx, &sy));
            EditorClickAt(ed, state, 1280, 720, sx + 140, sy + 6, t, false);

            // Click inside SV square of the open color picker to mutate the staging swatch, then flush
            int dx = 0, dy = 0;
            ASSERT_TRUE(FindMockTextPos(state, "Done", true, &dx, &dy));
            EditorClickAt(ed, state, 1280, 720, dx - 60, dy - 180, t, false);
            EXPECT_FALSE(HudEditor_FlushColorPicker(ed));
            EXPECT_FALSE(HudEditor_IsDirty(ed));
            EXPECT_EQ(HudEditor_GetUndoCount(ed), 0);
        }
        HudEditor_Destroy(ed);
    }

    g_r1_vfs = nullptr;
}

#endif // HUD_TEST_WITH_EDITOR

namespace {

bool R2RectsOverlap(const hud_widget_t &a, const hud_widget_t &b)
{
    if (a.resolved_w <= 0 || a.resolved_h <= 0 || b.resolved_w <= 0 || b.resolved_h <= 0) {
        return false;
    }
    const int ax1 = a.resolved_x + a.resolved_w;
    const int ay1 = a.resolved_y + a.resolved_h;
    const int bx1 = b.resolved_x + b.resolved_w;
    const int by1 = b.resolved_y + b.resolved_h;
    return (a.resolved_x < bx1 && ax1 > b.resolved_x &&
            a.resolved_y < by1 && ay1 > b.resolved_y);
}

const hud_widget_t *R2FindWidgetById(const hud_profile_t *p, const char *id)
{
    for (int i = 0; i < p->num_widgets; ++i) {
        if (std::strcmp(p->widgets[i].id, id) == 0) {
            return &p->widgets[i];
        }
    }
    return nullptr;
}

const hud_widget_t *R2FindWidgetByType(const hud_profile_t *p, hud_widget_type_t type)
{
    for (int i = 0; i < p->num_widgets; ++i) {
        if (p->widgets[i].type == type) {
            return &p->widgets[i];
        }
    }
    return nullptr;
}

} // namespace

UTEST(hud_round2, ShippedLayoutsDisjointAt43AndCoreRuntimeHardening)
{
    // 1. spec.hud at 800x600 and 1024x768: chasing does not overlap ammo, bottom_bar, powerups, team_info, scores_individual, or speed
    {
        std::string spec_buf;
        ASSERT_TRUE(ReadRepoFileIfPresent("assets/data0_21/huds/spec.hud", &spec_buf));
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(spec_buf.data(), spec_buf.size(), prof.get()));

        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_SPEC);
        telem.is_chasing = true;
        CopyId(telem.chasing_name, sizeof(telem.chasing_name), "PlayerOne");
        telem.weapon = HUD_WEAP_ROCKETLAUNCHER;
        telem.ammo = 10;
        telem.powerup_quad = 15;
        telem.show_speed = 1;
        telem.speed = 650;

        const int res[2][2] = { { 800, 600 }, { 1024, 768 } };
        for (int r = 0; r < 2; ++r) {
            const hud_viewport_t vp = HudComputeViewport(res[r][0], res[r][1], 1.0f, prof->safe_aspect_max, prof->safe_margin);
            HudLayoutProfile(prof.get(), &vp, &telem);

            const hud_widget_t *chasing = R2FindWidgetByType(prof.get(), HUD_W_CHASING);
            const hud_widget_t *ammo    = R2FindWidgetByType(prof.get(), HUD_W_AMMO);
            const hud_widget_t *bbar    = R2FindWidgetById(prof.get(), "bottom_bar");
            const hud_widget_t *pups    = R2FindWidgetByType(prof.get(), HUD_W_POWERUPS);
            const hud_widget_t *tinfo   = R2FindWidgetByType(prof.get(), HUD_W_TEAM_INFO);
            const hud_widget_t *sind    = R2FindWidgetByType(prof.get(), HUD_W_SCORES_INDIVIDUAL);
            const hud_widget_t *spd     = R2FindWidgetByType(prof.get(), HUD_W_SPEED);

            ASSERT_TRUE(chasing != nullptr && ammo != nullptr);
            EXPECT_FALSE(R2RectsOverlap(*chasing, *ammo));
            if (bbar)  EXPECT_FALSE(R2RectsOverlap(*chasing, *bbar));
            if (pups)  EXPECT_FALSE(R2RectsOverlap(*chasing, *pups));
            if (tinfo) EXPECT_FALSE(R2RectsOverlap(*chasing, *tinfo));
            if (sind)  EXPECT_FALSE(R2RectsOverlap(*chasing, *sind));
            if (spd)   EXPECT_FALSE(R2RectsOverlap(*chasing, *spd));
        }
    }

    // 2. classic.hud at 800x600, 1024x768, and 1920x1080: health, armor, weapon_bar, ammo mutually disjoint
    {
        std::string classic_buf;
        ASSERT_TRUE(ReadRepoFileIfPresent("assets/data0_21/huds/classic.hud", &classic_buf));
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        ASSERT_TRUE(HudParseProfile(classic_buf.data(), classic_buf.size(), prof.get()));

        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
        telem.health = 100;
        telem.armor = 100;
        telem.weapon = HUD_WEAP_ROCKETLAUNCHER;
        telem.ammo = 10;

        const int res[3][2] = { { 800, 600 }, { 1024, 768 }, { 1920, 1080 } };
        for (int r = 0; r < 3; ++r) {
            const hud_viewport_t vp = HudComputeViewport(res[r][0], res[r][1], 1.0f, prof->safe_aspect_max, prof->safe_margin);
            HudLayoutProfile(prof.get(), &vp, &telem);

            const hud_widget_t *hp   = R2FindWidgetByType(prof.get(), HUD_W_HEALTH);
            const hud_widget_t *ap   = R2FindWidgetByType(prof.get(), HUD_W_ARMOR);
            const hud_widget_t *wbar = R2FindWidgetByType(prof.get(), HUD_W_WEAPON_BAR);
            const hud_widget_t *ammo = R2FindWidgetByType(prof.get(), HUD_W_AMMO);
            ASSERT_TRUE(hp != nullptr && ap != nullptr && wbar != nullptr && ammo != nullptr);

            const hud_widget_t *group[4] = { hp, ap, wbar, ammo };
            for (int i = 0; i < 4; ++i) {
                for (int j = i + 1; j < 4; ++j) {
                    EXPECT_FALSE(R2RectsOverlap(*group[i], *group[j]));
                }
            }
        }
    }

    MockHostState state;
    hud_host_t host = MakeMockHost(&state);
    const hud_viewport_t vp = HudComputeViewport(1920, 1080, 1.0f, 16.0f / 9.0f, 0.0f);

    // 3. DrawCrosshairPass with size = INT_MAX and NaN / zero-alpha colors
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_CROSSHAIR, "xh", 0.0f, 0.0f, 64.0f, 64.0f);
        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
        telem.crosshair_is_strong = false;
        telem.crosshair_size = INT_MAX;
        telem.crosshair_index = 1;

        // NaN RGB must early-return without drawing
        telem.crosshair_color[0] = std::numeric_limits<float>::quiet_NaN();
        telem.crosshair_color[1] = 1.0f; telem.crosshair_color[2] = 1.0f; telem.crosshair_color[3] = 1.0f;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        EXPECT_EQ((int)state.texts.size(), 0);

        // Zero alpha must early-return without drawing
        telem.crosshair_color[0] = 1.0f;
        telem.crosshair_color[3] = 0.0f;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        EXPECT_EQ((int)state.texts.size(), 0);

        // Valid color with size = INT_MAX clamps safely to <= 512 and draws
        telem.crosshair_color[3] = 1.0f;
        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        EXPECT_EQ((int)state.texts.size(), 2);
    }

    // 4. HudAcquireWidgetFont detects host / font_family / font_style mutation without manual HudInvalidateFontCache
    {
        host.RegisterFont = R1MockRegisterFont;
        host.RegisterSpecialFont = R1MockRegisterSpecialFont;
        g_r1_regfont_calls = 0;

        hud_widget_t w;
        HudWidgetInitDefault(&w, HUD_W_FPS);
        CopyId(w.style.font_family, sizeof(w.style.font_family), "Virtue");
        w.style.font_style = HUD_FONT_NORMAL;
        w.style.font_size = 10.0f;

        qfontface_s *f1 = HudAcquireWidgetFont(&host, &w, &vp, false);
        EXPECT_TRUE(f1 != nullptr);
        EXPECT_EQ(g_r1_regfont_calls, 1);

        // Steady-state hit
        qfontface_s *f1_again = HudAcquireWidgetFont(&host, &w, &vp, false);
        EXPECT_EQ(f1_again, f1);
        EXPECT_EQ(g_r1_regfont_calls, 1);

        // Mutate font_family without calling HudInvalidateFontCache
        CopyId(w.style.font_family, sizeof(w.style.font_family), "Hemi Head");
        qfontface_s *f2 = HudAcquireWidgetFont(&host, &w, &vp, false);
        EXPECT_TRUE(f2 != nullptr && f2 != f1);
        EXPECT_EQ(g_r1_regfont_calls, 2);

        // Mutate font_style without calling HudInvalidateFontCache
        w.style.font_style = HUD_FONT_BOLD;
        qfontface_s *f3 = HudAcquireWidgetFont(&host, &w, &vp, false);
        EXPECT_TRUE(f3 != nullptr);
        EXPECT_EQ(g_r1_regfont_calls, 3);

        // Mutate host pointer without calling HudInvalidateFontCache
        hud_host_t host2 = host;
        qfontface_s *f4 = HudAcquireWidgetFont(&host2, &w, &vp, false);
        EXPECT_TRUE(f4 != nullptr);
        EXPECT_EQ(g_r1_regfont_calls, 4);
    }

    // 5. DrawTeamStatusSlot with progress = INT_MIN (clamped safely to 100% without UB)
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_TEAM_STATUS, "ts", 10.0f, 10.0f, 220.0f, 40.0f);
        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
        telem.team = HUD_TEAM_ALPHA;
        telem.progress_self = INT_MIN;

        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        EXPECT_TRUE(HasExactText(state, "100%"));
    }

    // 6. DrawValueAndBarWidget with bar_texture + bar_mode vertical draws widget chrome (bg rect)
    {
        std::unique_ptr<hud_profile_t> prof(new hud_profile_t);
        InitSingleWidgetProfile(prof.get(), HUD_W_HEALTH, "hp_vtex", 10.0f, 10.0f, 160.0f, 40.0f);
        hud_widget_t &w = prof->widgets[0];
        w.style.show_icon = false;
        w.style.show_value = false;
        w.style.show_bar = true;
        w.style.bar_mode = HUD_BAR_VERTICAL;
        w.style.bg_color[0] = 0.2f; w.style.bg_color[1] = 0.3f; w.style.bg_color[2] = 0.4f; w.style.bg_color[3] = 0.8f;
        CopyId(w.param_str, sizeof(w.param_str), "gfx/2d/progressbar");

        hud_telemetry_t telem;
        HudTelemetryMakeMock(&telem, HUD_MOCK_PLAYING);
        telem.health = 75;

        state.ClearDraws();
        HudDrawFrame(&host, prof.get(), &vp, &telem);
        bool found_bg_chrome = false;
        for (std::size_t i = 0; i < state.pics.size(); ++i) {
            if (state.pics[i].shader_name == "*white" &&
                ColorNear(state.pics[i].color, w.style.bg_color)) {
                found_bg_chrome = true;
                break;
            }
        }
        EXPECT_TRUE(found_bg_chrome);
    }
}

UTEST_MAIN();
