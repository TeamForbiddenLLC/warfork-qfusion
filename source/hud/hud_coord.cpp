#include "hud_coord.h"

#include <algorithm>
#include <cmath>

static const float HUD_MAX_COORD_PX = 16777216.0f; // 2^24: exact in IEEE-754 float and safe for int32
static const float HUD_MAX_FONT_PX  = 16384.0f;

static float HudClampFinite(float v, float lo, float hi, float fallback)
{
    if (!std::isfinite(v)) {
        return fallback;
    }
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static int HudRoundToIntClamped(float v)
{
    if (!std::isfinite(v)) {
        return 0;
    }
    const float clamped = HudClampFinite(v, -HUD_MAX_COORD_PX, HUD_MAX_COORD_PX, 0.0f);
    return (int)std::floor(clamped + 0.5f);
}

static float HudDimToPx(hud_dim_t dim, float unit_px, float parent_axis_px)
{
    if (!std::isfinite(dim.value)) {
        return 0.0f;
    }

    float px = 0.0f;
    switch (dim.unit) {
    case HUD_UNIT_HU:
        px = dim.value * unit_px;
        break;
    case HUD_UNIT_PCT:
        px = (dim.value * 0.01f) * parent_axis_px;
        break;
    case HUD_UNIT_PX:
        px = dim.value;
        break;
    default:
        return 0.0f;
    }

    return HudClampFinite(px, -HUD_MAX_COORD_PX, HUD_MAX_COORD_PX, 0.0f);
}

hud_viewport_t HudComputeViewport(
    int vid_w,
    int vid_h,
    float user_scale,
    float safe_aspect_max,
    float safe_margin)
{
    const int w = (vid_w > 0) ? vid_w : 1;
    const int h = (vid_h > 0) ? vid_h : 1;
    float scale = (std::isfinite(user_scale) && user_scale > 0.0f) ? user_scale : 1.0f;
    float unit_px = ((float)h / HUD_REF_HEIGHT_UNITS) * scale;
    if (!std::isfinite(unit_px) || !(unit_px > 0.0f)) {
        scale = 1.0f;
        unit_px = (float)h / HUD_REF_HEIGHT_UNITS;
    }
    if (unit_px < 1e-4f) {
        unit_px = 1e-4f;
    }

    hud_viewport_t vp;
    vp.vid_w = w;
    vp.vid_h = h;
    vp.user_scale = scale;
    vp.unit_px = unit_px;

    vp.screen_x = 0.0f;
    vp.screen_y = 0.0f;
    vp.screen_w = (float)w;
    vp.screen_h = (float)h;

    const float safe_aspect = (std::isfinite(safe_aspect_max) && safe_aspect_max > 0.0f) ? safe_aspect_max : 0.0f;
    const float margin_hu = (std::isfinite(safe_margin) && safe_margin > 0.0f) ? safe_margin : 0.0f;

    float max_w = (float)w;
    if (safe_aspect > 0.0f) {
        const float aspect_w = (float)h * safe_aspect;
        if (std::isfinite(aspect_w) && aspect_w < max_w) {
            max_w = aspect_w;
        }
    }
    const float base_x = ((float)w - max_w) * 0.5f;
    const float margin_px = margin_hu * vp.unit_px;

    if (!std::isfinite(margin_px)) {
        vp.safe_x = base_x + max_w * 0.5f;
        vp.safe_y = (float)h * 0.5f;
        vp.safe_w = 0.0f;
        vp.safe_h = 0.0f;
        return vp;
    }

    vp.safe_x = base_x + margin_px;
    vp.safe_y = margin_px;
    vp.safe_w = max_w - 2.0f * margin_px;
    vp.safe_h = (float)h - 2.0f * margin_px;

    if (vp.safe_w < 0.0f) {
        vp.safe_x = base_x + max_w * 0.5f;
        vp.safe_w = 0.0f;
    }
    if (vp.safe_h < 0.0f) {
        vp.safe_y = (float)h * 0.5f;
        vp.safe_h = 0.0f;
    }

    return vp;
}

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
    bool parity_center_x)
{
    if (!vp) {
        hud_rect_t empty = { 0, 0, 0, 0 };
        return empty;
    }

    const float unit_px = (std::isfinite(vp->unit_px) && vp->unit_px > 0.0f) ? vp->unit_px : 0.0f;

    // Rule 3: Parent-Relative Chaining uses parent's already-rounded integer rect.
    float parent_x = 0.0f;
    float parent_y = 0.0f;
    float parent_w = 0.0f;
    float parent_h = 0.0f;

    if (parent_rect != nullptr) {
        parent_x = (float)parent_rect->x;
        parent_y = (float)parent_rect->y;
        parent_w = (float)(std::max)(0, parent_rect->w);
        parent_h = (float)(std::max)(0, parent_rect->h);
    } else if (use_safe_area) {
        parent_x = HudClampFinite(vp->safe_x, -HUD_MAX_COORD_PX, HUD_MAX_COORD_PX, 0.0f);
        parent_y = HudClampFinite(vp->safe_y, -HUD_MAX_COORD_PX, HUD_MAX_COORD_PX, 0.0f);
        parent_w = HudClampFinite(vp->safe_w, 0.0f, HUD_MAX_COORD_PX, 0.0f);
        parent_h = HudClampFinite(vp->safe_h, 0.0f, HUD_MAX_COORD_PX, 0.0f);
    } else {
        parent_x = HudClampFinite(vp->screen_x, -HUD_MAX_COORD_PX, HUD_MAX_COORD_PX, 0.0f);
        parent_y = HudClampFinite(vp->screen_y, -HUD_MAX_COORD_PX, HUD_MAX_COORD_PX, 0.0f);
        parent_w = HudClampFinite(vp->screen_w, 0.0f, HUD_MAX_COORD_PX, 0.0f);
        parent_h = HudClampFinite(vp->screen_h, 0.0f, HUD_MAX_COORD_PX, 0.0f);
    }

    float pw = (std::max)(0.0f, HudDimToPx(w, unit_px, parent_w));
    const float ph = (std::max)(0.0f, HudDimToPx(h, unit_px, parent_h));
    const float ox = HudDimToPx(x, unit_px, parent_w);
    const float oy = HudDimToPx(y, unit_px, parent_h);

    float ax = parent_x;
    switch (anchor_h) {
    case HUD_ANCHOR_LEFT:
        ax = parent_x;
        break;
    case HUD_ANCHOR_CENTER:
        ax = parent_x + parent_w * 0.5f;
        break;
    case HUD_ANCHOR_RIGHT:
        ax = parent_x + parent_w;
        break;
    default:
        ax = parent_x;
        break;
    }

    float ay = parent_y;
    switch (anchor_v) {
    case HUD_ANCHOR_TOP:
        ay = parent_y;
        break;
    case HUD_ANCHOR_MIDDLE:
        ay = parent_y + parent_h * 0.5f;
        break;
    case HUD_ANCHOR_BOTTOM:
        ay = parent_y + parent_h;
        break;
    default:
        ay = parent_y;
        break;
    }

    // Rule 4: Centering Parity for standalone center-anchored widgets.
    if (parity_center_x && pw > 0.0f &&
        anchor_h == HUD_ANCHOR_CENTER && pivot_h == HUD_ANCHOR_CENTER) {
        int target_w = HudRoundToIntClamped(pw);
        if (target_w < 1) {
            target_w = 1;
        }
        if ((target_w & 1) != (vp->vid_w & 1)) {
            if (target_w > 1 && (float)target_w > pw) {
                target_w -= 1;
            } else {
                target_w += 1;
            }
        }
        pw = (float)target_w;
    }

    // Compute edges directly from the pivoted edge to avoid float cancellation
    // (e.g., (ax + ox - pw) + pw != ax + ox) on RIGHT/BOTTOM pivots.
    float left = 0.0f;
    float right = 0.0f;
    switch (pivot_h) {
    case HUD_ANCHOR_RIGHT:
        right = ax + ox;
        left = right - pw;
        break;
    case HUD_ANCHOR_CENTER:
        left = ax + ox - pw * 0.5f;
        right = left + pw;
        break;
    case HUD_ANCHOR_LEFT:
    default:
        left = ax + ox;
        right = left + pw;
        break;
    }

    float top = 0.0f;
    float bottom = 0.0f;
    switch (pivot_v) {
    case HUD_ANCHOR_BOTTOM:
        bottom = ay + oy;
        top = bottom - ph;
        break;
    case HUD_ANCHOR_MIDDLE:
        top = ay + oy - ph * 0.5f;
        bottom = top + ph;
        break;
    case HUD_ANCHOR_TOP:
    default:
        top = ay + oy;
        bottom = top + ph;
        break;
    }

    // Rule 1: Edge Rounding (round edges independently, derive size as difference).
    const int x0 = HudRoundToIntClamped(left);
    const int y0 = HudRoundToIntClamped(top);
    const int x1 = HudRoundToIntClamped(right);
    const int y1 = HudRoundToIntClamped(bottom);

    hud_rect_t out;
    out.x = x0;
    out.y = y0;
    out.w = (x1 > x0) ? (x1 - x0) : 0;
    out.h = (y1 > y0) ? (y1 - y0) : 0;
    return out;
}

void HudQuantizeListItem(
    const hud_viewport_t *vp,
    float item_size_hu,
    float spacing_hu,
    int *out_item_px,
    int *out_gap_px)
{
    if (!vp || !std::isfinite(vp->unit_px) || !(vp->unit_px > 0.0f)) {
        if (out_item_px) {
            *out_item_px = 1;
        }
        if (out_gap_px) {
            *out_gap_px = 0;
        }
        return;
    }

    // Rule 2: Per-List Item Quantization.
    int item_px = 1;
    if (std::isfinite(item_size_hu)) {
        const float scaled_item = HudClampFinite(item_size_hu * vp->unit_px, 1.0f, HUD_MAX_COORD_PX, 1.0f);
        item_px = (int)std::lroundf(scaled_item);
        if (item_px < 1) {
            item_px = 1;
        }
    }

    int gap_px = 0;
    if (std::isfinite(spacing_hu)) {
        const float scaled_gap = HudClampFinite(spacing_hu * vp->unit_px, -HUD_MAX_COORD_PX, HUD_MAX_COORD_PX, 0.0f);
        gap_px = (int)std::lroundf(scaled_gap);
    }

    if (out_item_px) {
        *out_item_px = item_px;
    }
    if (out_gap_px) {
        *out_gap_px = gap_px;
    }
}

void HudPhysicalToVirtual(
    const hud_viewport_t *vp,
    float phys_x,
    float phys_y,
    float *out_hu_x,
    float *out_hu_y)
{
    if (!vp || !std::isfinite(vp->unit_px) || !(vp->unit_px > 0.0f)) {
        if (out_hu_x) {
            *out_hu_x = 0.0f;
        }
        if (out_hu_y) {
            *out_hu_y = 0.0f;
        }
        return;
    }

    if (out_hu_x) {
        float vx = std::isfinite(phys_x) ? (phys_x / vp->unit_px) : 0.0f;
        *out_hu_x = std::isfinite(vx) ? vx : 0.0f;
    }
    if (out_hu_y) {
        float vy = std::isfinite(phys_y) ? (phys_y / vp->unit_px) : 0.0f;
        *out_hu_y = std::isfinite(vy) ? vy : 0.0f;
    }
}

int HudScaleFontPx(
    const hud_viewport_t *vp,
    float font_size_hu)
{
    // Rule 5: Font Size Quantization.
    if (!vp || !std::isfinite(vp->unit_px) || !(vp->unit_px > 0.0f) ||
        !std::isfinite(font_size_hu) || !(font_size_hu > 0.0f)) {
        return 8;
    }

    float raw = font_size_hu * vp->unit_px;
    if (!std::isfinite(raw) || raw > HUD_MAX_FONT_PX) {
        raw = HUD_MAX_FONT_PX;
    }

    if (raw <= 8.0f) {
        return 8;
    }
    if (raw <= 16.0f) {
        const int q = (int)std::floor(raw + 0.5f);
        return (q < 8) ? 8 : q;
    }

    const int q = ((int)std::floor(raw * 0.5f + 0.5f)) * 2;
    return (q < 16) ? 16 : q;
}

int HudScaleBorderPx(
    const hud_viewport_t *vp,
    hud_dim_t border,
    float parent_axis_px)
{
    // Rule 4: Minimum Border Width.
    if (!vp || !std::isfinite(vp->unit_px) || !(vp->unit_px >= 0.0f) ||
        !std::isfinite(border.value) || !(border.value > 0.0f)) {
        return 0;
    }

    const float safe_parent = HudClampFinite(parent_axis_px, 0.0f, HUD_MAX_COORD_PX, 0.0f);
    const float px = HudDimToPx(border, vp->unit_px, safe_parent);
    if (!std::isfinite(px) || !(px > 0.0f)) {
        return 0;
    }

    const float clamped = HudClampFinite(px, 0.0f, HUD_MAX_COORD_PX, 0.0f);
    const int rounded = (int)std::lroundf(clamped);
    return (rounded < 1) ? 1 : rounded;
}
