#ifndef HUD_COORD_H
#define HUD_COORD_H

#include <cmath>
#include <cstdint>

static constexpr float HUD_REF_HEIGHT_UNITS = 360.0f;

// Finite-and-bounds-clamped float-to-int rounding helper (safe against NaN/Inf/overflow UB).
inline int HudSafeRoundInt(float v)
{
    if (!std::isfinite(v)) {
        return 0;
    }
    if (v < -16777216.0f) {
        return -16777216;
    }
    if (v > 16777216.0f) {
        return 16777216;
    }
    return static_cast<int>(std::lroundf(v));
}

enum hud_anchor_h_t : std::uint8_t {
    HUD_ANCHOR_LEFT   = 0,
    HUD_ANCHOR_CENTER = 1,
    HUD_ANCHOR_RIGHT  = 2
};

enum hud_anchor_v_t : std::uint8_t {
    HUD_ANCHOR_TOP    = 0,
    HUD_ANCHOR_MIDDLE = 1,
    HUD_ANCHOR_BOTTOM = 2
};

enum hud_unit_t : std::uint8_t {
    HUD_UNIT_HU  = 0,   // 1/360 viewport height units (scaled by unit_px)
    HUD_UNIT_PCT = 1,   // percentage (0..100+) of parent/safe axis
    HUD_UNIT_PX  = 2    // physical pixels (unscaled)
};

// Keep as trivial POD aggregate so { value, unit } brace-init works in C++11.
struct hud_dim_t {
    float value;
    hud_unit_t unit;
};

struct hud_rect_t {
    int x;
    int y;
    int w;
    int h;
};

struct hud_viewport_t {
    int vid_w;
    int vid_h;
    float user_scale;       // profile.scale * cg_hudScale->value (default 1.0f)
    float unit_px;          // (vid_h / HUD_REF_HEIGHT_UNITS) * user_scale -- same for X and Y

    // Full viewport in physical pixels
    float screen_x, screen_y, screen_w, screen_h;

    // Ultrawide safe-area bounds in physical pixels (clamped to safe_aspect_max + inset by safe_margin)
    float safe_x, safe_y, safe_w, safe_h;
};

// Inline convenience factories (preserve aggregate POD status on hud_dim_t)
inline hud_dim_t HudDimHu(float v)  { hud_dim_t d = { v, HUD_UNIT_HU };  return d; }
inline hud_dim_t HudDimPct(float v) { hud_dim_t d = { v, HUD_UNIT_PCT }; return d; }
inline hud_dim_t HudDimPx(float v)  { hud_dim_t d = { v, HUD_UNIT_PX };  return d; }

hud_viewport_t HudComputeViewport(
    int vid_w,
    int vid_h,
    float user_scale = 1.0f,
    float safe_aspect_max = 16.0f / 9.0f,
    float safe_margin = 6.0f
);

hud_rect_t HudResolveRect(
    const hud_viewport_t *vp,
    const hud_rect_t *parent_rect,
    bool use_safe_area,
    hud_anchor_h_t anchor_h,
    hud_anchor_v_t anchor_v,
    hud_anchor_h_t pivot_h,
    hud_anchor_v_t pivot_v,
    hud_dim_t x,
    hud_dim_t y,
    hud_dim_t w,
    hud_dim_t h,
    bool parity_center_x = false
);

void HudQuantizeListItem(
    const hud_viewport_t *vp,
    float item_size_hu,
    float spacing_hu,
    int *out_item_px,
    int *out_gap_px
);

void HudPhysicalToVirtual(
    const hud_viewport_t *vp,
    float phys_x,
    float phys_y,
    float *out_hu_x,
    float *out_hu_y
);

int HudScaleFontPx(
    const hud_viewport_t *vp,
    float font_size_hu
);

int HudScaleBorderPx(
    const hud_viewport_t *vp,
    hud_dim_t border,
    float parent_axis_px = 0.0f
);

#endif // HUD_COORD_H
