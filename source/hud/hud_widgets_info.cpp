#include "hud_widgets.h"
#include "hud_draw2d.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace {

static const int HUD_SHADER_CACHE_CAP = 64;
static const int HUD_STAT_MINUS_FRAME = 10;

struct hud_shader_cache_entry_t {
    char path[80];
    shader_s *shader;
};

struct hud_shader_cache_t {
    const hud_host_t *host;
    void *user;
    shader_s *(*register_pic)(const char *);
    int count;
    hud_shader_cache_entry_t entries[HUD_SHADER_CACHE_CAP];
};

hud_shader_cache_t s_info_shader_cache = {};

char ToLowerAscii(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c + ('a' - 'A'));
    }
    return c;
}

bool StrCaseEq(const char *a, const char *b)
{
    if (!a || !b) {
        return a == b;
    }
    while (*a && *b) {
        if (ToLowerAscii(*a) != ToLowerAscii(*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == *b;
}

void CopyStr(char *dst, std::size_t dst_cap, const char *src)
{
    if (!dst || dst_cap == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::size_t i = 0;
    while (i + 1 < dst_cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

int ResolveInfoBarSegments(const hud_widget_t *w)
{
    if (!w || w->style.bar_segments == 0) {
        return 10;
    }
    int segs = static_cast<int>(w->style.bar_segments);
    if (segs < 2) segs = 2;
    if (segs > 50) segs = 50;
    return segs;
}

int ResolveInfoBarSegmentGapPx(const hud_widget_t *w, const hud_viewport_t *vp)
{
    if (!w || !vp || !std::isfinite(w->style.bar_segment_gap) || w->style.bar_segment_gap <= 0.0f) {
        return 0;
    }
    return (std::max)(0, HudSafeRoundInt(w->style.bar_segment_gap * vp->unit_px));
}

void AppendStr(char *dst, std::size_t dst_cap, const char *src)
{
    if (!dst || dst_cap == 0 || !src) {
        return;
    }
    std::size_t len = std::strlen(dst);
    std::size_t i = 0;
    while (len + 1 < dst_cap && src[i] != '\0') {
        dst[len++] = src[i++];
    }
    if (len < dst_cap) {
        dst[len] = '\0';
    }
}

void CopyColor4(float dst[4], const float src[4])
{
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = src[3];
}

float Clamp01(float v)
{
    if (!std::isfinite(v) || v < 0.0f) {
        return 0.0f;
    }
    if (v > 1.0f) {
        return 1.0f;
    }
    return v;
}

float ClampFloat(float v, float lo, float hi)
{
    if (!std::isfinite(v)) {
        return lo;
    }
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

shader_s *RegisterPicCached(const hud_host_t *host, const char *path)
{
    if (!host || !host->RegisterPic || !path || path[0] == '\0') {
        return nullptr;
    }

    if (s_info_shader_cache.host != host ||
        s_info_shader_cache.user != host->user ||
        s_info_shader_cache.register_pic != host->RegisterPic) {
        s_info_shader_cache.host = host;
        s_info_shader_cache.user = host->user;
        s_info_shader_cache.register_pic = host->RegisterPic;
        s_info_shader_cache.count = 0;
    }

    for (int i = 0; i < s_info_shader_cache.count; ++i) {
        if (std::strcmp(s_info_shader_cache.entries[i].path, path) == 0) {
            return s_info_shader_cache.entries[i].shader;
        }
    }

    shader_s *sh = host->RegisterPic(path);
    if (s_info_shader_cache.count < HUD_SHADER_CACHE_CAP &&
        std::strlen(path) < sizeof(s_info_shader_cache.entries[0].path)) {
        hud_shader_cache_entry_t &entry = s_info_shader_cache.entries[s_info_shader_cache.count++];
        CopyStr(entry.path, sizeof(entry.path), path);
        entry.shader = sh;
    }
    return sh;
}

void EvalWidgetColors(const hud_widget_t *w, const hud_telemetry_t *telem,
                      float out_fg[4], float out_bg[4])
{
    bool pulse = false;
    HudEvalColorRules(w, telem, out_fg, out_bg, &pulse);

    if (w->style.use_team_color && telem && telem->team_color[3] > 0.0f) {
        if (out_fg[0] == w->style.fg_color[0] &&
            out_fg[1] == w->style.fg_color[1] &&
            out_fg[2] == w->style.fg_color[2]) {
            out_fg[0] = telem->team_color[0];
            out_fg[1] = telem->team_color[1];
            out_fg[2] = telem->team_color[2];
        }
    }

    if (pulse && telem) {
        const float phase = 0.5f + 0.5f * std::sin(static_cast<float>(telem->time_ms) * 0.012f);
        const float mod = 0.45f + 0.55f * phase;
        out_fg[3] = Clamp01(out_fg[3] * mod);
    }
}

void DrawWidgetChrome(const hud_host_t *host, const hud_widget_t *w, const hud_viewport_t *vp,
                      const float bg[4])
{
    const int x = w->resolved_x;
    const int y = w->resolved_y;
    const int width = w->resolved_w;
    const int height = w->resolved_h;
    if (width <= 0 || height <= 0) {
        return;
    }

    const float min_axis = static_cast<float>((std::min)(width, height));

    if (bg[3] > 0.0f) {
        if (w->style.corner_radius.value > 0.0f) {
            const float radius_px = static_cast<float>(HudScaleBorderPx(vp, w->style.corner_radius, min_axis));
            HudDrawRoundedRect(host, x, y, width, height, radius_px, bg);
        } else {
            HudDrawRect(host, x, y, width, height, bg);
        }
    }

    if (w->style.border_width.value > 0.0f && w->style.border_color[3] > 0.0f) {
        const int border_px = HudScaleBorderPx(vp, w->style.border_width, min_axis);
        if (border_px > 0) {
            HudDrawBorder(host, x, y, width, height, border_px, w->style.border_color);
        }
    }
}

struct hud_inner_rect_t {
    int x;
    int y;
    int w;
    int h;
};

hud_inner_rect_t ComputeInnerRect(const hud_widget_t *w, const hud_viewport_t *vp)
{
    int pad_x = HudSafeRoundInt(w->style.padding_x * vp->unit_px);
    int pad_y = HudSafeRoundInt(w->style.padding_y * vp->unit_px);
    if (pad_x < 0) {
        pad_x = 0;
    }
    if (pad_y < 0) {
        pad_y = 0;
    }

    hud_inner_rect_t r;
    r.x = w->resolved_x + pad_x;
    r.y = w->resolved_y + pad_y;
    r.w = (std::max)(0, w->resolved_w - 2 * pad_x);
    r.h = (std::max)(0, w->resolved_h - 2 * pad_y);
    return r;
}

int AlignTopForTextAlign(std::uint8_t text_align)
{
    switch (text_align) {
    case 1:  return HUD_ALIGN_CENTER_TOP;
    case 2:  return HUD_ALIGN_RIGHT_TOP;
    case 0:
    default: return HUD_ALIGN_LEFT_TOP;
    }
}

int AlignMiddleForTextAlign(std::uint8_t text_align)
{
    switch (text_align) {
    case 1:  return HUD_ALIGN_CENTER_MIDDLE;
    case 2:  return HUD_ALIGN_RIGHT_MIDDLE;
    case 0:
    default: return HUD_ALIGN_LEFT_MIDDLE;
    }
}

int AnchorXForTextAlign(const hud_inner_rect_t &r, std::uint8_t text_align)
{
    switch (text_align) {
    case 1:  return r.x + r.w / 2;
    case 2:  return r.x + r.w;
    case 0:
    default: return r.x;
    }
}

float ResolveShadowOffsetPx(const hud_widget_t *w, const hud_viewport_t *vp, int axis_px)
{
    if (w->style.shadow_offset.value > 0.0f) {
        return static_cast<float>(HudScaleBorderPx(vp, w->style.shadow_offset, static_cast<float>(axis_px)));
    }
    return 1.0f;
}

void DrawStyledText(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp,
                    int x, int y, int align, const char *str, const float color[4],
                    bool special_font = false)
{
    if (!str || str[0] == '\0') {
        return;
    }
    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, special_font);
    const float shadow_px = ResolveShadowOffsetPx(w, vp, w->resolved_h);
    float shadow_col[4] = {
        w->style.shadow_color[0],
        w->style.shadow_color[1],
        w->style.shadow_color[2],
        Clamp01(w->style.shadow_color[3]) * Clamp01(color[3])
    };
    HudDrawText(host, x, y, align, str, font, color, w->style.text_shadow, shadow_px, shadow_col, 0);
}

void DrawStyledTextWidth(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp,
                         int x, int y, int align, const char *str, std::size_t max_w,
                         const float color[4], bool special_font = false)
{
    if (!host || !str || str[0] == '\0' || color[3] <= 0.0f || max_w == 0) {
        return;
    }
    if (!host->DrawStringWidth) {
        DrawStyledText(host, w, vp, x, y, align, str, color, special_font);
        return;
    }
    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, special_font);
    if (w->style.text_shadow) {
        const int off = HudSafeRoundInt(ResolveShadowOffsetPx(w, vp, w->resolved_h));
        float shadow_col[4] = {
            w->style.shadow_color[0],
            w->style.shadow_color[1],
            w->style.shadow_color[2],
            Clamp01(w->style.shadow_color[3]) * Clamp01(color[3])
        };
        if (shadow_col[3] > 0.0f) {
            char shadow_buf[512];
            const char *shadow_str = str;
            if (std::strchr(str, '^') != nullptr) {
                HudStripColorCodes(str, shadow_buf, sizeof(shadow_buf));
                shadow_str = shadow_buf;
            }
            host->DrawStringWidth(x + off, y + off, align, shadow_str, max_w, font, shadow_col, 0);
        }
    }
    float fg_mut[4] = { color[0], color[1], color[2], color[3] };
    host->DrawStringWidth(x, y, align, str, max_w, font, fg_mut, 0);
}

void DrawSbNums(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp,
                int x, int y, int avail_w, int avail_h, int align, int value, const float color[4])
{
    char buf[24];
    const int n = std::snprintf(buf, sizeof(buf), "%d", value);
    if (n <= 0 || avail_w <= 0 || avail_h <= 0) {
        return;
    }
    const int len = static_cast<int>(std::strlen(buf));
    if (len <= 0) {
        return;
    }

    shader_s *sbnums = RegisterPicCached(host, "gfx/hud/sbnums");
    if (!sbnums) {
        const int tx = (align % 3 == 1) ? (x + avail_w / 2) : ((align % 3 == 2) ? (x + avail_w) : x);
        const int ty = y + avail_h / 2;
        DrawStyledText(host, w, vp, tx, ty, (align % 3) + 3, buf, color);
        return;
    }

    int char_h = avail_h;
    int char_w = char_h;
    if (char_w * len > avail_w) {
        char_w = (std::max)(1, avail_w / len);
        char_h = (std::min)(avail_h, (std::max)(1, char_w));
    }

    const int total_w = char_w * len;
    int draw_x = x;
    if ((align % 3) == 1) {
        draw_x = x + (avail_w - total_w) / 2;
    } else if ((align % 3) == 2) {
        draw_x = x + avail_w - total_w;
    }
    int draw_y = y + (avail_h - char_h) / 2;
    if ((align / 3) == 0) {
        draw_y = y;
    } else if ((align / 3) == 2) {
        draw_y = y + avail_h - char_h;
    }

    for (int i = 0; i < len; ++i) {
        int frame = 0;
        if (buf[i] == '-') {
            frame = HUD_STAT_MINUS_FRAME;
        } else if (buf[i] >= '0' && buf[i] <= '9') {
            frame = buf[i] - '0';
        } else {
            continue;
        }

        const float u = static_cast<float>(frame & 3) * 0.25f;
        const float v = static_cast<float>(frame >> 2) * 0.25f;
        HudDrawSubIcon(host, draw_x, draw_y, char_w, char_h, u, v, u + 0.25f, v + 0.25f, sbnums, color);
        draw_x += char_w;
    }
}

int MeasureTextWidth(const hud_host_t *host, qfontface_s *font, const char *str)
{
    if (!host || !host->StrWidth || !str || str[0] == '\0') {
        return static_cast<int>(str ? std::strlen(str) * 6 : 0);
    }
    return static_cast<int>(host->StrWidth(str, font, 0, 0));
}

int MeasureFontHeight(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, qfontface_s *font)
{
    if (host && host->FontHeight && font) {
        const std::size_t fh = host->FontHeight(font);
        if (fh > 0) {
            return static_cast<int>(fh);
        }
    }
    return HudScaleFontPx(vp, w->style.font_size);
}

void GetTeamColor(const hud_telemetry_t *telem, int team, float alpha, float out_col[4])
{
    if (team == HUD_TEAM_ALPHA && telem && telem->team_alpha_color[3] > 0.0f) {
        CopyColor4(out_col, telem->team_alpha_color);
    } else if (team == HUD_TEAM_BETA && telem && telem->team_beta_color[3] > 0.0f) {
        CopyColor4(out_col, telem->team_beta_color);
    } else if (team == HUD_TEAM_ALPHA) {
        out_col[0] = 1.0f; out_col[1] = 0.25f; out_col[2] = 0.25f; out_col[3] = 1.0f;
    } else if (team == HUD_TEAM_BETA) {
        out_col[0] = 0.25f; out_col[1] = 0.55f; out_col[2] = 1.0f; out_col[3] = 1.0f;
    } else if (telem && telem->team_color[3] > 0.0f && team > HUD_TEAM_PLAYERS) {
        CopyColor4(out_col, telem->team_color);
    } else {
        out_col[0] = 1.0f; out_col[1] = 1.0f; out_col[2] = 1.0f; out_col[3] = 1.0f;
    }
    out_col[3] = Clamp01(out_col[3] * Clamp01(alpha));
}

// Matches q_math.c:LinearMovementWithOvershoot
float LinearOvershoot(float start, float end, float duration, float freq, float decay, float t)
{
    if (duration <= 0.0f || !std::isfinite(t)) {
        return end;
    }
    if (t <= 0.0f) {
        return start;
    }
    if (t < duration) {
        return start + (end - start) * t / duration;
    }

    const float e_arg = decay * (t - duration);
    if (e_arg > 5.0f) {
        return end;
    }

    static const float kTwoPi = 6.28318530717958647692f;
    const float e = std::exp(e_arg);
    const float amplitude = (end - start) / duration;
    const float phase = freq * kTwoPi;
    return end + amplitude * std::sin((t - duration) * phase) / e / phase;
}

bool EvalRuleStatValue(hud_rule_stat_t stat_id, const hud_telemetry_t *telem, float *out_val)
{
    if (!telem || !out_val) {
        return false;
    }
    switch (stat_id) {
    case HUD_STAT_HEALTH:
        *out_val = static_cast<float>(telem->health);
        return true;
    case HUD_STAT_ARMOR:
        *out_val = static_cast<float>(telem->armor);
        return true;
    case HUD_STAT_AMMO:
        *out_val = static_cast<float>(telem->ammo);
        return true;
    case HUD_STAT_AMMO_LOW:
        *out_val = (telem->ammo > 0 && telem->ammo < telem->ammo_low) ? 1.0f : 0.0f;
        return true;
    case HUD_STAT_PICKUP_ITEM:
        *out_val = (telem->show_pickup > 0) ? static_cast<float>(telem->pickup_item) : 0.0f;
        return true;
    case HUD_STAT_SPEED:
        *out_val = static_cast<float>(telem->speed);
        return true;
    case HUD_STAT_SCORE:
        *out_val = static_cast<float>(telem->score);
        return true;
    case HUD_STAT_EFFECTIVE_HEALTH: {
        const int ehp = HudComputeEffectiveHealth(telem);
        if (ehp == HUD_STAT_NOTSET) {
            return false;
        }
        *out_val = static_cast<float>(ehp);
        return true;
    }
    case HUD_STAT_NONE:
    default:
        return false;
    }
}

void FormatRaceTenths(int tenths_total, char *out_buf, std::size_t out_cap)
{
    if (!out_buf || out_cap == 0) {
        return;
    }
    if (tenths_total < 0) {
        tenths_total = 0;
    }
    const int min = tenths_total / 600;
    const int sec = (tenths_total / 10) % 60;
    const int tenths = tenths_total % 10;
    std::snprintf(out_buf, out_cap, "%02d:%02d.%d", min, sec, tenths);
}

// ============================================================================
// 1. HUD_W_ITEM_TIMERS
// ============================================================================
void DrawItemTimersWidget(const hud_host_t *host, hud_widget_t *w,
                          const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_item_timers == 0 ||
        telem->match_state >= HUD_MATCH_POSTMATCH ||
        telem->num_item_timers <= 0) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const float icon_hu = (w->style.icon_size > 0.0f) ? w->style.icon_size : 14.0f;
    int item_px = 1;
    int gap_px = 0;
    HudQuantizeListItem(vp, icon_hu, w->style.item_spacing, &item_px, &gap_px);

    const int step = (std::max)(1, item_px + gap_px);
    const int count = (std::min)(telem->num_item_timers, HUD_MAX_ITEM_TIMERS);
    const int text_gap = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    for (int i = 0; i < count; ++i) {
        const int ry = inner.y + i * step;
        if (ry >= inner.y + inner.h) {
            break;
        }
        const hud_item_timer_t &t = telem->item_timers[i];
        if (t.item_tag <= 0 && t.icon[0] == '\0') {
            continue;
        }

        if (t.team == HUD_TEAM_ALPHA || t.team == HUD_TEAM_BETA) {
            float tcol[4];
            GetTeamColor(telem, t.team, 0.5f * fg[3], tcol);
            HudDrawRect(host, inner.x, ry, inner.w, item_px, tcol);
        }

        int cx = inner.x;
        int rem_w = inner.w;

        if (w->style.show_icon && t.icon[0] != '\0') {
            shader_s *sh = RegisterPicCached(host, t.icon);
            if (sh) {
                HudDrawIcon(host, cx, ry, item_px, item_px, sh, fg);
            }
            cx += item_px + text_gap;
            rem_w = (std::max)(0, rem_w - (item_px + text_gap));
        }

        if (rem_w > 0 && t.count_sec > 0 && w->style.show_value) {
            const int num_h = (std::max)(8, HudSafeRoundInt(static_cast<float>(item_px) * 0.7f));
            const int num_w = (w->style.show_label && t.location[0] != '\0') ? (rem_w / 2) : rem_w;
            if (w->style.numeric_sprites) {
                DrawSbNums(host, w, vp, cx, ry + (item_px - num_h) / 2, num_w, num_h,
                           HUD_ALIGN_LEFT_MIDDLE, t.count_sec, fg);
                cx += num_w + text_gap;
                rem_w = (std::max)(0, rem_w - (num_w + text_gap));
            } else {
                char cbuf[16];
                std::snprintf(cbuf, sizeof(cbuf), "%d", t.count_sec);
                DrawStyledText(host, w, vp, cx, ry + item_px / 2, HUD_ALIGN_LEFT_MIDDLE, cbuf, fg);
                qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
                const int adv = MeasureTextWidth(host, font, cbuf) + text_gap;
                cx += adv;
                rem_w = (std::max)(0, rem_w - adv);
            }
        }

        if (rem_w > 0 && w->style.show_label && t.location[0] != '\0') {
            float loc_col[4];
            if (t.team == HUD_TEAM_ALPHA || t.team == HUD_TEAM_BETA) {
                GetTeamColor(telem, t.team, fg[3], loc_col);
            } else {
                CopyColor4(loc_col, fg);
            }
            DrawStyledTextWidth(host, w, vp, cx, ry + item_px / 2, HUD_ALIGN_LEFT_MIDDLE,
                                t.location, static_cast<std::size_t>(rem_w), loc_col);
        }
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 2. HUD_W_OBITUARIES
// ============================================================================
void DrawObituariesWidget(const hud_host_t *host, hud_widget_t *w,
                          const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if ((telem->show_obituaries & 1) == 0 || telem->num_obituaries <= 0) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const float icon_hu = (w->style.icon_size > 0.0f) ? w->style.icon_size : 10.0f;
    int icon_px = 1;
    int gap_px = 0;
    HudQuantizeListItem(vp, icon_hu, w->style.item_spacing, &icon_px, &gap_px);

    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
    const int font_h = MeasureFontHeight(host, w, vp, font);
    const int line_h = (std::max)(font_h, icon_px);
    const int row_step = (std::max)(1, line_h + gap_px);
    const int max_rows = inner.h / row_step;
    if (inner.w < icon_px || max_rows <= 0) {
        return;
    }

    const int total = (std::min)(telem->num_obituaries, HUD_MAX_OBITUARIES);
    int active_indices[HUD_MAX_OBITUARIES];
    int active_count = 0;
    for (int i = 0; i < total; ++i) {
        const hud_obituary_t &ob = telem->obituaries[i];
        if (ob.type != HUD_OBIT_NONE && ob.age_ms >= 0 && ob.age_ms <= 5000) {
            active_indices[active_count++] = i;
        }
    }
    if (active_count == 0) {
        return;
    }

    const int skip = (active_count > max_rows) ? (active_count - max_rows) : 0;
    const int name_max_w = (std::max)(1, (inner.w - icon_px) / 2);
    const int pad_x = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    int row = 0;
    for (int idx = skip; idx < active_count; ++idx) {
        const hud_obituary_t &ob = telem->obituaries[active_indices[idx]];
        const int ry = inner.y + row * row_step;
        ++row;

        const bool has_attacker = (ob.type != HUD_OBIT_ACCIDENT && ob.attacker[0] != '\0');
        const int att_w = has_attacker ? (std::min)(MeasureTextWidth(host, font, ob.attacker), name_max_w) : 0;
        const int vic_w = (ob.victim[0] != '\0') ? (std::min)(MeasureTextWidth(host, font, ob.victim), name_max_w) : 0;
        const int row_w = att_w + (has_attacker ? pad_x : 0) + icon_px + (vic_w > 0 ? pad_x + vic_w : 0);

        int x_cur = inner.x;
        if (w->style.text_align == 1) {
            x_cur = inner.x + (inner.w - row_w) / 2;
        } else if (w->style.text_align == 2) {
            x_cur = inner.x + inner.w - row_w;
        }

        if (has_attacker) {
            float att_col[4];
            GetTeamColor(telem, ob.attacker_team, fg[3], att_col);
            DrawStyledTextWidth(host, w, vp, x_cur, ry + line_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                                ob.attacker, static_cast<std::size_t>(name_max_w), att_col);
            x_cur += att_w + pad_x;
        }

        shader_s *wsh = (ob.icon[0] != '\0') ? RegisterPicCached(host, ob.icon) : nullptr;
        if (wsh && w->style.show_icon) {
            HudDrawIcon(host, x_cur, ry + (line_h - icon_px) / 2, icon_px, icon_px, wsh, fg);
        }
        x_cur += icon_px;

        if (vic_w > 0) {
            x_cur += pad_x;
            float vic_col[4];
            GetTeamColor(telem, ob.victim_team, fg[3], vic_col);
            DrawStyledTextWidth(host, w, vp, x_cur, ry + line_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                                ob.victim, static_cast<std::size_t>(name_max_w), vic_col);
        }
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 3. HUD_W_VOICES
// ============================================================================
void DrawVoicesWidget(const hud_host_t *host, hud_widget_t *w,
                      const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!telem->enable_voice || telem->num_voices <= 0) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const float icon_hu = (w->style.icon_size > 0.0f) ? w->style.icon_size : 11.0f;
    int icon_px = 1;
    int gap_px = 0;
    HudQuantizeListItem(vp, icon_hu, w->style.item_spacing, &icon_px, &gap_px);

    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
    const int font_h = MeasureFontHeight(host, w, vp, font);
    const int line_h = (std::max)(font_h, icon_px);
    const int row_step = (std::max)(1, line_h + gap_px);
    const int max_rows = inner.h / row_step;
    if (inner.w < icon_px || max_rows <= 0) {
        return;
    }

    const int count = (std::min)((std::min)(telem->num_voices, HUD_MAX_VOICES), max_rows);
    const int xspacing = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));

    int max_name_w = 0;
    for (int i = 0; i < count; ++i) {
        char display[100];
        if (telem->voices[i].clan[0] != '\0') {
            std::snprintf(display, sizeof(display), "%s %s", telem->voices[i].clan, telem->voices[i].name);
        } else {
            CopyStr(display, sizeof(display), telem->voices[i].name);
        }
        const int nw = MeasureTextWidth(host, font, display);
        if (nw > max_name_w) {
            max_name_w = nw;
        }
    }
    const int avail_name_w = (std::max)(0, inner.w - icon_px * 2 - xspacing * 3);
    const int box_name_w = (std::min)(max_name_w, avail_name_w);
    const int row_w = (std::min)(inner.w, icon_px * 2 + box_name_w + xspacing * 3);

    shader_s *balloon_sh = RegisterPicCached(host, "gfx/2d/bubblechat");

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    for (int i = 0; i < count; ++i) {
        const hud_voice_t &v = telem->voices[i];
        const int ry = inner.y + i * row_step;

        float row_bg[4];
        if (v.team == HUD_TEAM_ALPHA || v.team == HUD_TEAM_BETA) {
            GetTeamColor(telem, v.team, 0.25f * fg[3], row_bg);
        } else {
            row_bg[0] = 0.0f; row_bg[1] = 0.0f; row_bg[2] = 0.0f; row_bg[3] = 0.25f * fg[3];
        }
        HudDrawRect(host, inner.x, ry, row_w, line_h, row_bg);

        int cx = inner.x;
        // Reserve avatar slot on left
        if (v.avatar_shader) {
            HudDrawIcon(host, cx, ry + (line_h - icon_px) / 2, icon_px, icon_px, v.avatar_shader, fg);
        }
        cx += icon_px + xspacing;

        char display[100];
        if (v.clan[0] != '\0') {
            std::snprintf(display, sizeof(display), "%s %s", v.clan, v.name);
        } else {
            CopyStr(display, sizeof(display), v.name);
        }
        if (box_name_w > 0) {
            DrawStyledTextWidth(host, w, vp, cx, ry + line_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                                display, static_cast<std::size_t>(box_name_w), fg);
        }
        cx += box_name_w + xspacing;

        if (balloon_sh && cx + icon_px <= inner.x + inner.w) {
            HudDrawIcon(host, cx, ry + (line_h - icon_px) / 2, icon_px, icon_px, balloon_sh, fg);
        }
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 4. HUD_W_CHAT
// ============================================================================
void DrawChatWidget(const hud_host_t *host, hud_widget_t *w,
                    const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (host->DrawNativeWidget != nullptr) {
        (void)host->DrawNativeWidget(w, vp, host->user);
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
    const int line_h = (std::max)(8, MeasureFontHeight(host, w, vp, font));

    static const char *const kSampleChat[] = {
        "^7PlayerOne: ^2gl hf",
        "^7Teammate: ^3taking mega"
    };

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    int y = inner.y;
    for (int i = 0; i < 2; ++i) {
        if (y + line_h > inner.y + inner.h) {
            break;
        }
        // Live CG_DrawChat renders without drop shadow; match in-game appearance in editor preview.
        if (host->DrawStringWidth) {
            float fg_mut[4] = { fg[0], fg[1], fg[2], fg[3] };
            host->DrawStringWidth(inner.x, y, HUD_ALIGN_LEFT_TOP,
                                  kSampleChat[i], static_cast<std::size_t>(inner.w), font, fg_mut, 0);
        } else {
            HudDrawText(host, inner.x, y, HUD_ALIGN_LEFT_TOP, kSampleChat[i], font, fg, false);
        }
        y += line_h;
    }
    if (telem->chat_mode > 0 && y + line_h <= inner.y + inner.h) {
        const char *prompt = (telem->chat_mode == 2) ? "say_team: _" : "say: _";
        if (host->DrawStringWidth) {
            float fg_mut[4] = { fg[0], fg[1], fg[2], fg[3] };
            host->DrawStringWidth(inner.x, y, HUD_ALIGN_LEFT_TOP,
                                  prompt, static_cast<std::size_t>(inner.w), font, fg_mut, 0);
        } else {
            HudDrawText(host, inner.x, y, HUD_ALIGN_LEFT_TOP, prompt, font, fg, false);
        }
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 5. HUD_W_AWARDS
// ============================================================================
void DrawAwardsWidget(const hud_host_t *host, hud_widget_t *w,
                      const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_awards == 0 || telem->num_awards <= 0) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const int total = (std::min)(telem->num_awards, HUD_MAX_AWARDS);
    int active[HUD_MAX_AWARDS];
    int count = 0;
    for (int i = 0; i < total; ++i) {
        const hud_award_t &aw = telem->awards[i];
        if (aw.text[0] != '\0' && aw.age_ms >= 0 && aw.age_ms <= 5000) {
            active[count++] = i;
        }
    }
    if (count == 0) {
        return;
    }

    DrawWidgetChrome(host, w, vp, bg);

    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
    const int line_h = (std::max)(8, MeasureFontHeight(host, w, vp, font));
    const int total_h = count * line_h;

    const float target_x = static_cast<float>(AnchorXForTextAlign(inner, w->style.text_align));
    const float start_x = (w->style.text_align == 2) ? static_cast<float>(vp->vid_w) : 0.0f;
    const int align = AlignTopForTextAlign(w->style.text_align);

    const int base_y = telem->scoreboard_shown
        ? (inner.y + (std::max)(0, inner.h - total_h))
        : inner.y;

    for (int i = 0; i < count; ++i) {
        const hud_award_t &aw = telem->awards[active[i]];
        const float move_t = static_cast<float>(aw.age_ms) * 0.001f;
        const int draw_x = HudSafeRoundInt(
            LinearOvershoot(start_x, target_x, 0.2f, 6.0f, 10.0f, move_t));
        const int draw_y = base_y + i * line_h;

        float col[4];
        CopyColor4(col, fg);
        col[3] = Clamp01(col[3] * Clamp01(aw.alpha));
        DrawStyledText(host, w, vp, draw_x, draw_y, align, aw.text, col);
    }
}

// ============================================================================
// 6. HUD_W_POINTED_PLAYER
// ============================================================================
void DrawPointedPlayerWidget(const hud_host_t *host, hud_widget_t *w,
                             const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_pointed_player == 0 ||
        telem->scoreboard_shown ||
        !telem->pointed_active ||
        telem->pointed_name[0] == '\0') {
        return;
    }

    const float fade = Clamp01(telem->pointed_alpha);
    if (fade <= 0.0f) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    fg[3] = Clamp01(fg[3] * fade);
    bg[3] = Clamp01(bg[3] * fade);

    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    float name_col[4];
    if (telem->pointed_team == HUD_TEAM_ALPHA || telem->pointed_team == HUD_TEAM_BETA) {
        GetTeamColor(telem, telem->pointed_team, fg[3], name_col);
    } else {
        CopyColor4(name_col, fg);
    }

    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
    const int font_h = (std::max)(8, MeasureFontHeight(host, w, vp, font));
    const int name_x = AnchorXForTextAlign(inner, w->style.text_align);
    const int name_align = AlignTopForTextAlign(w->style.text_align);
    DrawStyledTextWidth(host, w, vp, name_x, inner.y, name_align,
                        telem->pointed_name, static_cast<std::size_t>(inner.w), name_col);

    if (telem->pointed_is_teammate &&
        telem->pointed_health > 0 &&
        (w->style.show_bar || w->style.bar_mode != HUD_BAR_NONE)) {
        const int sep = (std::max)(1, HudSafeRoundInt(1.0f * vp->unit_px));
        const int bars_y = inner.y + font_h + sep;
        const int rem_h = inner.y + inner.h - bars_y;
        if (rem_h >= 2) {
            const int bar_h = (telem->pointed_armor > 0)
                ? (std::max)(1, (rem_h - sep) / 2)
                : (std::min)(rem_h, (std::max)(2, HudSafeRoundInt(3.0f * vp->unit_px)));

            const float bar_bg[4] = { 0.0f, 0.0f, 0.0f, 0.4f * fg[3] };
            float hp_col[4];
            if (telem->pointed_health <= 33) {
                hp_col[0] = 1.0f; hp_col[1] = 0.0f; hp_col[2] = 0.0f; hp_col[3] = fg[3];
            } else if (telem->pointed_health <= 66) {
                hp_col[0] = 1.0f; hp_col[1] = 1.0f; hp_col[2] = 0.0f; hp_col[3] = fg[3];
            } else {
                hp_col[0] = 0.0f; hp_col[1] = 1.0f; hp_col[2] = 0.0f; hp_col[3] = fg[3];
            }
            const float over_col[4] = { 1.0f, 0.0f, 1.0f, fg[3] };

            const bool p_seg = (w->style.bar_mode == HUD_BAR_SEGMENTED);
            const int p_segs = ResolveInfoBarSegments(w);
            const int p_gap  = ResolveInfoBarSegmentGapPx(w, vp);
            HudDrawProgressBar(host, inner.x, bars_y, inner.w, bar_h,
                               static_cast<float>(telem->pointed_health), 100.0f,
                               bar_bg, hp_col, over_col, false, p_seg, p_segs, p_gap);

            if (telem->pointed_armor > 0) {
                const int ap_y = bars_y + bar_h + sep;
                if (ap_y + bar_h <= inner.y + inner.h) {
                    const float ap_col[4] = { 0.85f, 0.85f, 0.85f, fg[3] };
                    HudDrawProgressBar(host, inner.x, ap_y, inner.w, bar_h,
                                       static_cast<float>(telem->pointed_armor), 150.0f,
                                       bar_bg, ap_col, nullptr, false, p_seg, p_segs, p_gap);
                }
            }
        }
    }
}

// ============================================================================
// 7. HUD_W_TEAM_INFO
// ============================================================================
void DrawTeamInfoWidget(const hud_host_t *host, hud_widget_t *w,
                        const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_team_locations == 0 ||
        !telem->team_based ||
        telem->individual_gametype ||
        telem->team <= HUD_TEAM_PLAYERS ||
        (telem->layouts_flags & HUD_LAYOUT_TEAMTAB) == 0 ||
        telem->scoreboard_shown ||
        telem->num_team_info <= 0) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
    const float font_hu = (w->style.font_size > 0.0f) ? w->style.font_size : 8.0f;
    int item_px = 1;
    int gap_px = 0;
    HudQuantizeListItem(vp, font_hu, w->style.item_spacing, &item_px, &gap_px);
    const int font_h = MeasureFontHeight(host, w, vp, font);
    const int row_h = (std::max)(item_px, font_h);
    const int row_step = (std::max)(1, row_h + gap_px);
    const int max_rows = inner.h / row_step;
    if (max_rows <= 0) {
        return;
    }

    const int count = (std::min)(telem->num_team_info, HUD_MAX_TEAM_INFO);
    const int icon_pad = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));

    int active_rows = 0;
    for (int i = 0; i < count && active_rows < max_rows; ++i) {
        if (telem->team_info[i].active) {
            ++active_rows;
        }
    }
    if (active_rows <= 0) {
        return;
    }

    const int total_h = active_rows * row_h + (active_rows > 1 ? (active_rows - 1) * gap_px : 0);
    int base_y = inner.y;
    if (w->pivot_v == HUD_ANCHOR_BOTTOM) {
        base_y = inner.y + inner.h - total_h;
    } else if (w->pivot_v == HUD_ANCHOR_MIDDLE) {
        base_y = inner.y + (inner.h - total_h) / 2;
    }

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    int row = 0;
    for (int i = 0; i < count && row < max_rows; ++i) {
        const hud_team_member_info_t &m = telem->team_info[i];
        if (!m.active) {
            continue;
        }
        const int ry = base_y + row * row_step;
        ++row;

        char line[192];
        const char *hp_color = (m.health < 25) ? "^1" : "^7";
        if (m.location[0] != '\0') {
            std::snprintf(line, sizeof(line), "%s^7 %s^7 (%s%d^7/%d)",
                          m.name, m.location, hp_color, m.health, m.armor);
        } else {
            std::snprintf(line, sizeof(line), "%s^7 (%s%d^7/%d)",
                          m.name, hp_color, m.health, m.armor);
        }

        const bool has_icon = (m.vsay_icon[0] != '\0');
        shader_s *vsh = has_icon ? RegisterPicCached(host, m.vsay_icon) : nullptr;

        int text_x = inner.x;
        int text_w = inner.w;
        if (w->style.text_align == 2) {
            if (vsh) {
                HudDrawIcon(host, inner.x + inner.w - row_h, ry, row_h, row_h, vsh, fg);
                text_w = (std::max)(0, inner.w - row_h - icon_pad);
            }
            text_x = inner.x + text_w;
        } else if (w->style.text_align == 1) {
            if (vsh) {
                HudDrawIcon(host, inner.x, ry, row_h, row_h, vsh, fg);
                text_w = (std::max)(0, inner.w - row_h - icon_pad);
                text_x = inner.x + row_h + icon_pad + text_w / 2;
            } else {
                text_x = inner.x + inner.w / 2;
            }
        } else {
            if (vsh) {
                HudDrawIcon(host, inner.x, ry, row_h, row_h, vsh, fg);
                text_x = inner.x + row_h + icon_pad;
                text_w = (std::max)(0, inner.w - row_h - icon_pad);
            }
        }

        if (text_w > 0) {
            DrawStyledTextWidth(host, w, vp, text_x, ry + row_h / 2,
                                AlignMiddleForTextAlign(w->style.text_align),
                                line, static_cast<std::size_t>(text_w), fg);
        }
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 8. HUD_W_TEAM_STATUS
// ============================================================================
bool ParseSingleDigitCount(const char *s, int *out_count)
{
    if (!s || s[0] < '1' || s[0] > '9' || s[1] != '\0') {
        return false;
    }
    *out_count = s[0] - '0';
    return true;
}

void DrawTeamStatusSlot(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp,
                        const hud_telemetry_t *telem,
                        const hud_inner_rect_t &slot, int team, int own_team,
                        const char *image_path, int progress, const char *message,
                        const float fg[4])
{
    if (slot.w <= 0 || slot.h <= 0) {
        return;
    }

    const int gap = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));
    int cur_x = slot.x;
    int cur_w = slot.w;

    if (image_path && image_path[0] != '\0' && w->style.show_icon) {
        shader_s *sh = RegisterPicCached(host, image_path);
        const int icon_px = (std::min)(slot.h, (std::min)(cur_w, (std::max)(8, slot.h)));
        if (sh && icon_px > 0) {
            float icol[4];
            GetTeamColor(telem, team, fg[3], icol);
            HudDrawIcon(host, cur_x, slot.y + (slot.h - icon_px) / 2, icon_px, icon_px, sh, icol);
            cur_x += icon_px + gap;
            cur_w = (std::max)(0, cur_w - (icon_px + gap));
        }
    }

    const bool has_msg = (message != nullptr && message[0] != '\0');
    int msg_y = slot.y;
    int msg_h = slot.h;

    if (progress != 0 && cur_w > 0) {
        const float prog_f = static_cast<float>(progress);
        const float abs_prog = ClampFloat(prog_f < 0.0f ? -prog_f : prog_f, 0.0f, 100.0f);
        float pcol[4];
        if (progress < 0) {
            const int enemy_team = (team == HUD_TEAM_ALPHA) ? HUD_TEAM_BETA
                                 : ((team == HUD_TEAM_BETA) ? HUD_TEAM_ALPHA : 0);
            if (enemy_team != 0) {
                GetTeamColor(telem, enemy_team, fg[3], pcol);
            } else {
                pcol[0] = 1.0f; pcol[1] = 0.2f; pcol[2] = 0.2f; pcol[3] = fg[3];
            }
        } else {
            if (team == HUD_TEAM_ALPHA || team == HUD_TEAM_BETA) {
                GetTeamColor(telem, team, fg[3], pcol);
            } else if (own_team == HUD_TEAM_ALPHA || own_team == HUD_TEAM_BETA) {
                GetTeamColor(telem, own_team, fg[3], pcol);
            } else {
                pcol[0] = 0.2f; pcol[1] = 1.0f; pcol[2] = 0.2f; pcol[3] = fg[3];
            }
        }
        const float pbg[4] = { pcol[0], pcol[1], pcol[2], 0.25f * fg[3] };
        const int bar_h = has_msg ? (std::max)(3, slot.h / 2) : slot.h;
        const int bar_y = has_msg ? slot.y : (slot.y + (slot.h - bar_h) / 2);
        const bool obj_seg = (w->style.bar_mode == HUD_BAR_SEGMENTED);
        HudDrawProgressBar(host, cur_x, bar_y, cur_w, bar_h, abs_prog, 100.0f,
                           pbg, pcol, nullptr, false, obj_seg,
                           ResolveInfoBarSegments(w), ResolveInfoBarSegmentGapPx(w, vp));

        char pbuf[16];
        std::snprintf(pbuf, sizeof(pbuf), "%d%%", HudSafeRoundInt(abs_prog));
        DrawStyledText(host, w, vp, cur_x + cur_w / 2, bar_y + bar_h / 2, HUD_ALIGN_CENTER_MIDDLE, pbuf, fg);
        if (!has_msg) {
            return;
        }
        msg_y = slot.y + bar_h;
        msg_h = (std::max)(0, slot.h - bar_h);
    }

    if (has_msg && cur_w > 0 && msg_h > 0) {
        float mcol[4];
        if (team == HUD_TEAM_ALPHA || team == HUD_TEAM_BETA) {
            GetTeamColor(telem, team, fg[3], mcol);
        } else {
            CopyColor4(mcol, fg);
        }

        int alive_count = 0;
        if (ParseSingleDigitCount(message, &alive_count)) {
            if (StrCaseEq(w->style.font_family, "Silhouette")) {
                char sil[16];
                for (int i = 0; i < alive_count && i < 15; ++i) {
                    sil[i] = '?';
                }
                sil[(alive_count < 15) ? alive_count : 15] = '\0';
                DrawStyledText(host, w, vp, cur_x + cur_w / 2, msg_y + msg_h / 2,
                               HUD_ALIGN_CENTER_MIDDLE, sil, mcol, true);
            } else {
                const int pip_s = (std::max)(3, (std::min)(msg_h / 2, (cur_w - gap * (alive_count - 1)) / (std::max)(1, alive_count)));
                const int pip_step = pip_s + gap;
                const int total_w = alive_count * pip_s + (alive_count - 1) * gap;
                int px = cur_x + (cur_w - total_w) / 2;
                const int py = msg_y + (msg_h - pip_s) / 2;
                for (int i = 0; i < alive_count; ++i) {
                    HudDrawRect(host, px + i * pip_step, py, pip_s, pip_s, mcol);
                }
            }
        } else {
            DrawStyledTextWidth(host, w, vp, cur_x + cur_w / 2, msg_y + msg_h / 2,
                                HUD_ALIGN_CENTER_MIDDLE, message, static_cast<std::size_t>(cur_w), mcol);
        }
    }
}

void DrawTeamStatusWidget(const hud_host_t *host, hud_widget_t *w,
                          const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    const bool has_any =
        telem->progress_self != 0 || telem->progress_other != 0 ||
        telem->progress_alpha != 0 || telem->progress_beta != 0 ||
        telem->image_self[0] != '\0' || telem->image_other[0] != '\0' ||
        telem->image_alpha[0] != '\0' || telem->image_beta[0] != '\0' ||
        telem->message_self[0] != '\0' || telem->message_other[0] != '\0' ||
        telem->message_alpha[0] != '\0' || telem->message_beta[0] != '\0';

    if (!has_any) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const int mode = w->param_int[0];
    const int own_team = telem->team;
    const int enemy_team = (own_team == HUD_TEAM_ALPHA) ? HUD_TEAM_BETA
                         : ((own_team == HUD_TEAM_BETA) ? HUD_TEAM_ALPHA : HUD_TEAM_BETA);

    const char *left_img = (telem->image_self[0] != '\0') ? telem->image_self : telem->image_alpha;
    const int left_prog = (telem->progress_self != 0) ? telem->progress_self : telem->progress_alpha;
    const int left_team = (telem->image_self[0] != '\0' || telem->progress_self != 0)
        ? ((own_team >= HUD_TEAM_ALPHA) ? own_team : HUD_TEAM_ALPHA)
        : HUD_TEAM_ALPHA;

    const char *right_img = (telem->image_other[0] != '\0') ? telem->image_other : telem->image_beta;
    const int right_prog = (telem->progress_other != 0) ? telem->progress_other : telem->progress_beta;
    const int right_team = (telem->image_other[0] != '\0' || telem->progress_other != 0)
        ? enemy_team
        : HUD_TEAM_BETA;

    if (mode == 1) {
        const char *msg = (telem->message_self[0] != '\0') ? telem->message_self : telem->message_alpha;
        DrawTeamStatusSlot(host, w, vp, telem, inner, left_team, own_team, left_img, left_prog, msg, fg);
        return;
    }

    if (mode == 2) {
        const char *msg = (telem->message_other[0] != '\0') ? telem->message_other : telem->message_beta;
        DrawTeamStatusSlot(host, w, vp, telem, inner, right_team, own_team, right_img, right_prog, msg, fg);
        return;
    }

    if (mode == 3) {
        const char *center_msg = (telem->message_self[0] != '\0') ? telem->message_self : telem->message_other;
        if (center_msg[0] != '\0') {
            DrawStyledTextWidth(host, w, vp, inner.x + inner.w / 2, inner.y + inner.h / 2,
                                HUD_ALIGN_CENTER_MIDDLE, center_msg, static_cast<std::size_t>(inner.w), fg);
        } else {
            const int half_w = inner.w / 2;
            hud_inner_rect_t ls = { inner.x, inner.y, half_w, inner.h };
            hud_inner_rect_t rs = { inner.x + half_w, inner.y, inner.w - half_w, inner.h };
            DrawTeamStatusSlot(host, w, vp, telem, ls, HUD_TEAM_ALPHA, own_team, nullptr, 0, telem->message_alpha, fg);
            DrawTeamStatusSlot(host, w, vp, telem, rs, HUD_TEAM_BETA, own_team, nullptr, 0, telem->message_beta, fg);
        }
        return;
    }

    // Default combined layout (mode == 0)
    const bool has_center_msg = (telem->message_self[0] != '\0' || telem->message_other[0] != '\0');
    const int top_h = has_center_msg ? (inner.h * 2 / 3) : inner.h;
    const int gap = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));
    const int slot_w = (std::max)(1, (inner.w - gap) / 2);

    hud_inner_rect_t left_slot = { inner.x, inner.y, slot_w, top_h };
    hud_inner_rect_t right_slot = { inner.x + inner.w - slot_w, inner.y, slot_w, top_h };

    DrawTeamStatusSlot(host, w, vp, telem, left_slot, left_team, own_team,
                       left_img, left_prog, telem->message_alpha, fg);
    DrawTeamStatusSlot(host, w, vp, telem, right_slot, right_team, own_team,
                       right_img, right_prog, telem->message_beta, fg);

    if (has_center_msg) {
        const char *cmsg = (telem->message_self[0] != '\0') ? telem->message_self : telem->message_other;
        const int cy = inner.y + top_h + (inner.h - top_h) / 2;
        DrawStyledTextWidth(host, w, vp, inner.x + inner.w / 2, cy,
                            HUD_ALIGN_CENTER_MIDDLE, cmsg, static_cast<std::size_t>(inner.w), fg);
    }
}

// ============================================================================
// 9. HUD_W_SPEED
// ============================================================================
void DrawSpeedWidget(const hud_host_t *host, hud_widget_t *w,
                     const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_speed <= 0 || telem->health == HUD_STAT_NOTSET) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const float max_spd = (w->param_float[0] > 0.0f) ? w->param_float[0] : 1000.0f;
    if (w->style.show_bar && w->style.bar_mode != HUD_BAR_NONE) {
        const bool vertical = (w->style.bar_mode == HUD_BAR_VERTICAL);
        const bool segmented = (w->style.bar_mode == HUD_BAR_SEGMENTED);
        const float bar_bg[4] = { bg[0], bg[1], bg[2], (bg[3] > 0.0f) ? Clamp01(bg[3] * 0.65f) : 0.35f };
        float fill_col[4];
        CopyColor4(fill_col, fg);
        if (w->style.show_value && !vertical) {
            fill_col[3] = Clamp01(fill_col[3] * 0.45f);
        }
        const float *over_col = (w->style.accent_color[3] > 0.0f) ? w->style.accent_color : nullptr;
        HudDrawProgressBar(host, inner.x, inner.y, inner.w, inner.h,
                           static_cast<float>(telem->speed), max_spd,
                           bar_bg, fill_col, over_col, vertical, segmented,
                           ResolveInfoBarSegments(w), ResolveInfoBarSegmentGapPx(w, vp));
    }

    if (!w->style.show_value) {
        return;
    }

    if (w->style.numeric_sprites) {
        const int align = AlignMiddleForTextAlign(w->style.text_align);
        DrawSbNums(host, w, vp, inner.x, inner.y, inner.w, inner.h, align, telem->speed, fg);
    } else {
        char buf[32];
        if (w->style.show_label) {
            std::snprintf(buf, sizeof(buf), "%d ups", telem->speed);
        } else {
            std::snprintf(buf, sizeof(buf), "%d", telem->speed);
        }
        const int align = AlignMiddleForTextAlign(w->style.text_align);
        const int tx = AnchorXForTextAlign(inner, w->style.text_align);
        const bool special_font = StrCaseEq(w->style.font_family, "Virtue");
        DrawStyledText(host, w, vp, tx, inner.y + inner.h / 2, align, buf, fg, special_font);
    }
}

// ============================================================================
// 10. HUD_W_STRAFE
// ============================================================================
void DrawStrafeWidget(const hud_host_t *host, hud_widget_t *w,
                      const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_strafe == 0 ||
        (!telem->race && !telem->warmup) ||
        telem->pmove_type != HUD_PM_NORMAL) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w < 2 || inner.h < 2) {
        return;
    }

    const int cx = inner.x + inner.w / 2;
    const int cy = inner.y + inner.h / 2;

    // Accel indicator color matching strafe.hud
    float accel_col[4] = { 1.0f, 1.0f, 1.0f, 0.5f * fg[3] };
    if (std::isfinite(telem->accel)) {
        if (telem->accel > 0.8f) {
            accel_col[0] = 0.0f; accel_col[1] = 1.0f; accel_col[2] = 0.0f; accel_col[3] = 0.6f * fg[3];
        } else if (telem->accel < -5000.0f) {
            accel_col[0] = 1.0f; accel_col[1] = 0.0f; accel_col[2] = 0.0f; accel_col[3] = 0.6f * fg[3];
        }
    }

    if (w->param_int[0] == 1) {
        const int vcx = vp->vid_w / 2;
        const int vcy = vp->vid_h / 2;

        // Optimal strafing angle chevrons above crosshair
        if (std::isfinite(telem->strafe_opt_angle) && telem->strafe_opt_angle > 0.0f) {
            const float clamped_opt = ClampFloat(telem->strafe_opt_angle, 0.0f, 45.0f);
            const float diff_safe = std::isfinite(telem->strafe_diff_angle) ? telem->strafe_diff_angle : 0.0f;
            const float deg_to_px = (3.0f / 800.0f) * static_cast<float>(vp->vid_w);
            const int arrow_w = (std::max)(2, HudSafeRoundInt(
                ClampFloat(45.0f - clamped_opt, 4.0f, 45.0f) * deg_to_px));
            const int arrow_h = (std::max)(2, HudSafeRoundInt(6.0f * vp->unit_px));
            const int arrow_y = vcy - HudSafeRoundInt(9.6f * vp->unit_px) - arrow_h;
            const int right_x = HudSafeRoundInt(static_cast<float>(vcx) + (diff_safe + clamped_opt) * deg_to_px);
            const int left_x = HudSafeRoundInt(static_cast<float>(vcx) + (diff_safe - clamped_opt) * deg_to_px) - arrow_w;

            shader_s *strafe_sh = RegisterPicCached(host, "gfx/hud/strafe");
            if (strafe_sh) {
                HudDrawSubIcon(host, right_x, arrow_y, arrow_w, arrow_h, 1.0f, 0.0f, 0.0f, 1.0f, strafe_sh, accel_col);
                HudDrawIcon(host, left_x, arrow_y, arrow_w, arrow_h, strafe_sh, accel_col);
            }
        }

        // Center reference tick above crosshair
        {
            const int tick_y_center = vcy - HudSafeRoundInt(12.6f * vp->unit_px);
            const int tick_h = (std::max)(6, HudSafeRoundInt(12.8f * vp->unit_px));
            const int black_w = (std::max)(2, HudSafeRoundInt(1.2f * vp->unit_px));
            const int white_w = (std::max)(1, HudSafeRoundInt(0.6f * vp->unit_px));
            const float black[4] = { 0.0f, 0.0f, 0.0f, fg[3] };
            const float white[4] = { 1.0f, 1.0f, 1.0f, fg[3] };
            HudDrawRect(host, vcx - black_w / 2, tick_y_center - tick_h / 2, black_w, tick_h, black);
            HudDrawRect(host, vcx - white_w / 2, tick_y_center - tick_h / 2, white_w, tick_h, white);
        }

        // Velocity direction bar at y = 10% from top spanning full screen width
        if (telem->speed != HUD_STAT_NOTSET && std::isfinite(telem->strafe_diff_angle)) {
            const float half_w = static_cast<float>(vp->vid_w) * 0.5f;
            const float diff = telem->strafe_diff_angle;
            float bar_col[4] = { 0.0f, 1.0f, 0.0f, fg[3] };
            float dx = 0.0f;

            if (-90.0f < diff && diff <= 90.0f) {
                bar_col[0] = 0.0f; bar_col[1] = 1.0f; bar_col[2] = 0.0f;
                dx = (diff / 90.0f) * half_w;
            } else if (diff > 90.0f) {
                bar_col[0] = 1.0f; bar_col[1] = 0.0f; bar_col[2] = 0.0f;
                dx = -(diff - 180.0f) / 90.0f * half_w;
            } else {
                bar_col[0] = 1.0f; bar_col[1] = 0.0f; bar_col[2] = 0.0f;
                dx = -(diff + 180.0f) / 90.0f * half_w;
            }

            const int bar_w = (std::max)(2, HudSafeRoundInt(2.4f * vp->unit_px));
            const int bar_h = (std::max)(4, HudSafeRoundInt(12.0f * vp->unit_px));
            const int max_bar_x = (std::max)(0, vp->vid_w - bar_w);
            int bar_x = HudSafeRoundInt(static_cast<float>(vcx) + dx - static_cast<float>(bar_w) * 0.5f);
            if (bar_x < 0) {
                bar_x = 0;
            } else if (bar_x > max_bar_x) {
                bar_x = max_bar_x;
            }
            const int bar_y = HudSafeRoundInt(0.10f * static_cast<float>(vp->vid_h));
            HudDrawRect(host, bar_x, bar_y, bar_w, bar_h, bar_col);
        }
        return;
    }

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);

    // Optimal strafing angle chevrons
    if (std::isfinite(telem->strafe_opt_angle) && telem->strafe_opt_angle > 0.0f) {
        const float half_w = static_cast<float>(inner.w) * 0.5f;
        const float clamped_opt = ClampFloat(telem->strafe_opt_angle, 0.0f, 45.0f);
        const float diff_safe = std::isfinite(telem->strafe_diff_angle) ? telem->strafe_diff_angle : 0.0f;
        const float clamped_diff = ClampFloat(diff_safe, -90.0f, 90.0f);
        const float diff_cx = static_cast<float>(cx) + (clamped_diff / 90.0f) * half_w;
        const float opt_off = (clamped_opt / 90.0f) * half_w;

        const int arrow_w = (std::min)(inner.w, (std::max)(1, HudSafeRoundInt(
            ClampFloat((45.0f - clamped_opt) / 45.0f, 0.15f, 1.0f) * (half_w * 0.45f))));
        const int arrow_h = (std::min)(inner.h, (std::max)(1, (std::min)(inner.h / 2, HudSafeRoundInt(6.0f * vp->unit_px))));
        const int arrow_y = (std::max)(inner.y, (std::min)(inner.y + inner.h - arrow_h, cy - arrow_h));

        const int right_x = HudSafeRoundInt(
            ClampFloat(diff_cx + opt_off, static_cast<float>(inner.x),
                       static_cast<float>((std::max)(inner.x, inner.x + inner.w - arrow_w))));
        const int left_x = HudSafeRoundInt(
            ClampFloat(diff_cx - opt_off - static_cast<float>(arrow_w),
                       static_cast<float>(inner.x),
                       static_cast<float>((std::max)(inner.x, inner.x + inner.w - arrow_w))));

        shader_s *strafe_sh = RegisterPicCached(host, "gfx/hud/strafe");
        if (strafe_sh) {
            HudDrawSubIcon(host, right_x, arrow_y, arrow_w, arrow_h, 1.0f, 0.0f, 0.0f, 1.0f, strafe_sh, accel_col);
            HudDrawIcon(host, left_x, arrow_y, arrow_w, arrow_h, strafe_sh, accel_col);
        } else {
            const float thick = (std::max)(1.0f, 1.0f * vp->unit_px);
            HudDrawLine(host, static_cast<float>(left_x + arrow_w), static_cast<float>(arrow_y),
                        static_cast<float>(left_x), static_cast<float>(arrow_y + arrow_h / 2), thick, accel_col);
            HudDrawLine(host, static_cast<float>(left_x), static_cast<float>(arrow_y + arrow_h / 2),
                        static_cast<float>(left_x + arrow_w), static_cast<float>(arrow_y + arrow_h), thick, accel_col);
            HudDrawLine(host, static_cast<float>(right_x), static_cast<float>(arrow_y),
                        static_cast<float>(right_x + arrow_w), static_cast<float>(arrow_y + arrow_h / 2), thick, accel_col);
            HudDrawLine(host, static_cast<float>(right_x + arrow_w), static_cast<float>(arrow_y + arrow_h / 2),
                        static_cast<float>(right_x), static_cast<float>(arrow_y + arrow_h), thick, accel_col);
        }
    }

    // Center reference tick (2px black + 1px white vertical line)
    {
        const int tick_h = (std::min)(inner.h, (std::max)(1, HudSafeRoundInt(8.0f * vp->unit_px)));
        const int tick_y = (std::max)(inner.y, (std::min)(inner.y + inner.h - tick_h, cy - tick_h / 2));
        const int black_w = (std::min)(2, inner.w);
        const int black_x = (std::max)(inner.x, (std::min)(inner.x + inner.w - black_w, cx - 1));
        const int white_x = (std::max)(inner.x, (std::min)(inner.x + inner.w - 1, cx));
        const float black[4] = { 0.0f, 0.0f, 0.0f, fg[3] };
        const float white[4] = { 1.0f, 1.0f, 1.0f, fg[3] };
        HudDrawRect(host, black_x, tick_y, black_w, tick_h, black);
        HudDrawRect(host, white_x, tick_y, 1, tick_h, white);
    }

    // Velocity direction bar matching assets/data0_21/huds/inc/strafe.hud:60-75
    if (telem->speed != HUD_STAT_NOTSET && std::isfinite(telem->strafe_diff_angle)) {
        const float half_w = static_cast<float>(inner.w) * 0.5f;
        const float diff = telem->strafe_diff_angle;
        float bar_col[4] = { 0.0f, 1.0f, 0.0f, fg[3] };
        float dx = 0.0f;

        if (-90.0f < diff && diff <= 90.0f) {
            bar_col[0] = 0.0f; bar_col[1] = 1.0f; bar_col[2] = 0.0f;
            dx = (diff / 90.0f) * half_w;
        } else if (diff > 90.0f) {
            bar_col[0] = 1.0f; bar_col[1] = 0.0f; bar_col[2] = 0.0f;
            dx = -(diff - 180.0f) / 90.0f * half_w;
        } else {
            bar_col[0] = 1.0f; bar_col[1] = 0.0f; bar_col[2] = 0.0f;
            dx = -(diff + 180.0f) / 90.0f * half_w;
        }

        const int bar_w = (std::min)(inner.w, (std::max)(2, HudSafeRoundInt(1.5f * vp->unit_px)));
        const int bar_h = (std::min)(inner.h, (std::max)(1, HudSafeRoundInt(10.0f * vp->unit_px)));
        const int max_bar_x = (std::max)(inner.x, inner.x + inner.w - bar_w);
        int bar_x = HudSafeRoundInt(static_cast<float>(cx) + dx - static_cast<float>(bar_w) * 0.5f);
        if (bar_x < inner.x) {
            bar_x = inner.x;
        } else if (bar_x > max_bar_x) {
            bar_x = max_bar_x;
        }
        const int bar_y = (std::max)(inner.y, (std::min)(inner.y + inner.h - bar_h, cy + 1));
        HudDrawRect(host, bar_x, bar_y, bar_w, bar_h, bar_col);
    }

    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 11. HUD_W_KEYSTATE
// ============================================================================
void DrawKeystateWidget(const hud_host_t *host, hud_widget_t *w,
                        const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    const bool gated_on = (telem->show_pressed_keys != 0 ||
                           telem->demo_tutorial ||
                           (telem->tutorial && telem->has_keyboard)) &&
                          !telem->scoreboard_shown;
    if (!gated_on) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w < 3 || inner.h < 4) {
        return;
    }

    const float icon_hu = (w->style.icon_size > 0.0f) ? w->style.icon_size : 18.0f;
    int tile_px = 1;
    int gap_px = 0;
    HudQuantizeListItem(vp, icon_hu, w->style.item_spacing, &tile_px, &gap_px);
    if (gap_px < 0) {
        gap_px = 0;
    }

    // Clamp tile size (and drop gap if needed) so 3 cols x 4 rows fit inside inner rect
    int max_tile_w = (inner.w - 2 * gap_px) / 3;
    int max_tile_h = (inner.h - 3 * gap_px) / 4;
    if (max_tile_w < 1 || max_tile_h < 1) {
        gap_px = 0;
        max_tile_w = inner.w / 3;
        max_tile_h = inner.h / 4;
    }
    tile_px = (std::max)(1, (std::min)(tile_px, (std::min)(max_tile_w, max_tile_h)));

    const int step = tile_px + gap_px;
    const int grid_w = 3 * tile_px + 2 * gap_px;
    const int grid_h = 4 * tile_px + 3 * gap_px;
    const int base_x = inner.x + (inner.w - grid_w) / 2;
    const int base_y = inner.y + (inner.h - grid_h) / 2;

    struct key_cell_t {
        hud_keyicon_t key;
        int col;
        int row;
        const char *shader_path;
    };

    static const key_cell_t kCells[HUD_KEY_COUNT] = {
        { HUD_KEY_JUMP,     1, 0, "gfx/hud/keys/act_jump" },
        { HUD_KEY_FIRE,     0, 1, "gfx/hud/keys/act_fire" },
        { HUD_KEY_FORWARD,  1, 1, "gfx/hud/keys/key_forward" },
        { HUD_KEY_SPECIAL,  2, 1, "gfx/hud/keys/act_special" },
        { HUD_KEY_LEFT,     0, 2, "gfx/hud/keys/key_left" },
        { HUD_KEY_BACKWARD, 1, 2, "gfx/hud/keys/key_back" },
        { HUD_KEY_RIGHT,    2, 2, "gfx/hud/keys/key_right" },
        { HUD_KEY_CROUCH,   1, 3, "gfx/hud/keys/act_crouch" },
    };

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    for (int i = 0; i < HUD_KEY_COUNT; ++i) {
        const key_cell_t &c = kCells[i];
        const bool pressed = (telem->pressed_keys & (1u << c.key)) != 0;
        float kcol[4] = { fg[0], fg[1], fg[2], Clamp01(fg[3] * (pressed ? 1.0f : 0.35f)) };
        const int kx = base_x + c.col * step;
        const int ky = base_y + c.row * step;
        shader_s *sh = RegisterPicCached(host, c.shader_path);
        if (sh) {
            HudDrawIcon(host, kx, ky, tile_px, tile_px, sh, kcol);
        } else {
            HudDrawRect(host, kx, ky, tile_px, tile_px, kcol);
        }
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 12. HUD_W_RACE_TIMERS
// ============================================================================
void DrawRaceTimersWidget(const hud_host_t *host, hud_widget_t *w,
                          const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    const bool has_any = telem->race ||
                         telem->race_time_self != HUD_STAT_NOTSET ||
                         telem->race_time_best != HUD_STAT_NOTSET ||
                         telem->race_time_record != HUD_STAT_NOTSET ||
                         telem->race_time_alpha != HUD_STAT_NOTSET ||
                         telem->race_time_beta != HUD_STAT_NOTSET;
    if (!has_any) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    struct timer_item_t {
        const char *label;
        int tenths;
        float color[4];
    };

    timer_item_t items[5];
    int count = 0;

    if (telem->race_time_self != HUD_STAT_NOTSET) {
        items[count].label = "Time";
        items[count].tenths = telem->race_time_self;
        CopyColor4(items[count].color, fg);
        ++count;
    }
    if (telem->race_time_best != HUD_STAT_NOTSET) {
        items[count].label = "Best";
        items[count].tenths = telem->race_time_best;
        CopyColor4(items[count].color, (w->style.accent_color[3] > 0.0f) ? w->style.accent_color : fg);
        ++count;
    }
    if (telem->race_time_record != HUD_STAT_NOTSET) {
        items[count].label = "Srv Best";
        items[count].tenths = telem->race_time_record;
        CopyColor4(items[count].color, fg);
        ++count;
    }
    if (telem->race_time_alpha != HUD_STAT_NOTSET) {
        items[count].label = "Alpha";
        items[count].tenths = telem->race_time_alpha;
        GetTeamColor(telem, HUD_TEAM_ALPHA, fg[3], items[count].color);
        ++count;
    }
    if (telem->race_time_beta != HUD_STAT_NOTSET) {
        items[count].label = "Beta";
        items[count].tenths = telem->race_time_beta;
        GetTeamColor(telem, HUD_TEAM_BETA, fg[3], items[count].color);
        ++count;
    }

    if (count == 0) {
        return;
    }

    const int gap = (std::max)(2, HudSafeRoundInt(w->style.item_spacing * vp->unit_px));
    const bool vertical = (w->style.layout_dir != 0);

    if (vertical) {
        const int row_h = (std::max)(1, (inner.h - gap * (count - 1)) / count);
        for (int i = 0; i < count; ++i) {
            char tbuf[24], full[48];
            FormatRaceTenths(items[i].tenths, tbuf, sizeof(tbuf));
            std::snprintf(full, sizeof(full), "%s: %s", items[i].label, tbuf);
            const int ry = inner.y + i * (row_h + gap);
            DrawStyledTextWidth(host, w, vp, AnchorXForTextAlign(inner, w->style.text_align),
                                ry + row_h / 2, AlignMiddleForTextAlign(w->style.text_align),
                                full, static_cast<std::size_t>(inner.w), items[i].color);
        }
    } else {
        const int col_w = (std::max)(1, (inner.w - gap * (count - 1)) / count);
        for (int i = 0; i < count; ++i) {
            char tbuf[24], full[48];
            FormatRaceTenths(items[i].tenths, tbuf, sizeof(tbuf));
            std::snprintf(full, sizeof(full), "%s: %s", items[i].label, tbuf);
            const int rx = inner.x + i * (col_w + gap);
            DrawStyledTextWidth(host, w, vp, rx + col_w / 2, inner.y + inner.h / 2,
                                HUD_ALIGN_CENTER_MIDDLE, full, static_cast<std::size_t>(col_w), items[i].color);
        }
    }
}

// ============================================================================
// 13. HUD_W_FPS
// ============================================================================
void DrawFpsWidget(const hud_host_t *host, hud_widget_t *w,
                   const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_fps == 0) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    if (w->style.numeric_sprites) {
        const int align = AlignMiddleForTextAlign(w->style.text_align);
        DrawSbNums(host, w, vp, inner.x, inner.y, inner.w, inner.h, align, telem->fps, fg);
    } else {
        char buf[32];
        if (w->style.show_label) {
            std::snprintf(buf, sizeof(buf), "%d FPS", telem->fps);
        } else {
            std::snprintf(buf, sizeof(buf), "%d", telem->fps);
        }
        const int align = AlignMiddleForTextAlign(w->style.text_align);
        const int tx = AnchorXForTextAlign(inner, w->style.text_align);
        const bool special_font = StrCaseEq(w->style.font_family, "Virtue");
        DrawStyledText(host, w, vp, tx, inner.y + inner.h / 2, align, buf, fg, special_font);
    }
}

// ============================================================================
// 14. HUD_W_NET_ICON
// ============================================================================
void DrawNetIconWidget(const hud_host_t *host, hud_widget_t *w,
                       const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->demo_playing || !telem->net_lagging) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    shader_s *sh = RegisterPicCached(host, "gfx/hud/net");
    if (sh) {
        HudDrawIcon(host, inner.x, inner.y, inner.w, inner.h, sh, fg);
    }
}

// ============================================================================
// 15. HUD_W_CHASING
// ============================================================================
void DrawChasingWidget(const hud_host_t *host, hud_widget_t *w,
                       const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!telem->is_chasing || telem->demo_tutorial || telem->chasing_name[0] == '\0') {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    int cur_x = inner.x;
    int cur_w = inner.w;
    const int gap = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));

    if (w->style.show_icon) {
        shader_s *cam_sh = RegisterPicCached(host, "gfx/hud/cam");
        if (cam_sh) {
            int icon_px = (w->style.icon_size > 0.0f)
                ? HudSafeRoundInt(w->style.icon_size * vp->unit_px)
                : inner.h;
            icon_px = (std::max)(1, (std::min)(icon_px, (std::min)(inner.h, cur_w)));
            const float *icol = (w->style.accent_color[3] > 0.0f) ? w->style.accent_color : fg;
            HudDrawIcon(host, cur_x, inner.y + (inner.h - icon_px) / 2, icon_px, icon_px, cam_sh, icol);
            cur_x += icon_px + gap;
            cur_w = (std::max)(0, cur_w - (icon_px + gap));
        }
    }

    if (cur_w > 0) {
        hud_inner_rect_t tr = { cur_x, inner.y, cur_w, inner.h };
        const int align = AlignMiddleForTextAlign(w->style.text_align);
        const int tx = AnchorXForTextAlign(tr, w->style.text_align);
        DrawStyledTextWidth(host, w, vp, tx, inner.y + inner.h / 2, align,
                            telem->chasing_name, static_cast<std::size_t>(cur_w), fg);
    }
}

// ============================================================================
// 16. HUD_W_HELP_MESSAGE
// ============================================================================
int DrawWrappedTextBlock(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp,
                         int x, int y, int max_w, int max_y, int line_h,
                         const char *text, const float color[4])
{
    if (!text || text[0] == '\0' || max_w <= 0 || line_h <= 0) {
        return 0;
    }

    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
    const int align = AlignTopForTextAlign(w->style.text_align);
    int lines_drawn = 0;

    const char *p = text;
    while (*p != '\0' && (y + lines_drawn * line_h) < max_y) {
        // Split at explicit newline or word boundary fitting within max_w
        const char *nl = std::strchr(p, '\n');
        const char *seg_end = nl ? nl : (p + std::strlen(p));

        char line[256];
        const std::size_t raw_len = static_cast<std::size_t>(seg_end - p);
        bool truncated = false;
        std::size_t seg_len = raw_len;
        if (seg_len >= sizeof(line)) {
            seg_len = sizeof(line) - 1;
            truncated = true;
        }
        std::memcpy(line, p, seg_len);
        line[seg_len] = '\0';

        // Wrap by StrWidth if available
        if (host->StrWidth && MeasureTextWidth(host, font, line) > max_w) {
            std::size_t best_end = seg_len;
            std::size_t cut = seg_len;
            while (cut > 1) {
                --cut;
                if (line[cut] == ' ' || line[cut] == '\t') {
                    line[cut] = '\0';
                    if (MeasureTextWidth(host, font, line) <= max_w) {
                        best_end = cut;
                        break;
                    }
                    line[cut] = ' ';
                }
            }
            if (best_end == seg_len) {
                // Hard wrap if single long token
                while (best_end > 1) {
                    --best_end;
                    line[best_end] = '\0';
                    if (MeasureTextWidth(host, font, line) <= max_w) {
                        break;
                    }
                }
            }
            line[best_end] = '\0';
            p += best_end;
            while (*p == ' ' || *p == '\t') {
                ++p;
            }
        } else {
            if (truncated) {
                p += seg_len;
            } else {
                p = (*seg_end == '\n') ? (seg_end + 1) : seg_end;
            }
        }

        DrawStyledTextWidth(host, w, vp, x, y + lines_drawn * line_h, align,
                            line, static_cast<std::size_t>(max_w), color);
        ++lines_drawn;
    }

    return lines_drawn;
}

void DrawHelpMessageWidget(const hud_host_t *host, hud_widget_t *w,
                           const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->scoreboard_shown ||
        telem->demo_playing ||
        (telem->chat_mode != 0 && telem->has_softkeyboard)) {
        return;
    }
    if (telem->help_message[0] == '\0' && telem->motd[0] == '\0') {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
    const int line_h = (std::max)(8, MeasureFontHeight(host, w, vp, font));
    const int target_x = AnchorXForTextAlign(inner, w->style.text_align);
    const int max_y = inner.y + inner.h;
    int cur_y = inner.y;

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    if (telem->help_message[0] != '\0') {
        int hx = target_x;
        if (telem->help_message_age_ms >= 0) {
            const float start_x = (w->style.text_align == 2) ? static_cast<float>(vp->vid_w) : 0.0f;
            const float t = static_cast<float>(telem->help_message_age_ms) * 0.001f;
            hx = HudSafeRoundInt(
                LinearOvershoot(start_x, static_cast<float>(target_x), 0.2f, 6.0f, 10.0f, t));
        }
        const int drawn = DrawWrappedTextBlock(host, w, vp, hx, cur_y, inner.w, max_y, line_h,
                                               telem->help_message, fg);
        cur_y += drawn * line_h;
    }

    if (telem->motd[0] != '\0' && cur_y + line_h <= max_y) {
        const int drawn_hdr = DrawWrappedTextBlock(host, w, vp, target_x, cur_y, inner.w, max_y, line_h,
                                                   "Message of the day:", fg);
        cur_y += drawn_hdr * line_h;
        if (cur_y + line_h <= max_y) {
            DrawWrappedTextBlock(host, w, vp, target_x, cur_y, inner.w, max_y, line_h,
                                 telem->motd, fg);
        }
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 17. HUD_W_DOWNLOAD
// ============================================================================
void DrawDownloadWidget(const hud_host_t *host, hud_widget_t *w,
                        const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!telem->download_active) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    const float pct = ClampFloat(telem->download_percent, 0.0f, 100.0f);
    const float bar_bg[4] = { bg[0], bg[1], bg[2], (bg[3] > 0.0f) ? bg[3] : 0.35f * fg[3] };
    const float *bar_fill = (w->style.accent_color[3] > 0.0f) ? w->style.accent_color : fg;
    const bool dl_seg = (w->style.bar_mode == HUD_BAR_SEGMENTED);
    HudDrawProgressBar(host, inner.x, inner.y, inner.w, inner.h, pct, 100.0f,
                       bar_bg, bar_fill, nullptr, false, dl_seg,
                       ResolveInfoBarSegments(w), ResolveInfoBarSegmentGapPx(w, vp));

    const int pad = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));
    const int label_max_w = ((inner.w - pad * 3) * 3) / 4;
    if (inner.w > pad * 2 && label_max_w > 0) {
        const char *label = (telem->download_name[0] != '\0') ? telem->download_name : "Download progress:";
        char pct_buf[16];
        std::snprintf(pct_buf, sizeof(pct_buf), "%d%%", HudSafeRoundInt(pct));

        const int cy = inner.y + inner.h / 2;
        DrawStyledTextWidth(host, w, vp, inner.x + pad, cy, HUD_ALIGN_LEFT_MIDDLE,
                            label, static_cast<std::size_t>(label_max_w), fg);
        DrawStyledTextWidth(host, w, vp, inner.x + inner.w - pad, cy, HUD_ALIGN_RIGHT_MIDDLE,
                            pct_buf, static_cast<std::size_t>(inner.w - pad * 2), fg);
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 18. HUD_W_MINIMAP
// ============================================================================
void DrawMinimapWidget(const hud_host_t *host, hud_widget_t *w,
                       const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->scoreboard_shown || telem->show_minimap == 0) {
        return;
    }

    if (host->DrawNativeWidget != nullptr) {
        (void)host->DrawNativeWidget(w, vp, host->user);
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    float box_bg[4] = { bg[0], bg[1], bg[2], (bg[3] > 0.0f) ? bg[3] : 0.35f * fg[3] };
    DrawWidgetChrome(host, w, vp, box_bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w < 4 || inner.h < 4) {
        return;
    }

    const int cx = inner.x + inner.w / 2;
    const int cy = inner.y + inner.h / 2;
    const float grid_col[4] = { fg[0], fg[1], fg[2], 0.25f * fg[3] };
    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    HudDrawLine(host, static_cast<float>(inner.x), static_cast<float>(cy),
                static_cast<float>(inner.x + inner.w), static_cast<float>(cy), 1.0f, grid_col);
    HudDrawLine(host, static_cast<float>(cx), static_cast<float>(inner.y),
                static_cast<float>(cx), static_cast<float>(inner.y + inner.h), 1.0f, grid_col);

    const int min_dim = (std::min)(inner.w, inner.h);
    const int dot = (std::min)(min_dim, (std::max)(1, min_dim / 16));
    const float alpha_col[4] = { 1.0f, 0.3f, 0.3f, fg[3] };
    const float beta_col[4]  = { 0.3f, 0.6f, 1.0f, fg[3] };
    const float item_col[4]  = { 1.0f, 0.85f, 0.2f, fg[3] };

    const int max_dx = inner.x + inner.w - dot;
    const int max_dy = inner.y + inner.h - dot;
    auto clamp_dx = [&](int px) -> int { return (std::max)(inner.x, (std::min)(max_dx, px)); };
    auto clamp_dy = [&](int py) -> int { return (std::max)(inner.y, (std::min)(max_dy, py)); };

    HudDrawRect(host, clamp_dx(inner.x + inner.w / 4), clamp_dy(inner.y + inner.h / 3), dot, dot, alpha_col);
    HudDrawRect(host, clamp_dx(inner.x + inner.w / 3), clamp_dy(inner.y + inner.h / 2), dot, dot, alpha_col);
    HudDrawRect(host, clamp_dx(inner.x + (inner.w * 2) / 3), clamp_dy(inner.y + inner.h / 4), dot, dot, beta_col);
    HudDrawRect(host, clamp_dx(inner.x + (inner.w * 3) / 4), clamp_dy(inner.y + (inner.h * 2) / 3), dot, dot, beta_col);
    HudDrawRect(host, clamp_dx(cx - dot / 2), clamp_dy(inner.y + inner.h / 5), dot, dot, item_col);
    HudDrawRect(host, clamp_dx(cx - dot / 2), clamp_dy(inner.y + (inner.h * 4) / 5), dot, dot, item_col);

    if (inner.w >= 16 && inner.h >= 10) {
        DrawStyledTextWidth(host, w, vp, cx, inner.y + inner.h - 2, HUD_ALIGN_CENTER_BOTTOM,
                            "MINIMAP", static_cast<std::size_t>(inner.w), fg);
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 19. HUD_W_DAMAGE_NUMBERS
// ============================================================================
void DrawDamageNumbersWidget(const hud_host_t *host, hud_widget_t *w,
                             const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_damage_numbers == 0) {
        return;
    }

    if (host->DrawNativeWidget != nullptr) {
        (void)host->DrawNativeWidget(w, vp, host->user);
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w < 4 || inner.h < 4) {
        return;
    }

    const float col1[4] = { 1.0f, 0.85f, 0.2f, fg[3] };
    const float col2[4] = { 1.0f, 0.35f, 0.2f, fg[3] };
    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    DrawStyledText(host, w, vp, inner.x + inner.w / 3, inner.y + inner.h / 3,
                   HUD_ALIGN_CENTER_MIDDLE, "-45", col1);
    DrawStyledText(host, w, vp, inner.x + (inner.w * 2) / 3, inner.y + (inner.h * 2) / 3,
                   HUD_ALIGN_CENTER_MIDDLE, "-100", col2);
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 20. HUD_W_TEAMMATES
// ============================================================================
void DrawTeammatesWidget(const hud_host_t *host, hud_widget_t *w,
                         const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!telem->team_based ||
        telem->individual_gametype ||
        telem->team < HUD_TEAM_ALPHA ||
        telem->scoreboard_shown ||
        telem->show_teammates == 0) {
        return;
    }

    if (host->DrawNativeWidget != nullptr) {
        (void)host->DrawNativeWidget(w, vp, host->user);
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w < 2 || inner.h < 2) {
        return;
    }

    float tcol[4];
    GetTeamColor(telem, telem->team, fg[3], tcol);
    const int min_dim = (std::min)(inner.w, inner.h);
    const int desired_px = (std::min)(min_dim / 4, HudSafeRoundInt(10.8f * vp->unit_px));
    const int icon_px = (std::min)(min_dim, (std::max)(1, desired_px));
    shader_s *sh = RegisterPicCached(host, "gfx/indicators/teammate_indicator");

    const int max_ix = inner.x + inner.w - icon_px;
    const int max_iy = inner.y + inner.h - icon_px;
    const int iy = (std::max)(inner.y, (std::min)(max_iy, inner.y + inner.h / 2 - icon_px / 2));
    const int pts[2][2] = {
        { (std::max)(inner.x, (std::min)(max_ix, inner.x + inner.w / 3 - icon_px / 2)), iy },
        { (std::max)(inner.x, (std::min)(max_ix, inner.x + (inner.w * 2) / 3 - icon_px / 2)), iy }
    };
    const bool scissored = HudPushScissor(host, inner.x, inner.y, inner.w, inner.h);
    for (int i = 0; i < 2; ++i) {
        if (sh) {
            HudDrawIcon(host, pts[i][0], pts[i][1], icon_px, icon_px, sh, tcol);
        } else {
            HudDrawRect(host, pts[i][0], pts[i][1], icon_px, icon_px, tcol);
        }
    }
    if (scissored) {
        HudPopScissor(host);
    }
}

// ============================================================================
// 21. HUD_W_CUSTOM_BOX
// ============================================================================
void DrawCustomBoxWidget(const hud_host_t *host, hud_widget_t *w,
                         const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    if (w->style.use_team_color && telem && telem->team_color[3] > 0.0f && bg[3] > 0.0f) {
        bg[0] = telem->team_color[0];
        bg[1] = telem->team_color[1];
        bg[2] = telem->team_color[2];
    }
    DrawWidgetChrome(host, w, vp, bg);

    if (w->style.show_label && w->param_str[0] != '\0') {
        const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
        if (inner.w > 0 && inner.h > 0) {
            const int align = AlignMiddleForTextAlign(w->style.text_align);
            const int tx = AnchorXForTextAlign(inner, w->style.text_align);
            DrawStyledTextWidth(host, w, vp, tx, inner.y + inner.h / 2, align,
                                w->param_str, static_cast<std::size_t>(inner.w), fg);
        }
    }
}

// ============================================================================
// 22. HUD_W_CUSTOM_BAR
// ============================================================================
void DrawCustomBarWidget(const hud_host_t *host, hud_widget_t *w,
                         const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const hud_rule_stat_t stat_id = static_cast<hud_rule_stat_t>(w->param_int[0]);
    float val = w->param_float[1];
    if (stat_id > HUD_STAT_NONE && stat_id < HUD_STAT_COUNT) {
        (void)EvalRuleStatValue(stat_id, telem, &val);
    }

    float max_val = 100.0f;
    if (w->param_float[0] > 0.0f) {
        max_val = w->param_float[0];
    } else if (stat_id == HUD_STAT_AMMO) {
        max_val = static_cast<float>(telem->ammo_max);
    }

    // HUD_BAR_NONE defaults to HUD_BAR_HORIZONTAL for HUD_W_CUSTOM_BAR
    const bool vertical = (w->style.bar_mode == HUD_BAR_VERTICAL);
    const bool segmented = (w->style.bar_mode == HUD_BAR_SEGMENTED);
    const float bar_bg[4] = { bg[0], bg[1], bg[2], (bg[3] > 0.0f) ? Clamp01(bg[3] * 0.65f) : 0.35f };
    const float *over_col = (w->style.accent_color[3] > 0.0f) ? w->style.accent_color : nullptr;

    HudDrawProgressBar(host, inner.x, inner.y, inner.w, inner.h,
                       val, max_val, bar_bg, fg, over_col, vertical, segmented,
                       ResolveInfoBarSegments(w), ResolveInfoBarSegmentGapPx(w, vp));

    if (w->style.show_value) {
        if (!std::isfinite(val)) {
            char vbuf[32];
            std::snprintf(vbuf, sizeof(vbuf), "0");
            const int align = AlignMiddleForTextAlign(w->style.text_align);
            const int tx = AnchorXForTextAlign(inner, w->style.text_align);
            DrawStyledText(host, w, vp, tx, inner.y + inner.h / 2, align, vbuf, fg);
        } else {
            const int iv = HudSafeRoundInt(val);
            if (iv != HUD_STAT_NOTSET) {
                char vbuf[32];
                std::snprintf(vbuf, sizeof(vbuf), "%d", iv);
                const int align = AlignMiddleForTextAlign(w->style.text_align);
                const int tx = AnchorXForTextAlign(inner, w->style.text_align);
                DrawStyledText(host, w, vp, tx, inner.y + inner.h / 2, align, vbuf, fg);
            }
        }
    }
}

// ============================================================================
// 23. HUD_W_CUSTOM_TEXT
// ============================================================================
void DrawCustomTextWidget(const hud_host_t *host, hud_widget_t *w,
                          const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    char buf[256];
    buf[0] = '\0';

    float stat_val = 0.0f;
    const bool has_stat = (w->param_int[0] > 0) &&
                          EvalRuleStatValue(static_cast<hud_rule_stat_t>(w->param_int[0]), telem, &stat_val);

    if (w->param_str[0] == '\0') {
        if (has_stat) {
            const int iv = HudSafeRoundInt(stat_val);
            std::snprintf(buf, sizeof(buf), "%d", iv);
        }
    } else {
        bool replaced_val = false;
        const char *p = w->param_str;
        std::size_t out_len = 0;
        auto appendLiteral = [&](const char *s) {
            if (!s) return;
            while (*s != '\0' && out_len + 1 < sizeof(buf)) {
                buf[out_len++] = *s++;
            }
            buf[out_len] = '\0';
        };
        auto matchTok = [&](const char *tok) -> bool {
            const std::size_t n = std::strlen(tok);
            return std::strncmp(p, tok, n) == 0;
        };

        while (*p != '\0' && out_len + 1 < sizeof(buf)) {
            if (*p == '{') {
                char tmp[32];
                if (has_stat && !replaced_val && matchTok("{val}")) {
                    const int iv = HudSafeRoundInt(stat_val);
                    std::snprintf(tmp, sizeof(tmp), "%d", iv);
                    appendLiteral(tmp);
                    replaced_val = true;
                    p += 5;
                    continue;
                }
                if (matchTok("{health}")) {
                    if (telem->health == HUD_STAT_NOTSET) appendLiteral("-");
                    else { std::snprintf(tmp, sizeof(tmp), "%d", telem->health); appendLiteral(tmp); }
                    p += 8;
                    continue;
                }
                if (matchTok("{armor}")) {
                    std::snprintf(tmp, sizeof(tmp), "%d", telem->armor);
                    appendLiteral(tmp);
                    p += 7;
                    continue;
                }
                if (matchTok("{ammo}")) {
                    std::snprintf(tmp, sizeof(tmp), "%d", telem->ammo);
                    appendLiteral(tmp);
                    p += 6;
                    continue;
                }
                if (matchTok("{weak_ammo}")) {
                    std::snprintf(tmp, sizeof(tmp), "%d", telem->weak_ammo);
                    appendLiteral(tmp);
                    p += 11;
                    continue;
                }
                if (matchTok("{speed}")) {
                    std::snprintf(tmp, sizeof(tmp), "%d", telem->speed);
                    appendLiteral(tmp);
                    p += 7;
                    continue;
                }
                if (matchTok("{fps}")) {
                    std::snprintf(tmp, sizeof(tmp), "%d", telem->fps);
                    appendLiteral(tmp);
                    p += 5;
                    continue;
                }
                if (matchTok("{score}")) {
                    if (telem->score == HUD_STAT_NOTSET) appendLiteral("-");
                    else { std::snprintf(tmp, sizeof(tmp), "%d", telem->score); appendLiteral(tmp); }
                    p += 7;
                    continue;
                }
                if (matchTok("{alpha}")) {
                    if (telem->score_alpha == HUD_STAT_NOTSET) appendLiteral("-");
                    else { std::snprintf(tmp, sizeof(tmp), "%d", telem->score_alpha); appendLiteral(tmp); }
                    p += 7;
                    continue;
                }
                if (matchTok("{beta}")) {
                    if (telem->score_beta == HUD_STAT_NOTSET) appendLiteral("-");
                    else { std::snprintf(tmp, sizeof(tmp), "%d", telem->score_beta); appendLiteral(tmp); }
                    p += 6;
                    continue;
                }
                if (matchTok("{hp_ap}")) {
                    if (telem->health == HUD_STAT_NOTSET) appendLiteral("-");
                    else { std::snprintf(tmp, sizeof(tmp), "%d", telem->health + telem->armor); appendLiteral(tmp); }
                    p += 7;
                    continue;
                }
                if (matchTok("{clock}")) {
                    const int total_sec = (telem->clock_ms >= 0) ? (telem->clock_ms / 1000) : 0;
                    const int mins = total_sec / 60;
                    const int secs = total_sec % 60;
                    std::snprintf(tmp, sizeof(tmp), "%02d:%02d", mins, secs);
                    appendLiteral(tmp);
                    p += 7;
                    continue;
                }
            }
            buf[out_len++] = *p++;
            buf[out_len] = '\0';
        }
    }

    if (buf[0] != '\0') {
        const int align = AlignMiddleForTextAlign(w->style.text_align);
        const int tx = AnchorXForTextAlign(inner, w->style.text_align);
        const bool special_font = StrCaseEq(w->style.font_family, "Virtue");
        DrawStyledText(host, w, vp, tx, inner.y + inner.h / 2, align, buf, fg, special_font);
    }
}

// ============================================================================
// 24. HUD_W_CUSTOM_ICON
// ============================================================================
void DrawCustomIconWidget(const hud_host_t *host, hud_widget_t *w,
                          const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    if (w->param_str[0] == '\0') {
        return;
    }

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    shader_s *sh = RegisterPicCached(host, w->param_str);
    if (!sh) {
        return;
    }

    const float angle = w->param_float[0];
    if (std::isfinite(angle) && std::fabs(angle) > 1e-4f) {
        HudDrawRotatedIcon(host, inner.x, inner.y, inner.w, inner.h, angle, sh, fg);
    } else {
        HudDrawIcon(host, inner.x, inner.y, inner.w, inner.h, sh, fg);
    }
}

} // namespace

void HudInvalidateInfoShaderCache(void)
{
    s_info_shader_cache.count = 0;
    s_info_shader_cache.host = nullptr;
    s_info_shader_cache.user = nullptr;
    s_info_shader_cache.register_pic = nullptr;
}

bool HudDrawInfoWidget(const hud_host_t *host, hud_widget_t *w,
                       const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!host || !w || !vp || !telem) {
        return false;
    }

    switch (w->type) {
    case HUD_W_ITEM_TIMERS:
        DrawItemTimersWidget(host, w, vp, telem);
        return true;
    case HUD_W_OBITUARIES:
        DrawObituariesWidget(host, w, vp, telem);
        return true;
    case HUD_W_VOICES:
        DrawVoicesWidget(host, w, vp, telem);
        return true;
    case HUD_W_CHAT:
        DrawChatWidget(host, w, vp, telem);
        return true;
    case HUD_W_AWARDS:
        DrawAwardsWidget(host, w, vp, telem);
        return true;
    case HUD_W_POINTED_PLAYER:
        DrawPointedPlayerWidget(host, w, vp, telem);
        return true;
    case HUD_W_TEAM_INFO:
        DrawTeamInfoWidget(host, w, vp, telem);
        return true;
    case HUD_W_TEAM_STATUS:
        DrawTeamStatusWidget(host, w, vp, telem);
        return true;
    case HUD_W_SPEED:
        DrawSpeedWidget(host, w, vp, telem);
        return true;
    case HUD_W_STRAFE:
        DrawStrafeWidget(host, w, vp, telem);
        return true;
    case HUD_W_KEYSTATE:
        DrawKeystateWidget(host, w, vp, telem);
        return true;
    case HUD_W_RACE_TIMERS:
        DrawRaceTimersWidget(host, w, vp, telem);
        return true;
    case HUD_W_FPS:
        DrawFpsWidget(host, w, vp, telem);
        return true;
    case HUD_W_NET_ICON:
        DrawNetIconWidget(host, w, vp, telem);
        return true;
    case HUD_W_CHASING:
        DrawChasingWidget(host, w, vp, telem);
        return true;
    case HUD_W_HELP_MESSAGE:
        DrawHelpMessageWidget(host, w, vp, telem);
        return true;
    case HUD_W_DOWNLOAD:
        DrawDownloadWidget(host, w, vp, telem);
        return true;
    case HUD_W_MINIMAP:
        DrawMinimapWidget(host, w, vp, telem);
        return true;
    case HUD_W_DAMAGE_NUMBERS:
        DrawDamageNumbersWidget(host, w, vp, telem);
        return true;
    case HUD_W_TEAMMATES:
        DrawTeammatesWidget(host, w, vp, telem);
        return true;
    case HUD_W_CUSTOM_BOX:
        DrawCustomBoxWidget(host, w, vp, telem);
        return true;
    case HUD_W_CUSTOM_BAR:
        DrawCustomBarWidget(host, w, vp, telem);
        return true;
    case HUD_W_CUSTOM_TEXT:
        DrawCustomTextWidget(host, w, vp, telem);
        return true;
    case HUD_W_CUSTOM_ICON:
        DrawCustomIconWidget(host, w, vp, telem);
        return true;
    default:
        return false;
    }
}
