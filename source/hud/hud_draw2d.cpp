#include "hud_draw2d.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace {

static const float HUD_PI      = 3.14159265358979323846f;
static const float HUD_HALF_PI = 1.57079632679489661923f;

bool HudIsFiniteColor(const float color[4])
{
    return color != nullptr &&
           std::isfinite(color[0]) &&
           std::isfinite(color[1]) &&
           std::isfinite(color[2]) &&
           std::isfinite(color[3]);
}

bool HudColorVisible(const float color[4])
{
    return HudIsFiniteColor(color) && color[3] > 0.0f;
}

float HudClampFloat(float v, float lo, float hi)
{
    if (!std::isfinite(v) || v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

int HudRoundInt(float v)
{
    return HudSafeRoundInt(v);
}

void HudColorToBytes(const float color[4], std::uint8_t out[4])
{
    for (int i = 0; i < 4; ++i) {
        const float c = HudClampFloat(color[i], 0.0f, 1.0f);
        const int b = (int)std::lroundf(c * 255.0f);
        out[i] = (std::uint8_t)((b < 0) ? 0 : (b > 255 ? 255 : b));
    }
}

hud_rect_t s_scissor_stack[HUD_MAX_SCISSOR_DEPTH];
int s_scissor_depth = 0;

} // namespace

void HudDrawRect(const hud_host_t *host, int x, int y, int w, int h, const float color[4])
{
    if (!host || !host->DrawStretchPic || !host->WhiteShader || w <= 0 || h <= 0 || !HudColorVisible(color)) {
        return;
    }

    const shader_s *white = host->WhiteShader();
    if (!white) {
        return;
    }

    host->DrawStretchPic(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, color, white);
}

void HudDrawRoundedRect(const hud_host_t *host, int x, int y, int w, int h,
                        float radius_px, const float color[4])
{
    if (!host || w <= 0 || h <= 0 || !HudColorVisible(color)) {
        return;
    }

    if (!std::isfinite(radius_px) || radius_px <= 0.5f || !host->DrawPoly2D || !host->WhiteShader) {
        HudDrawRect(host, x, y, w, h, color);
        return;
    }

    const float max_r = 0.5f * (float)(std::min)(w, h);
    const float r = (radius_px > max_r) ? max_r : radius_px;
    if (r <= 0.5f) {
        HudDrawRect(host, x, y, w, h, color);
        return;
    }

    const shader_s *white = host->WhiteShader();
    if (!white) {
        return;
    }

    int segs = (int)std::ceil(r * 0.5f);
    if (segs < 2) {
        segs = 2;
    } else if (segs > 8) {
        segs = 8;
    }

    const int pts_per_corner = segs + 1;
    const int numverts = 4 * pts_per_corner; // <= 4 * 9 = 36 == HUD_MAX_ROUNDED_VERTS

    float verts[HUD_MAX_ROUNDED_VERTS][4];
    float st[HUD_MAX_ROUNDED_VERTS][2];
    std::uint8_t colors[HUD_MAX_ROUNDED_VERTS][4];
    unsigned short elems[HUD_MAX_ROUNDED_VERTS * 3];

    std::uint8_t rgba[4];
    HudColorToBytes(color, rgba);

    const float fx = (float)x;
    const float fy = (float)y;
    const float fw = (float)w;
    const float fh = (float)h;

    const float cx0 = fx + r;
    const float cy0 = fy + r;
    const float cx1 = fx + fw - r;
    const float cy1 = fy + fh - r;

    for (int s = 0; s <= segs; ++s) {
        float c0 = 1.0f;
        float s0 = 0.0f;
        if (s == segs) {
            c0 = 0.0f;
            s0 = 1.0f;
        } else if (s > 0) {
            const float ang = ((float)s / (float)segs) * HUD_HALF_PI;
            c0 = std::cos(ang);
            s0 = std::sin(ang);
        }

        // Top-left corner: (fx, fy + r) -> (fx + r, fy)
        const int i0 = s;
        verts[i0][0] = cx0 - r * c0;
        verts[i0][1] = cy0 - r * s0;

        // Top-right corner: (fx + fw - r, fy) -> (fx + fw, fy + r)
        const int i1 = pts_per_corner + s;
        verts[i1][0] = cx1 + r * s0;
        verts[i1][1] = cy0 - r * c0;

        // Bottom-right corner: (fx + fw, fy + fh - r) -> (fx + fw - r, fy + fh)
        const int i2 = 2 * pts_per_corner + s;
        verts[i2][0] = cx1 + r * c0;
        verts[i2][1] = cy1 + r * s0;

        // Bottom-left corner: (fx + r, fy + fh) -> (fx, fy + fh - r)
        const int i3 = 3 * pts_per_corner + s;
        verts[i3][0] = cx0 - r * s0;
        verts[i3][1] = cy1 + r * c0;
    }

    for (int i = 0; i < numverts; ++i) {
        verts[i][2] = 0.0f;
        verts[i][3] = 1.0f;
        st[i][0] = 0.5f;
        st[i][1] = 0.5f;
        colors[i][0] = rgba[0];
        colors[i][1] = rgba[1];
        colors[i][2] = rgba[2];
        colors[i][3] = rgba[3];
    }

    int numelems = 0;
    for (int i = 1; i < numverts - 1; ++i) {
        elems[numelems++] = 0;
        elems[numelems++] = (unsigned short)i;
        elems[numelems++] = (unsigned short)(i + 1);
    }

    host->DrawPoly2D(numverts, verts, st, colors, numelems, elems, white);
}

void HudDrawBorder(const hud_host_t *host, int x, int y, int w, int h,
                   int border_px, const float color[4])
{
    if (!host || w <= 0 || h <= 0 || border_px <= 0 || !HudColorVisible(color)) {
        return;
    }

    const int min_dim = (std::min)(w, h);
    if (border_px >= min_dim - border_px) {
        HudDrawRect(host, x, y, w, h, color);
        return;
    }

    const int b = border_px;
    const int inner_h = h - 2 * b;

    // 4 non-overlapping edge rects (no double-blending at corners)
    HudDrawRect(host, x, y, w, b, color);
    HudDrawRect(host, x, y + h - b, w, b, color);
    HudDrawRect(host, x, y + b, b, inner_h, color);
    HudDrawRect(host, x + w - b, y + b, b, inner_h, color);
}

void HudDrawLine(const hud_host_t *host, float x1, float y1, float x2, float y2,
                 float thickness_px, const float color[4])
{
    if (!host || !HudColorVisible(color)) {
        return;
    }

    if (!std::isfinite(x1) || !std::isfinite(y1) ||
        !std::isfinite(x2) || !std::isfinite(y2) ||
        !std::isfinite(thickness_px) || !(thickness_px > 0.0f)) {
        return;
    }

    const float thick = HudClampFloat(thickness_px, 1.0f, 16384.0f);
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    const float len_sq = dx * dx + dy * dy;
    if (!std::isfinite(len_sq)) {
        return;
    }

    // Horizontal fallback / crisp axis-aligned rect
    if (std::fabs(dy) <= 1e-4f) {
        const int rx0 = HudRoundInt((std::min)(x1, x2));
        const int rx1 = HudRoundInt((std::max)(x1, x2));
        const int rw = (std::max)(1, rx1 - rx0);
        const int rh = (std::max)(1, HudRoundInt(thick));
        const int ry = HudRoundInt(y1 - 0.5f * (float)rh);
        HudDrawRect(host, rx0, ry, rw, rh, color);
        return;
    }

    // Vertical fallback / crisp axis-aligned rect
    if (std::fabs(dx) <= 1e-4f) {
        const int ry0 = HudRoundInt((std::min)(y1, y2));
        const int ry1 = HudRoundInt((std::max)(y1, y2));
        const int rh = (std::max)(1, ry1 - ry0);
        const int rw = (std::max)(1, HudRoundInt(thick));
        const int rx = HudRoundInt(x1 - 0.5f * (float)rw);
        HudDrawRect(host, rx, ry0, rw, rh, color);
        return;
    }

    if (!host->DrawPoly2D || !host->WhiteShader) {
        const int rx0 = HudRoundInt((std::min)(x1, x2));
        const int ry0 = HudRoundInt((std::min)(y1, y2));
        const int rx1 = HudRoundInt((std::max)(x1, x2));
        const int ry1 = HudRoundInt((std::max)(y1, y2));
        const int min_t = (std::max)(1, HudRoundInt(thick));
        HudDrawRect(host, rx0, ry0, (std::max)(min_t, rx1 - rx0), (std::max)(min_t, ry1 - ry0), color);
        return;
    }

    const shader_s *white = host->WhiteShader();
    if (!white) {
        return;
    }

    const float len = std::sqrt(len_sq);
    if (!(len > 0.0f) || !std::isfinite(len)) {
        return;
    }

    const float half_t = thick * 0.5f;
    const float nx = (-dy / len) * half_t;
    const float ny = (dx / len) * half_t;

    float verts[4][4];
    float st[4][2];
    std::uint8_t colors[4][4];
    std::uint8_t rgba[4];
    HudColorToBytes(color, rgba);

    // Clockwise in screen space (Y-down)
    verts[0][0] = x1 - nx; verts[0][1] = y1 - ny;
    verts[1][0] = x2 - nx; verts[1][1] = y2 - ny;
    verts[2][0] = x2 + nx; verts[2][1] = y2 + ny;
    verts[3][0] = x1 + nx; verts[3][1] = y1 + ny;

    for (int i = 0; i < 4; ++i) {
        if (!std::isfinite(verts[i][0]) || !std::isfinite(verts[i][1])) {
            return;
        }
        verts[i][2] = 0.0f;
        verts[i][3] = 1.0f;
        st[i][0] = 0.5f;
        st[i][1] = 0.5f;
        colors[i][0] = rgba[0];
        colors[i][1] = rgba[1];
        colors[i][2] = rgba[2];
        colors[i][3] = rgba[3];
    }

    static const unsigned short elems[6] = { 0, 1, 2, 0, 2, 3 };
    host->DrawPoly2D(4, verts, st, colors, 6, elems, white);
}

void HudDrawProgressBar(const hud_host_t *host, int x, int y, int w, int h,
                        float value, float max_value,
                        const float bg_color[4], const float fill_color[4],
                        const float overstack_color[4],
                        bool vertical, bool segmented, int segments,
                        int segment_gap_px)
{
    if (!host || w <= 0 || h <= 0) {
        return;
    }

    if (HudColorVisible(bg_color)) {
        HudDrawRect(host, x, y, w, h, bg_color);
    }

    if (!std::isfinite(max_value) || !(max_value > 0.0f) ||
        !std::isfinite(value) || !(value > 0.0f)) {
        return;
    }

    const float base_ratio = HudClampFloat(value / max_value, 0.0f, 1.0f);
    float over_ratio = 0.0f;
    if (value > max_value && overstack_color != nullptr && HudColorVisible(overstack_color)) {
        over_ratio = HudClampFloat((value - max_value) / max_value, 0.0f, 1.0f);
    }

    const bool draw_base = (base_ratio > 0.0f) && HudColorVisible(fill_color);
    const bool draw_over = (over_ratio > 0.0f) && (overstack_color != nullptr) && HudColorVisible(overstack_color);
    if (!draw_base && !draw_over) {
        return;
    }

    if (segmented && segments >= 2) {
        const int span = vertical ? h : w;
        int seg_count = segments;
        if (seg_count > 256) {
            seg_count = 256;
        }
        if (seg_count > span) {
            seg_count = span;
        }
        if (seg_count >= 2) {
            int gap_px = segment_gap_px;
            if (gap_px < 0) {
                gap_px = 0;
                if (span >= seg_count * 6) {
                    gap_px = 2;
                } else if (span >= seg_count * 3) {
                    gap_px = 1;
                }
            }
            const int max_gap = (span > seg_count) ? ((span - seg_count) / (seg_count - 1)) : 0;
            if (gap_px > max_gap) {
                gap_px = max_gap;
            }
            if (gap_px < 0) {
                gap_px = 0;
            }
            const std::int64_t active_avail =
                (std::int64_t)span - (std::int64_t)gap_px * (std::int64_t)(seg_count - 1);

            for (int i = 0; i < seg_count; ++i) {
                const float seg_start = (float)i / (float)seg_count;
                const std::int64_t s0_64 =
                    ((std::int64_t)i * active_avail) / (std::int64_t)seg_count +
                    (std::int64_t)i * (std::int64_t)gap_px;
                const std::int64_t s1_64 =
                    ((std::int64_t)(i + 1) * active_avail) / (std::int64_t)seg_count +
                    (std::int64_t)i * (std::int64_t)gap_px;
                const int s0 = (int)s0_64;
                const int seg_len = (s1_64 > s0_64) ? (int)(s1_64 - s0_64) : 0;
                if (seg_len <= 0) {
                    continue;
                }

                if (draw_base && base_ratio > seg_start) {
                    const float frac = HudClampFloat((base_ratio - seg_start) * (float)seg_count, 0.0f, 1.0f);
                    int fill_len = HudRoundInt((float)seg_len * frac);
                    if (fill_len < 1) {
                        fill_len = 1;
                    }
                    if (fill_len > seg_len) {
                        fill_len = seg_len;
                    }
                    if (vertical) {
                        const int seg_bottom = y + h - s0;
                        HudDrawRect(host, x, seg_bottom - fill_len, w, fill_len, fill_color);
                    } else {
                        HudDrawRect(host, x + s0, y, fill_len, h, fill_color);
                    }
                }

                if (draw_over && over_ratio > seg_start) {
                    const float frac = HudClampFloat((over_ratio - seg_start) * (float)seg_count, 0.0f, 1.0f);
                    int over_len = HudRoundInt((float)seg_len * frac);
                    if (over_len < 1) {
                        over_len = 1;
                    }
                    if (over_len > seg_len) {
                        over_len = seg_len;
                    }
                    if (vertical) {
                        const int seg_bottom = y + h - s0;
                        HudDrawRect(host, x, seg_bottom - over_len, w, over_len, overstack_color);
                    } else {
                        HudDrawRect(host, x + s0, y, over_len, h, overstack_color);
                    }
                }
            }
            return;
        }
    }

    if (draw_base) {
        if (vertical) {
            int fh = HudRoundInt((float)h * base_ratio);
            if (fh < 1) {
                fh = 1;
            } else if (fh > h) {
                fh = h;
            }
            HudDrawRect(host, x, y + h - fh, w, fh, fill_color);
        } else {
            int fw = HudRoundInt((float)w * base_ratio);
            if (fw < 1) {
                fw = 1;
            } else if (fw > w) {
                fw = w;
            }
            HudDrawRect(host, x, y, fw, h, fill_color);
        }
    }

    if (draw_over) {
        if (vertical) {
            int oh = HudRoundInt((float)h * over_ratio);
            if (oh < 1) {
                oh = 1;
            } else if (oh > h) {
                oh = h;
            }
            HudDrawRect(host, x, y + h - oh, w, oh, overstack_color);
        } else {
            int ow = HudRoundInt((float)w * over_ratio);
            if (ow < 1) {
                ow = 1;
            } else if (ow > w) {
                ow = w;
            }
            HudDrawRect(host, x, y, ow, h, overstack_color);
        }
    }
}

void HudStripColorCodes(const char *src, char *dst, std::size_t cap)
{
    if (!dst || cap == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::size_t out = 0;
    for (std::size_t i = 0; src[i] != '\0' && out + 1 < cap; ) {
        if (src[i] == '^' && src[i + 1] != '\0') {
            const char next = src[i + 1];
            if (next == '^') {
                dst[out++] = '^';
                i += 2;
                continue;
            }
            if (next >= '0' && next <= '9') {
                i += 2;
                continue;
            }
        }
        dst[out++] = src[i++];
    }
    dst[out] = '\0';
}

void HudDrawText(const hud_host_t *host, int x, int y, int align, const char *str,
                 qfontface_s *font, const float color[4],
                 bool shadow, float shadow_offset_px,
                 const float shadow_color[4], int flags)
{
    if (!host || !host->DrawString || !str || !str[0] || !HudColorVisible(color)) {
        return;
    }

    if (shadow) {
        const int off = std::isfinite(shadow_offset_px) ? HudRoundInt(shadow_offset_px) : 1;
        float sc[4] = { 0.0f, 0.0f, 0.0f, color[3] };
        bool draw_shadow = true;
        if (shadow_color != nullptr) {
            if (HudColorVisible(shadow_color)) {
                sc[0] = shadow_color[0];
                sc[1] = shadow_color[1];
                sc[2] = shadow_color[2];
                sc[3] = shadow_color[3];
            } else {
                draw_shadow = false;
            }
        }
        if (draw_shadow) {
            char shadow_buf[512];
            const char *shadow_str = str;
            if (std::strchr(str, '^') != nullptr) {
                HudStripColorCodes(str, shadow_buf, sizeof(shadow_buf));
                shadow_str = shadow_buf;
            }
            host->DrawString(x + off, y + off, align, shadow_str, font, sc, flags);
        }
    }

    float c[4] = { color[0], color[1], color[2], color[3] };
    host->DrawString(x, y, align, str, font, c, flags);
}

void HudDrawIcon(const hud_host_t *host, int x, int y, int w, int h,
                 const shader_s *shader, const float color[4])
{
    if (!host || !host->DrawStretchPic || !shader || w <= 0 || h <= 0 || !HudColorVisible(color)) {
        return;
    }

    host->DrawStretchPic(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, color, shader);
}

void HudDrawSubIcon(const hud_host_t *host, int x, int y, int w, int h,
                    float s1, float t1, float s2, float t2,
                    const shader_s *shader, const float color[4])
{
    if (!host || !host->DrawStretchPic || !shader || w <= 0 || h <= 0 || !HudColorVisible(color)) {
        return;
    }

    if (!std::isfinite(s1) || !std::isfinite(t1) ||
        !std::isfinite(s2) || !std::isfinite(t2)) {
        return;
    }

    host->DrawStretchPic(x, y, w, h, s1, t1, s2, t2, color, shader);
}

void HudDrawRotatedIcon(const hud_host_t *host, int x, int y, int w, int h,
                        float angle_deg, const shader_s *shader, const float color[4])
{
    if (!host || !host->DrawRotatedStretchPic || !shader || w <= 0 || h <= 0 ||
        !HudColorVisible(color) || !std::isfinite(angle_deg)) {
        return;
    }

    host->DrawRotatedStretchPic(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, angle_deg, color, shader);
}

bool HudPushScissor(const hud_host_t *host, int x, int y, int w, int h)
{
    if (!host || !host->GetScissor || !host->SetScissor || s_scissor_depth >= HUD_MAX_SCISSOR_DEPTH) {
        return false;
    }

    int cx = 0;
    int cy = 0;
    int cw = 0;
    int ch = 0;
    host->GetScissor(&cx, &cy, &cw, &ch);

    s_scissor_stack[s_scissor_depth].x = cx;
    s_scissor_stack[s_scissor_depth].y = cy;
    s_scissor_stack[s_scissor_depth].w = cw;
    s_scissor_stack[s_scissor_depth].h = ch;
    ++s_scissor_depth;

    const std::int64_t cw_safe = (cw > 0) ? (std::int64_t)cw : 0;
    const std::int64_t ch_safe = (ch > 0) ? (std::int64_t)ch : 0;
    const std::int64_t w_safe = (w > 0) ? (std::int64_t)w : 0;
    const std::int64_t h_safe = (h > 0) ? (std::int64_t)h : 0;

    const std::int64_t ix = (std::max)((std::int64_t)cx, (std::int64_t)x);
    const std::int64_t iy = (std::max)((std::int64_t)cy, (std::int64_t)y);
    const std::int64_t ir = (std::min)((std::int64_t)cx + cw_safe, (std::int64_t)x + w_safe);
    const std::int64_t ib = (std::min)((std::int64_t)cy + ch_safe, (std::int64_t)y + h_safe);

    const int iw = (ir > ix) ? (int)(ir - ix) : 0;
    const int ih = (ib > iy) ? (int)(ib - iy) : 0;

    host->SetScissor((int)ix, (int)iy, iw, ih);
    return true;
}

void HudPopScissor(const hud_host_t *host)
{
    if (s_scissor_depth <= 0) {
        return;
    }

    --s_scissor_depth;
    if (host && host->SetScissor) {
        const hud_rect_t &prev = s_scissor_stack[s_scissor_depth];
        host->SetScissor(prev.x, prev.y, prev.w, prev.h);
    }
}

void HudResetScissorStack(void)
{
    s_scissor_depth = 0;
}

int HudGetScissorStackDepth(void)
{
    return s_scissor_depth;
}
