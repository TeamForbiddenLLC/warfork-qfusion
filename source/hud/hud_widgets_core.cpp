#include "hud_widgets.h"
#include "hud_draw2d.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace {

static const int HUD_STAT_MINUS_FRAME = 10; // matches STAT_MINUS in cgame
static const int HUD_SHADER_CACHE_CAP = 64;

hud_draw_info_widget_fn s_info_renderer = nullptr;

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

hud_shader_cache_t s_shader_cache = {};

struct hud_sublabel_font_cache_t {
    const hud_host_t *host;
    void *user;
    qfontface_s *(*register_font)(const char *, int, unsigned int);
    int px;
    char family[128];
    qfontface_s *font;
    bool valid;
};

struct hud_crosshair_font_entry_t {
    const hud_host_t *host;
    void *user;
    bool is_special;
    qfontface_s *(*reg_special)(const char *, int, unsigned int);
    qfontface_s *(*reg_font)(const char *, int, unsigned int);
    int px;
    char family[64];
    qfontface_s *font;
};

struct hud_sys_font_tracker_t {
    const hud_host_t *sys_host;
    void *sys_user;
    const char *(*sys_cvar_fn)(const char *);
    bool has_sys;
    char sys_family[128];
    const hud_host_t *mono_host;
    void *mono_user;
    const char *(*mono_cvar_fn)(const char *);
    bool has_mono;
    char mono_family[128];
};

hud_sublabel_font_cache_t s_sublabel_font_cache = {};
hud_crosshair_font_entry_t s_crosshair_font_cache[4] = {};
int s_crosshair_font_next = 0;
hud_sys_font_tracker_t s_sys_font_tracker = {};
std::uint32_t s_sys_font_epoch = 1;
std::uint32_t s_mono_font_epoch = 1;

void CopyCacheStr(char *dst, std::size_t cap, const char *src)
{
    if (!dst || cap == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::size_t i = 0;
    while (i + 1 < cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

void InvalidateStaticFontCaches(void)
{
    std::memset(&s_sublabel_font_cache, 0, sizeof(s_sublabel_font_cache));
    std::memset(s_crosshair_font_cache, 0, sizeof(s_crosshair_font_cache));
    s_crosshair_font_next = 0;
    s_sys_font_tracker.has_sys = false;
    s_sys_font_tracker.has_mono = false;
    ++s_sys_font_epoch;
    if (s_sys_font_epoch == 0) {
        s_sys_font_epoch = 1;
    }
    ++s_mono_font_epoch;
    if (s_mono_font_epoch == 0) {
        s_mono_font_epoch = 1;
    }
}

std::uint64_t Fnv1aUpdateBytes(std::uint64_t h, const void *data, std::size_t len)
{
    const unsigned char *p = static_cast<const unsigned char *>(data);
    for (std::size_t i = 0; i < len; ++i) {
        h ^= static_cast<std::uint64_t>(p[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

std::uint64_t Fnv1aUpdateCString(std::uint64_t h, const char *s)
{
    if (!s) {
        const unsigned char nul = 0;
        return Fnv1aUpdateBytes(h, &nul, 1);
    }
    while (*s != '\0') {
        h ^= static_cast<std::uint64_t>(static_cast<unsigned char>(*s));
        h *= 1099511628211ULL;
        ++s;
    }
    const unsigned char nul = 0;
    return Fnv1aUpdateBytes(h, &nul, 1);
}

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

void CopyColor4(float dst[4], const float src[4])
{
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = src[3];
}

int ResolveBarSegments(const hud_widget_t *w)
{
    if (!w || w->style.bar_segments == 0) {
        return 10;
    }
    int segs = static_cast<int>(w->style.bar_segments);
    if (segs < 2) segs = 2;
    if (segs > 50) segs = 50;
    return segs;
}

int ResolveBarSegmentGapPx(const hud_widget_t *w, const hud_viewport_t *vp)
{
    if (!w || !vp || !std::isfinite(w->style.bar_segment_gap) || w->style.bar_segment_gap <= 0.0f) {
        return 0;
    }
    return (std::max)(0, HudSafeRoundInt(w->style.bar_segment_gap * vp->unit_px));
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

shader_s *RegisterPicCached(const hud_host_t *host, const char *path)
{
    if (!host || !host->RegisterPic || !path || path[0] == '\0') {
        return nullptr;
    }

    if (s_shader_cache.host != host ||
        s_shader_cache.user != host->user ||
        s_shader_cache.register_pic != host->RegisterPic) {
        s_shader_cache.host = host;
        s_shader_cache.user = host->user;
        s_shader_cache.register_pic = host->RegisterPic;
        s_shader_cache.count = 0;
    }

    for (int i = 0; i < s_shader_cache.count; ++i) {
        if (std::strcmp(s_shader_cache.entries[i].path, path) == 0) {
            return s_shader_cache.entries[i].shader;
        }
    }

    shader_s *sh = host->RegisterPic(path);
    if (s_shader_cache.count < HUD_SHADER_CACHE_CAP && std::strlen(path) < sizeof(s_shader_cache.entries[0].path)) {
        hud_shader_cache_entry_t &entry = s_shader_cache.entries[s_shader_cache.count++];
        std::size_t idx = 0;
        while (idx + 1 < sizeof(entry.path) && path[idx] != '\0') {
            entry.path[idx] = path[idx];
            ++idx;
        }
        entry.path[idx] = '\0';
        entry.shader = sh;
    }
    return sh;
}

const char *WeaponIconPath(int weapon, bool owned, bool gunblade_blast_ready, int instagun_charge)
{
    if (!owned) {
        switch (weapon) {
        case HUD_WEAP_GUNBLADE:        return "gfx/hud/icons/weapon/nogun_gunblade";
        case HUD_WEAP_MACHINEGUN:      return "gfx/hud/icons/weapon/nogun_machinegun";
        case HUD_WEAP_RIOTGUN:         return "gfx/hud/icons/weapon/nogun_riot";
        case HUD_WEAP_GRENADELAUNCHER: return "gfx/hud/icons/weapon/nogun_grenade";
        case HUD_WEAP_ROCKETLAUNCHER:  return "gfx/hud/icons/weapon/nogun_rocket";
        case HUD_WEAP_PLASMAGUN:       return "gfx/hud/icons/weapon/nogun_plasma";
        case HUD_WEAP_LASERGUN:        return "gfx/hud/icons/weapon/nogun_laser";
        case HUD_WEAP_ELECTROBOLT:     return "gfx/hud/icons/weapon/nogun_electro";
        case HUD_WEAP_INSTAGUN:        return "gfx/hud/icons/weapon/nogun_instagun";
        default:                       return nullptr;
        }
    }

    switch (weapon) {
    case HUD_WEAP_GUNBLADE:
        return gunblade_blast_ready ? "gfx/hud/icons/weapon/gunblade_blast" : "gfx/hud/icons/weapon/gunblade";
    case HUD_WEAP_MACHINEGUN:      return "gfx/hud/icons/weapon/machinegun";
    case HUD_WEAP_RIOTGUN:         return "gfx/hud/icons/weapon/riot";
    case HUD_WEAP_GRENADELAUNCHER: return "gfx/hud/icons/weapon/grenade";
    case HUD_WEAP_ROCKETLAUNCHER:  return "gfx/hud/icons/weapon/rocket";
    case HUD_WEAP_PLASMAGUN:       return "gfx/hud/icons/weapon/plasma";
    case HUD_WEAP_LASERGUN:        return "gfx/hud/icons/weapon/laser";
    case HUD_WEAP_ELECTROBOLT:     return "gfx/hud/icons/weapon/electro";
    case HUD_WEAP_INSTAGUN:
        if (instagun_charge == 0) {
            return "gfx/hud/icons/weapon/instagun_0";
        }
        if (instagun_charge == 1) {
            return "gfx/hud/icons/weapon/instagun_1";
        }
        if (instagun_charge == 2) {
            return "gfx/hud/icons/weapon/instagun_2";
        }
        return "gfx/hud/icons/weapon/instagun";
    default:
        return nullptr;
    }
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

int AlignMiddleForTextAlign(std::uint8_t text_align)
{
    switch (text_align) {
    case 1:  return HUD_ALIGN_CENTER_MIDDLE;
    case 2:  return HUD_ALIGN_RIGHT_MIDDLE;
    case 0:
    default: return HUD_ALIGN_LEFT_MIDDLE;
    }
}

int AlignForTextAlign(std::uint8_t text_align, std::uint8_t text_valign)
{
    const int h = (text_align <= 2) ? (int)text_align : 0;
    if (text_valign == 1) {
        return h; // HUD_ALIGN_*_TOP (0, 1, 2)
    }
    if (text_valign == 2) {
        return 6 + h; // HUD_ALIGN_*_BOTTOM (6, 7, 8)
    }
    return 3 + h; // HUD_ALIGN_*_MIDDLE (3, 4, 5)
}

int AnchorYForTextValign(const hud_inner_rect_t &r, std::uint8_t text_valign)
{
    if (text_valign == 1) {
        return r.y;
    }
    if (text_valign == 2) {
        return r.y + r.h;
    }
    return r.y + r.h / 2;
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

void DrawSbNumsFixed(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp,
                     int anchor_x, int anchor_y, int align, int digit_px, int value, const float color[4])
{
    char buf[24];
    const int n = std::snprintf(buf, sizeof(buf), "%d", value);
    if (n <= 0 || digit_px <= 0) {
        return;
    }
    const int len = static_cast<int>(std::strlen(buf));
    if (len <= 0) {
        return;
    }

    shader_s *sbnums = RegisterPicCached(host, "gfx/hud/sbnums");
    if (!sbnums) {
        DrawStyledText(host, w, vp, anchor_x, anchor_y, align, buf, color);
        return;
    }

    const int total_w = digit_px * len;
    int draw_x = anchor_x;
    if ((align % 3) == 1) {
        draw_x = anchor_x - total_w / 2;
    } else if ((align % 3) == 2) {
        draw_x = anchor_x - total_w;
    }

    int draw_y = anchor_y;
    if ((align / 3) == 1) {
        draw_y = anchor_y - digit_px / 2;
    } else if ((align / 3) == 2) {
        draw_y = anchor_y - digit_px;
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
        HudDrawSubIcon(host, draw_x, draw_y, digit_px, digit_px, u, v, u + 0.25f, v + 0.25f, sbnums, color);
        draw_x += digit_px;
    }
}

qfontface_s *AcquireSubLabelFont(const hud_host_t *host, const hud_viewport_t *vp, float font_hu)
{
    if (!host || !vp || !host->RegisterFont) {
        return nullptr;
    }
    const int px = HudScaleFontPx(vp, font_hu);
    const char *cvar_fam = host->CvarString ? host->CvarString("con_fontSystemFamily") : nullptr;
    const char *family = (cvar_fam && cvar_fam[0] != '\0') ? cvar_fam : "Droid Sans";

    if (s_sublabel_font_cache.valid &&
        s_sublabel_font_cache.host == host &&
        s_sublabel_font_cache.user == host->user &&
        s_sublabel_font_cache.register_font == host->RegisterFont &&
        s_sublabel_font_cache.px == px &&
        std::strcmp(s_sublabel_font_cache.family, family) == 0) {
        return s_sublabel_font_cache.font;
    }

    qfontface_s *font = host->RegisterFont(family, HUD_FONT_NORMAL, static_cast<unsigned int>(px));
    if (font && std::strlen(family) < sizeof(s_sublabel_font_cache.family)) {
        s_sublabel_font_cache.host = host;
        s_sublabel_font_cache.user = host->user;
        s_sublabel_font_cache.register_font = host->RegisterFont;
        s_sublabel_font_cache.px = px;
        CopyCacheStr(s_sublabel_font_cache.family, sizeof(s_sublabel_font_cache.family), family);
        s_sublabel_font_cache.font = font;
        s_sublabel_font_cache.valid = true;
    }
    return font;
}

void DrawValueAndBarWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp,
                           int value, float max_value, const char *icon_path,
                           const float fg[4], const float bg[4],
                           bool show_bar_and_value)
{
    const bool icon_right = (w->param_int[0] & 1) != 0;
    const bool white_value = (w->param_int[0] & 2) != 0;
    const bool solid_full_bar = (w->param_int[0] & 4) != 0;
    shader_s *bar_sh = (w->style.show_bar &&
                        w->style.bar_mode != HUD_BAR_NONE &&
                        w->style.bar_mode != HUD_BAR_VERTICAL &&
                        w->param_str[0] != '\0')
        ? RegisterPicCached(host, w->param_str)
        : nullptr;

    if (bar_sh != nullptr) {
        // Textured progressbar mode: never draw background chrome behind the icon.
    } else if (solid_full_bar) {
        if (w->style.border_width.value > 0.0f && w->style.border_color[3] > 0.0f) {
            HudDrawRect(host, w->resolved_x, w->resolved_y, w->resolved_w, w->resolved_h, w->style.border_color);
        }
    } else {
        DrawWidgetChrome(host, w, vp, bg);
    }

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    int cur_x = inner.x;
    int cur_w = inner.w;
    const int gap_px = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));

    if (w->style.show_icon && icon_path && icon_path[0] != '\0') {
        shader_s *icon_sh = RegisterPicCached(host, icon_path);
        int icon_px = inner.h;
        if (w->style.icon_size > 0.0f) {
            icon_px = (std::min)(inner.h, (std::max)(1, HudSafeRoundInt(w->style.icon_size * vp->unit_px)));
        }
        icon_px = (std::min)(icon_px, cur_w);
        const int advance = icon_px + gap_px;
        if (icon_sh && icon_px > 0) {
            const float icon_col[4] = { 1.0f, 1.0f, 1.0f, fg[3] };
            const int icon_x = icon_right ? (inner.x + inner.w - icon_px) : cur_x;
            const int icon_y = inner.y + (inner.h - icon_px) / 2;
            HudDrawIcon(host, icon_x, icon_y, icon_px, icon_px, icon_sh, icon_col);
        }
        if (!icon_right) {
            cur_x += advance;
        }
        cur_w = (std::max)(0, cur_w - advance);
    }

    if (cur_w <= 0 || !show_bar_and_value) {
        return;
    }

    int content_x = cur_x;
    int content_w = cur_w;

    if (w->style.show_bar && w->style.bar_mode != HUD_BAR_NONE) {
        const bool vertical = (w->style.bar_mode == HUD_BAR_VERTICAL);
        const bool segmented = (w->style.bar_mode == HUD_BAR_SEGMENTED);
        const int bar_segments = ResolveBarSegments(w);
        const int bar_seg_gap_px = ResolveBarSegmentGapPx(w, vp);

        if (bar_sh != nullptr && !vertical) {
            int bar_h = inner.h;
            if (w->param_float[2] > 0.0f) {
                bar_h = (std::max)(1, HudSafeRoundInt(w->param_float[2] * vp->unit_px));
            }
            const int bar_y = inner.y + (inner.h - bar_h) / 2;
            const float bar_alpha = (w->param_float[3] > 0.0f && w->param_float[3] <= 1.0f) ? w->param_float[3] : 1.0f;
            float bar_fill_col[4];
            CopyColor4(bar_fill_col, fg);
            bar_fill_col[3] = Clamp01(bar_fill_col[3] * bar_alpha);

            float over_col[4];
            CopyColor4(over_col, w->style.accent_color);
            over_col[3] = Clamp01(over_col[3] * bar_alpha);

            const float track_col[4] = {
                bg[0], bg[1], bg[2],
                (bg[3] > 0.0f) ? bg[3] : 0.5f
            };

            if (segmented) {
                const int segments = bar_segments;
                int seg_gap_px = bar_seg_gap_px;
                const int max_gap = (segments > 1 && content_w > segments)
                    ? ((content_w - segments) / (segments - 1))
                    : 0;
                if (seg_gap_px > max_gap) {
                    seg_gap_px = max_gap;
                }
                if (seg_gap_px < 0) {
                    seg_gap_px = 0;
                }
                const std::int64_t active_avail =
                    static_cast<std::int64_t>(content_w) -
                    static_cast<std::int64_t>(seg_gap_px) * static_cast<std::int64_t>(segments - 1);
                const float base_ratio = (max_value > 0.0f) ? Clamp01(static_cast<float>(value) / max_value) : 0.0f;
                const float over_ratio = (value > max_value && max_value > 0.0f)
                    ? Clamp01((static_cast<float>(value) - max_value) / max_value)
                    : 0.0f;

                for (int i = 0; i < segments; ++i) {
                    const float seg_start = static_cast<float>(i) / static_cast<float>(segments);
                    const std::int64_t s0_64 =
                        (static_cast<std::int64_t>(i) * active_avail) / static_cast<std::int64_t>(segments) +
                        static_cast<std::int64_t>(i) * static_cast<std::int64_t>(seg_gap_px);
                    const std::int64_t s1_64 =
                        (static_cast<std::int64_t>(i + 1) * active_avail) / static_cast<std::int64_t>(segments) +
                        static_cast<std::int64_t>(i) * static_cast<std::int64_t>(seg_gap_px);
                    const int s0 = static_cast<int>(s0_64);
                    const int s1 = static_cast<int>(s1_64);
                    const int seg_len = (s1_64 > s0_64) ? static_cast<int>(s1_64 - s0_64) : 0;
                    if (seg_len <= 0) continue;

                    const float u0 = static_cast<float>(s0) / static_cast<float>(content_w);
                    const float u1 = static_cast<float>(s1) / static_cast<float>(content_w);
                    HudDrawSubIcon(host, content_x + s0, bar_y, seg_len, bar_h,
                                   u0, 0.0f, u1, 1.0f, bar_sh, track_col);

                    if (base_ratio > seg_start && bar_fill_col[3] > 0.0f) {
                        const float frac = Clamp01((base_ratio - seg_start) * static_cast<float>(segments));
                        const int fill_len = (std::min)(seg_len, (std::max)(1, HudSafeRoundInt(static_cast<float>(seg_len) * frac)));
                        const float uf1 = u0 + (u1 - u0) * (static_cast<float>(fill_len) / static_cast<float>(seg_len));
                        HudDrawSubIcon(host, content_x + s0, bar_y, fill_len, bar_h,
                                       u0, 0.0f, uf1, 1.0f, bar_sh, bar_fill_col);
                    }

                    if (over_ratio > seg_start && over_col[3] > 0.0f) {
                        const float frac = Clamp01((over_ratio - seg_start) * static_cast<float>(segments));
                        const int over_len = (std::min)(seg_len, (std::max)(1, HudSafeRoundInt(static_cast<float>(seg_len) * frac)));
                        const float uo1 = u0 + (u1 - u0) * (static_cast<float>(over_len) / static_cast<float>(seg_len));
                        HudDrawSubIcon(host, content_x + s0, bar_y, over_len, bar_h,
                                       u0, 0.0f, uo1, 1.0f, bar_sh, over_col);
                    }
                }
            } else if (value > max_value && max_value > 0.0f) {
                const float over_track[4] = { 1.0f, 1.0f, 1.0f, (bg[3] > 0.55f) ? bg[3] : 1.0f };
                HudDrawIcon(host, content_x, bar_y, content_w, bar_h, bar_sh, over_track);
                const float over_frac = Clamp01((static_cast<float>(value) - max_value) / max_value);
                if (over_frac > 0.0f && over_col[3] > 0.0f) {
                    const int fill_w = (std::max)(1, HudSafeRoundInt(static_cast<float>(content_w) * over_frac));
                    HudDrawSubIcon(host, content_x, bar_y, fill_w, bar_h, 0.0f, 0.0f, over_frac, 1.0f, bar_sh, over_col);
                }
            } else {
                HudDrawIcon(host, content_x, bar_y, content_w, bar_h, bar_sh, track_col);
                if (value > 0 && max_value > 0.0f && bar_fill_col[3] > 0.0f) {
                    const float frac = Clamp01(static_cast<float>(value) / max_value);
                    const int fill_w = (std::max)(1, HudSafeRoundInt(static_cast<float>(content_w) * frac));
                    HudDrawSubIcon(host, content_x, bar_y, fill_w, bar_h, 0.0f, 0.0f, frac, 1.0f, bar_sh, bar_fill_col);
                }
            }
        } else if (solid_full_bar) {
            const float bar_bg[4] = {
                bg[0], bg[1], bg[2],
                (bg[3] > 0.0f) ? bg[3] : 0.35f
            };
            const float *over_col = (w->style.accent_color[3] > 0.0f) ? w->style.accent_color : nullptr;
            HudDrawProgressBar(host, content_x, inner.y, content_w, inner.h,
                               static_cast<float>(value), max_value,
                               bar_bg, fg, over_col, vertical, segmented, bar_segments, bar_seg_gap_px);
        } else {
            const float bar_bg[4] = {
                bg[0], bg[1], bg[2],
                (bg[3] > 0.0f) ? Clamp01(bg[3] * 0.65f) : 0.35f
            };
            float fill_col[4];
            CopyColor4(fill_col, fg);
            if (w->style.show_value && !vertical) {
                fill_col[3] = Clamp01(fill_col[3] * 0.45f);
            }
            const float *over_col = (w->style.accent_color[3] > 0.0f) ? w->style.accent_color : nullptr;

            if (vertical && w->style.show_value) {
                const int vbar_w = (std::max)(3, (std::min)(content_w / 4, HudSafeRoundInt(5.0f * vp->unit_px)));
                const int vbar_x = content_x + content_w - vbar_w;
                HudDrawProgressBar(host, vbar_x, inner.y, vbar_w, inner.h,
                                   static_cast<float>(value), max_value,
                                   bar_bg, fill_col, over_col, true, false, bar_segments, bar_seg_gap_px);
                content_w = (std::max)(0, content_w - vbar_w - gap_px);
            } else {
                HudDrawProgressBar(host, content_x, inner.y, content_w, inner.h,
                                   static_cast<float>(value), max_value,
                                   bar_bg, fill_col, over_col, vertical, segmented, bar_segments, bar_seg_gap_px);
            }
        }
    }

    if (w->style.show_value && content_w > 0) {
        const float white_col[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        const float *val_col = white_value ? white_col : fg;

        int val_x = content_x;
        int val_w = content_w;
        if (w->style.show_bar && w->style.bar_mode != HUD_BAR_NONE && w->style.bar_mode != HUD_BAR_VERTICAL) {
            const int inset = HudSafeRoundInt(2.5f * vp->unit_px);
            if (val_w > 2 * inset) {
                val_x += inset;
                val_w -= 2 * inset;
            }
        }

        if (w->style.numeric_sprites) {
            const int align = AlignForTextAlign(w->style.text_align, w->style.text_valign);
            if (w->param_float[1] > 0.0f) {
                const int digit_px = (std::max)(1, HudSafeRoundInt(w->param_float[1] * vp->unit_px));
                const hud_inner_rect_t vr = { val_x, inner.y, val_w, inner.h };
                const int tx = AnchorXForTextAlign(vr, w->style.text_align);
                const int ty = AnchorYForTextValign(vr, w->style.text_valign);
                DrawSbNumsFixed(host, w, vp, tx, ty, align, digit_px, value, val_col);
            } else {
                DrawSbNums(host, w, vp, val_x, inner.y, val_w, inner.h, align, value, val_col);
            }
        } else {
            char buf[24];
            std::snprintf(buf, sizeof(buf), "%d", value);
            hud_inner_rect_t tr = { val_x, inner.y, val_w, inner.h };
            const int align = AlignForTextAlign(w->style.text_align, w->style.text_valign);
            const int tx = AnchorXForTextAlign(tr, w->style.text_align);
            const int ty = AnchorYForTextValign(tr, w->style.text_valign);
            DrawStyledText(host, w, vp, tx, ty, align, buf, val_col);
        }
    }
}

void DrawHealthWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->health == HUD_STAT_NOTSET) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);

    const char *icon = "gfx/hud/icons/health/25";
    if (telem->health > 100) {
        icon = "gfx/hud/icons/health/100";
    } else if (telem->health >= 50) {
        icon = "gfx/hud/icons/health/50";
    }

    const float max_hp = (w->param_float[0] > 0.0f) ? w->param_float[0] : 100.0f;
    DrawValueAndBarWidget(host, w, vp, telem->health, max_hp, icon, fg, bg, true);
}

void DrawArmorWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->team == HUD_TEAM_SPECTATOR || telem->armor <= 0) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);

    const char *icon = "gfx/hud/icons/armor/ga";
    if (telem->instagib) {
        icon = "gfx/hud/icons/powerup/warshell";
    } else if (telem->armor >= 125 || telem->armor_item == HUD_ITEM_ARMOR_RA) {
        icon = "gfx/hud/icons/armor/ra";
    } else if (telem->armor >= 100 || telem->armor_item == HUD_ITEM_ARMOR_YA) {
        icon = "gfx/hud/icons/armor/ya";
    }

    const float max_armor = (w->param_float[0] > 0.0f) ? w->param_float[0] : 100.0f;
    DrawValueAndBarWidget(host, w, vp, telem->armor, max_armor, icon, fg, bg, true);
}

void DrawEffectiveHealthWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    const int ehp = HudComputeEffectiveHealth(telem);
    if (ehp == HUD_STAT_NOTSET) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);

    const char *icon = "gfx/hud/icons/health/25";
    if (ehp >= 200) {
        icon = "gfx/hud/icons/health/100";
    } else if (ehp >= 100) {
        icon = "gfx/hud/icons/health/50";
    }

    const float max_ehp = (w->param_float[0] > 0.0f) ? w->param_float[0] : 200.0f;
    DrawValueAndBarWidget(host, w, vp, ehp, max_ehp, icon, fg, bg, true);
}

void DrawAmmoWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->weapon <= HUD_WEAP_NONE || telem->weapon >= HUD_NUM_WEAPONS ||
        telem->health == HUD_STAT_NOTSET) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);

    const char *icon = WeaponIconPath(telem->weapon, true, telem->gunblade_blast_ready, telem->instagun_charge);
    const bool show_ammo_data = (!telem->instagib && telem->weapon > HUD_WEAP_GUNBLADE && telem->ammo >= 0);

    if (w->param_int[0] == 1) {
        DrawWidgetChrome(host, w, vp, bg);
        const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
        if (inner.w <= 0 || inner.h <= 0) {
            return;
        }

        if (w->style.show_icon && icon && icon[0] != '\0') {
            shader_s *icon_sh = RegisterPicCached(host, icon);
            const int min_dim = (std::min)(inner.w, inner.h);
            int icon_px = min_dim;
            if (w->style.icon_size > 0.0f) {
                icon_px = (std::min)(min_dim, (std::max)(1, HudSafeRoundInt(w->style.icon_size * vp->unit_px)));
            }
            if (icon_sh && icon_px > 0) {
                const float icon_col[4] = { 1.0f, 1.0f, 1.0f, fg[3] };
                const int ix = inner.x + (inner.w - icon_px) / 2;
                const int iy = inner.y + (inner.h - icon_px) / 2;
                HudDrawIcon(host, ix, iy, icon_px, icon_px, icon_sh, icon_col);
            }
        }

        if (show_ammo_data && w->style.show_value && telem->ammo > 0) {
            const float digit_hu = (w->param_float[1] > 0.0f) ? w->param_float[1] : 14.4f;
            const int digit_px = (std::max)(1, HudSafeRoundInt(digit_hu * vp->unit_px));
            const int cx = inner.x + inner.w / 2 + HudSafeRoundInt(w->param_float[3] * vp->unit_px);
            const int cy = inner.y + inner.h / 2 + HudSafeRoundInt(w->param_float[2] * vp->unit_px);
            if (w->style.numeric_sprites) {
                DrawSbNumsFixed(host, w, vp, cx, cy, HUD_ALIGN_CENTER_MIDDLE, digit_px, telem->ammo, fg);
            } else {
                char buf[24];
                std::snprintf(buf, sizeof(buf), "%d", telem->ammo);
                DrawStyledText(host, w, vp, cx, cy, HUD_ALIGN_CENTER_MIDDLE, buf, fg);
            }
        }
        return;
    }

    const float max_ammo = (w->param_float[0] > 0.0f) ? w->param_float[0] : static_cast<float>(telem->ammo_max);
    DrawValueAndBarWidget(host, w, vp, telem->ammo, max_ammo, icon, fg, bg, show_ammo_data);
}

void DrawAmmoWarningWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->instagib || telem->weapon <= HUD_WEAP_GUNBLADE || telem->weapon >= HUD_NUM_WEAPONS) {
        return;
    }

    const bool out_of_ammo = (telem->ammo <= 0);
    const bool low_ammo = (!out_of_ammo && telem->ammo < telem->ammo_low);
    if (!out_of_ammo && !low_ammo) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const char *msg = out_of_ammo ? "Out Of Ammo" : "Low Ammo";
    int text_y = inner.y + inner.h / 2;

    if (out_of_ammo && w->style.show_icon) {
        shader_s *no_sh = RegisterPicCached(host, "gfx/hud/icons/vsay/no");
        if (no_sh) {
            int icon_px = (w->style.icon_size > 0.0f)
                ? HudSafeRoundInt(w->style.icon_size * vp->unit_px)
                : (inner.h / 2);
            icon_px = (std::max)(1, (std::min)(icon_px, (std::min)(inner.w, inner.h)));
            const int icon_x = inner.x + (inner.w - icon_px) / 2;
            const int icon_y = inner.y;
            HudDrawIcon(host, icon_x, icon_y, icon_px, icon_px, no_sh, fg);
            text_y = inner.y + icon_px + (std::max)(0, inner.h - icon_px) / 2;
        }
    }

    const int align = AlignMiddleForTextAlign(w->style.text_align);
    const int tx = AnchorXForTextAlign(inner, w->style.text_align);
    DrawStyledText(host, w, vp, tx, text_y, align, msg, fg);
}

bool IsWeaponInBar(const hud_telemetry_t *telem, int weapon)
{
    if (weapon <= HUD_WEAP_NONE || weapon >= HUD_NUM_WEAPONS) {
        return false;
    }
    const hud_weapon_slot_t &slot = telem->weapons[weapon];
    if (weapon == HUD_WEAP_GUNBLADE) {
        return slot.owned;
    }
    return slot.owned || slot.ammo_strong > 0 || slot.ammo_weak > 0;
}

void DrawWeaponBarWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!telem->show_weapon_bar || telem->instagib || telem->weapon <= HUD_WEAP_NONE) {
        return;
    }

    int count = 0;
    for (int i = HUD_WEAP_GUNBLADE; i < HUD_NUM_WEAPONS; ++i) {
        if (IsWeaponInBar(telem, i)) {
            ++count;
        }
    }
    if (count == 0) {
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

    const bool vertical = (w->style.layout_dir != 0);
    const int step = item_px + gap_px;
    const int span = count * item_px + (count - 1) * gap_px;

    int start_x = inner.x + (vertical ? ((inner.w - item_px) / 2) : ((inner.w - span) / 2));
    int start_y = inner.y + (vertical ? ((inner.h - span) / 2) : ((inner.h - item_px) / 2));

    const int selected = (telem->selected_weapon > HUD_WEAP_NONE) ? telem->selected_weapon : telem->pending_weapon;
    const char *select_path = (w->param_str[0] != '\0') ? w->param_str : "gfx/hud/select";
    shader_s *select_sh = RegisterPicCached(host, select_path);

    const float icon_col[4] = { 1.0f, 1.0f, 1.0f, fg[3] };
    float select_col[4] = { fg[0], fg[1], fg[2], Clamp01(fg[3] * 0.5f) };
    float ammo_dim_col[4] = { fg[0], fg[1], fg[2], Clamp01(fg[3] * 0.5f) };
    const bool custom_ammo = (w->param_float[0] != 0.0f || w->param_float[1] != 0.0f || w->param_float[2] > 0.0f);

    int slot_idx = 0;
    for (int weap = HUD_WEAP_GUNBLADE; weap < HUD_NUM_WEAPONS; ++weap) {
        if (!IsWeaponInBar(telem, weap)) {
            continue;
        }

        const int sx = vertical ? start_x : (start_x + slot_idx * step);
        const int sy = vertical ? (start_y + slot_idx * step) : start_y;
        const hud_weapon_slot_t &slot = telem->weapons[weap];
        const bool is_selected = (weap == selected);

        if (is_selected && select_sh) {
            HudDrawIcon(host, sx, sy, item_px, item_px, select_sh, select_col);
        }

        if (w->style.show_icon) {
            const char *path = WeaponIconPath(weap, slot.owned, telem->gunblade_blast_ready, telem->instagun_charge);
            shader_s *wsh = RegisterPicCached(host, path);
            if (wsh) {
                HudDrawIcon(host, sx, sy, item_px, item_px, wsh, icon_col);
            }
        }

        if (w->style.show_value && weap != HUD_WEAP_GUNBLADE && slot.ammo_strong > 0) {
            const float *acol = is_selected ? fg : ammo_dim_col;
            if (custom_ammo) {
                const int ax = sx + item_px / 2 + HudSafeRoundInt(w->param_float[0] * vp->unit_px);
                const int ay = sy + item_px / 2 + HudSafeRoundInt(w->param_float[1] * vp->unit_px);
                const int digit_px = (w->param_float[2] > 0.0f)
                    ? (std::max)(1, HudSafeRoundInt(w->param_float[2] * vp->unit_px))
                    : (std::max)(8, item_px / 3);
                const int ammo_align = (w->style.text_align == 2) ? HUD_ALIGN_RIGHT_MIDDLE : HUD_ALIGN_CENTER_MIDDLE;
                if (w->style.numeric_sprites) {
                    DrawSbNumsFixed(host, w, vp, ax, ay, ammo_align, digit_px, slot.ammo_strong, acol);
                } else {
                    char abuf[16];
                    std::snprintf(abuf, sizeof(abuf), "%d", slot.ammo_strong);
                    DrawStyledText(host, w, vp, ax, ay, ammo_align, abuf, acol);
                }
            } else {
                const int num_h = (std::max)(8, item_px / 3);
                if (w->style.numeric_sprites) {
                    DrawSbNums(host, w, vp, sx, sy + item_px - num_h, item_px, num_h, HUD_ALIGN_CENTER_BOTTOM, slot.ammo_strong, acol);
                } else {
                    char abuf[16];
                    std::snprintf(abuf, sizeof(abuf), "%d", slot.ammo_strong);
                    DrawStyledText(host, w, vp, sx + item_px / 2, sy + item_px, HUD_ALIGN_CENTER_BOTTOM, abuf, acol);
                }
            }
        }

        ++slot_idx;
    }
}

void DrawWeaponCrossWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->instagib || telem->weapon_cross_alpha <= 0.0f) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const float fade = Clamp01(telem->weapon_cross_alpha * 4.0f);
    if (fade <= 0.0f) {
        return;
    }

    const int cx = w->resolved_x + w->resolved_w / 2;
    const int cy = w->resolved_y + w->resolved_h / 2;

    const float icon_hu = (w->style.icon_size > 0.0f) ? w->style.icon_size : 16.0f;
    int item_px = 1;
    int gap_px = 0;
    HudQuantizeListItem(vp, icon_hu, w->style.item_spacing, &item_px, &gap_px);

    const int selected = (telem->selected_weapon > HUD_WEAP_NONE) ? telem->selected_weapon : telem->pending_weapon;
    shader_s *select_sh = RegisterPicCached(host, "gfx/hud/select");

    float col[4] = { fg[0], fg[1], fg[2], Clamp01(fg[3] * fade) };
    float col_dim[4] = { fg[0], fg[1], fg[2], Clamp01(col[3] * 0.5f) };

    static const int kDirs[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };

    for (int quarter = 0; quarter < 4; ++quarter) {
        const int first = HUD_WEAP_GUNBLADE + (quarter << 1);
        int list[2] = { 0, 0 };
        int count = 0;

        for (int i = 0; i < 2; ++i) {
            const int weap = first + i;
            if (weap >= HUD_NUM_WEAPONS) {
                continue;
            }
            const hud_weapon_slot_t &slot = telem->weapons[weap];
            if (!slot.owned) {
                continue;
            }
            if (weap != HUD_WEAP_GUNBLADE && slot.ammo_strong <= 0 && slot.ammo_weak <= 0) {
                continue;
            }
            list[count++] = weap;
        }

        if (count == 0) {
            continue;
        }

        if (count == 2 && list[0] != selected &&
            (list[1] == selected || (telem->last_cross_weapons & (1u << quarter)) != 0)) {
            const int tmp = list[0];
            list[0] = list[1];
            list[1] = tmp;
        }

        const int dx = kDirs[quarter][0];
        const int dy = kDirs[quarter][1];
        const int step = item_px + gap_px;
        int ix = cx + dx * step - item_px / 2;
        int iy = cy + dy * step - item_px / 2;

        for (int i = 0; i < count; ++i) {
            const int weap = list[i];
            const bool is_sel = (weap == selected);

            if (is_sel && select_sh) {
                HudDrawIcon(host, ix, iy, item_px, item_px, select_sh, col_dim);
            }

            if (w->style.show_icon) {
                const char *path = WeaponIconPath(weap, true, telem->gunblade_blast_ready, telem->instagun_charge);
                shader_s *wsh = RegisterPicCached(host, path);
                if (wsh) {
                    HudDrawIcon(host, ix, iy, item_px, item_px, wsh, is_sel ? col : col_dim);
                }
            }

            if (w->style.show_value && weap != HUD_WEAP_GUNBLADE && telem->weapons[weap].ammo_strong > 0) {
                const float *acol = is_sel ? col : col_dim;
                const int num_h = (std::max)(8, item_px / 3);
                if (w->style.numeric_sprites) {
                    DrawSbNums(host, w, vp, ix, iy + item_px - num_h, item_px, num_h, HUD_ALIGN_CENTER_BOTTOM,
                               telem->weapons[weap].ammo_strong, acol);
                } else {
                    char abuf[16];
                    std::snprintf(abuf, sizeof(abuf), "%d", telem->weapons[weap].ammo_strong);
                    DrawStyledText(host, w, vp, ix + item_px / 2, iy + item_px, HUD_ALIGN_CENTER_BOTTOM, abuf, acol);
                }
            }

            ix += dx * step;
            iy += dy * step;
        }
    }
}

void DrawClockWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_timer == 0 || telem->match_state > HUD_MATCH_PLAYTIME) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const int ms = (telem->clock_ms > 0) ? telem->clock_ms : 0;
    const int minutes = ms / 60000;
    const int seconds = (ms / 1000) % 60;
    const int tenths = (ms / 100) % 10;

    char buf[32];
    if (telem->race) {
        std::snprintf(buf, sizeof(buf), "%02d:%02d.%d", minutes, seconds, tenths);
    } else if (telem->next_respawn > 0) {
        std::snprintf(buf, sizeof(buf), "%02d:%02d R:%02d", minutes, seconds, telem->next_respawn);
    } else {
        std::snprintf(buf, sizeof(buf), "%02d:%02d", minutes, seconds);
    }

    const bool special_font = StrCaseEq(w->style.font_family, "Virtue");
    const int align = AlignMiddleForTextAlign(w->style.text_align);
    const int tx = AnchorXForTextAlign(inner, w->style.text_align);
    const int ty = inner.y + inner.h / 2;

    DrawStyledText(host, w, vp, tx, ty, align, buf, fg, special_font);

    if (w->style.show_label) {
        const char *sub = nullptr;
        if (telem->warmup || telem->match_state == HUD_MATCH_WARMUP) {
            sub = "Warmup";
        } else if (telem->overtime) {
            sub = "Overtime";
        }
        if (sub) {
            const float *sub_col = (w->style.accent_color[3] > 0.0f) ? w->style.accent_color : fg;
            const float sub_hu = (w->param_float[0] > 0.0f) ? w->param_float[0] : (w->style.font_size * 0.42f);
            const int sub_y = inner.y + inner.h + HudSafeRoundInt(w->param_float[1] * vp->unit_px);
            qfontface_s *sub_font = AcquireSubLabelFont(host, vp, sub_hu);
            HudDrawText(host, inner.x + inner.w / 2, sub_y, HUD_ALIGN_CENTER_TOP, sub, sub_font, sub_col, false, 0.0f, nullptr, 0);
        }
    }
}

void DrawScoresTeamWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!telem->team_based ||
        telem->score_alpha == HUD_STAT_NOTSET ||
        telem->score_beta == HUD_STAT_NOTSET) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const bool fixed_alpha_beta = (w->param_int[0] == 1 || w->param_int[0] == 2);
    const bool spec_compare_icon = (w->param_int[0] == 1);
    const float enemy_dim = (w->param_float[0] > 0.0f && w->param_float[0] <= 1.0f) ? w->param_float[0] : 1.0f;

    int left_score = telem->score_alpha;
    int right_score = telem->score_beta;
    float left_col[4];
    float right_col[4];
    if (w->style.use_team_color) {
        CopyColor4(left_col, telem->team_alpha_color);
        CopyColor4(right_col, telem->team_beta_color);

        if (!fixed_alpha_beta && telem->team == HUD_TEAM_BETA) {
            left_score = telem->score_beta;
            right_score = telem->score_alpha;
            CopyColor4(left_col, telem->team_beta_color);
            CopyColor4(right_col, telem->team_alpha_color);
        }

        left_col[3] = Clamp01(left_col[3] * fg[3]);
        right_col[3] = Clamp01(right_col[3] * fg[3]);
    } else {
        if (!fixed_alpha_beta && telem->team == HUD_TEAM_BETA) {
            left_score = telem->score_beta;
            right_score = telem->score_alpha;
        }
        CopyColor4(left_col, fg);
        CopyColor4(right_col, fg);
    }

    if (enemy_dim < 1.0f) {
        if (fixed_alpha_beta) {
            if (telem->team == HUD_TEAM_ALPHA) {
                right_col[3] = Clamp01(right_col[3] * enemy_dim);
            } else if (telem->team == HUD_TEAM_BETA) {
                left_col[3] = Clamp01(left_col[3] * enemy_dim);
            }
        } else if (telem->team == HUD_TEAM_ALPHA || telem->team == HUD_TEAM_BETA) {
            right_col[3] = Clamp01(right_col[3] * enemy_dim);
        }
    }

    if (w->style.layout_dir != 0) {
        const int gap_px = (std::max)(0, HudSafeRoundInt(w->style.item_spacing * vp->unit_px));
        const int row_h = (std::max)(1, (inner.h - gap_px) / 2);
        const int top_y = inner.y;
        const int bot_y = inner.y + inner.h - row_h;
        if (w->style.numeric_sprites) {
            DrawSbNums(host, w, vp, inner.x, top_y, inner.w, row_h, HUD_ALIGN_CENTER_MIDDLE, left_score, left_col);
            DrawSbNums(host, w, vp, inner.x, bot_y, inner.w, row_h, HUD_ALIGN_CENTER_MIDDLE, right_score, right_col);
        } else {
            char tbuf[16], bbuf[16];
            std::snprintf(tbuf, sizeof(tbuf), "%d", left_score);
            std::snprintf(bbuf, sizeof(bbuf), "%d", right_score);
            const int cx = inner.x + inner.w / 2;
            const bool special_font = StrCaseEq(w->style.font_family, "Virtue");
            DrawStyledText(host, w, vp, cx, top_y + row_h / 2, HUD_ALIGN_CENTER_MIDDLE, tbuf, left_col, special_font);
            DrawStyledText(host, w, vp, cx, bot_y + row_h / 2, HUD_ALIGN_CENTER_MIDDLE, bbuf, right_col, special_font);
        }
        return;
    }

    const int half_w = inner.w / 2;
    const float gap_hu = (w->style.item_spacing > 0.0f) ? w->style.item_spacing : 8.0f;
    const int half_gap = (std::max)(2, HudSafeRoundInt(gap_hu * 0.5f * vp->unit_px));
    const int box_w = (std::max)(1, half_w - half_gap);

    if (w->style.numeric_sprites) {
        DrawSbNums(host, w, vp, inner.x, inner.y, box_w, inner.h, HUD_ALIGN_RIGHT_MIDDLE, left_score, left_col);
        DrawSbNums(host, w, vp, inner.x + inner.w - box_w, inner.y, box_w, inner.h, HUD_ALIGN_LEFT_MIDDLE, right_score, right_col);
    } else {
        char lbuf[16], rbuf[16];
        std::snprintf(lbuf, sizeof(lbuf), "%d", left_score);
        std::snprintf(rbuf, sizeof(rbuf), "%d", right_score);
        const int cy = inner.y + inner.h / 2;
        const bool special_font = StrCaseEq(w->style.font_family, "Virtue");
        DrawStyledText(host, w, vp, inner.x + box_w, cy, HUD_ALIGN_RIGHT_MIDDLE, lbuf, left_col, special_font);
        DrawStyledText(host, w, vp, inner.x + inner.w - box_w, cy, HUD_ALIGN_LEFT_MIDDLE, rbuf, right_col, special_font);
    }

    if (spec_compare_icon) {
        const char *cmp_path = "gfx/hud/spec/equal";
        float cmp_col[4] = { 1.0f, 1.0f, 0.6f, Clamp01(0.85f * fg[3]) };
        if (left_score < right_score) {
            cmp_path = "gfx/hud/spec/lessthan";
            CopyColor4(cmp_col, right_col);
            cmp_col[3] = Clamp01(0.85f * fg[3]);
        } else if (left_score > right_score) {
            cmp_path = "gfx/hud/spec/greaterthan";
            CopyColor4(cmp_col, left_col);
            cmp_col[3] = Clamp01(0.85f * fg[3]);
        }
        shader_s *cmp_sh = RegisterPicCached(host, cmp_path);
        if (cmp_sh) {
            const int cmp_px = (std::max)(1, (std::min)(inner.h, 2 * half_gap));
            const int cmp_x = inner.x + (inner.w - cmp_px) / 2;
            const int cmp_y = inner.y + (inner.h - cmp_px) / 2;
            HudDrawIcon(host, cmp_x, cmp_y, cmp_px, cmp_px, cmp_sh, cmp_col);
        }

        if (w->style.show_label && telem->team > HUD_TEAM_PLAYERS) {
            const int center_x = inner.x + inner.w / 2;
            const int cy = inner.y + inner.h / 2;
            const int name_off_px = HudSafeRoundInt(66.0f * vp->unit_px);
            if (telem->team_alpha_name[0] != '\0') {
                DrawStyledText(host, w, vp, center_x - name_off_px, cy, HUD_ALIGN_RIGHT_MIDDLE,
                               telem->team_alpha_name, left_col);
            }
            if (telem->team_beta_name[0] != '\0') {
                DrawStyledText(host, w, vp, center_x + name_off_px, cy, HUD_ALIGN_LEFT_MIDDLE,
                               telem->team_beta_name, right_col);
            }
        }
    }
}

void DrawScoresIndividualWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (w->param_int[0] == 1) {
        const char *label = nullptr;
        int display_val = 0;
        if (telem->team_based && telem->individual_gametype) {
            if (telem->score_alpha == HUD_STAT_NOTSET || telem->score_beta == HUD_STAT_NOTSET) {
                return;
            }
            if (telem->team == HUD_TEAM_ALPHA) {
                display_val = telem->score_alpha - telem->score_beta;
            } else if (telem->team == HUD_TEAM_BETA) {
                display_val = telem->score_beta - telem->score_alpha;
            } else {
                return;
            }
            label = "Spread:";
        } else if (!telem->individual_gametype && telem->score != HUD_STAT_NOTSET) {
            display_val = telem->score;
            label = "Points:";
        } else {
            return;
        }

        float fg[4], bg[4];
        EvalWidgetColors(w, telem, fg, bg);
        DrawWidgetChrome(host, w, vp, bg);

        const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
        if (inner.w <= 0 || inner.h <= 0) {
            return;
        }

        const int cy = inner.y + inner.h / 2;
        DrawStyledText(host, w, vp, inner.x, cy, HUD_ALIGN_LEFT_MIDDLE, label, fg);

        qfontface_s *font = HudAcquireWidgetFont(host, w, vp, false);
        int label_w = 0;
        if (host->StrWidth && font) {
            label_w = static_cast<int>(host->StrWidth(label, font, 0, 0));
        } else {
            label_w = static_cast<int>(std::strlen(label)) * HudScaleFontPx(vp, w->style.font_size) * 3 / 5;
        }
        const int gap_px = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));
        const int val_x = inner.x + label_w + gap_px;

        if (w->style.numeric_sprites) {
            const int digit_px = (w->param_float[1] > 0.0f)
                ? (std::max)(1, HudSafeRoundInt(w->param_float[1] * vp->unit_px))
                : inner.h;
            DrawSbNumsFixed(host, w, vp, val_x, cy, HUD_ALIGN_LEFT_MIDDLE, digit_px, display_val, fg);
        } else {
            char vbuf[24];
            std::snprintf(vbuf, sizeof(vbuf), "%d", display_val);
            DrawStyledText(host, w, vp, val_x, cy, HUD_ALIGN_LEFT_MIDDLE, vbuf, fg);
        }
        return;
    }

    if (telem->team_based || telem->score == HUD_STAT_NOTSET) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    float score_col[4];
    CopyColor4(score_col, fg);
    if (telem->score < 0 && w->style.num_rules == 0) {
        score_col[0] = 1.0f;
        score_col[1] = 0.2f;
        score_col[2] = 0.2f;
    }

    char sbuf[16];
    std::snprintf(sbuf, sizeof(sbuf), "%d", telem->score);
    const int cy = inner.y + inner.h / 2;

    if (w->style.show_label) {
        if (w->style.numeric_sprites) {
            const int num_w = inner.w / 2;
            DrawStyledText(host, w, vp, inner.x, cy, HUD_ALIGN_LEFT_MIDDLE, "Points:", fg);
            DrawSbNums(host, w, vp, inner.x + inner.w - num_w, inner.y, num_w, inner.h, HUD_ALIGN_RIGHT_MIDDLE, telem->score, score_col);
        } else {
            char full_buf[32];
            std::snprintf(full_buf, sizeof(full_buf), "Points: %d", telem->score);
            const int align = AlignMiddleForTextAlign(w->style.text_align);
            const int tx = AnchorXForTextAlign(inner, w->style.text_align);
            DrawStyledText(host, w, vp, tx, cy, align, full_buf, score_col);
        }
    } else {
        if (w->style.numeric_sprites) {
            const int align = AlignMiddleForTextAlign(w->style.text_align);
            DrawSbNums(host, w, vp, inner.x, inner.y, inner.w, inner.h, align, telem->score, score_col);
        } else {
            const int align = AlignMiddleForTextAlign(w->style.text_align);
            const int tx = AnchorXForTextAlign(inner, w->style.text_align);
            DrawStyledText(host, w, vp, tx, cy, align, sbuf, score_col);
        }
    }
}

void DrawPowerupsWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->race) {
        return;
    }

    struct powerup_item_t {
        const char *icon;
        int time_sec;
        bool hide_timer;
    };

    powerup_item_t items[3];
    int count = 0;

    if (telem->powerup_quad > 0) {
        items[count].icon = "gfx/hud/icons/powerup/quad";
        items[count].time_sec = telem->powerup_quad;
        items[count].hide_timer = false;
        ++count;
    }
    if (telem->powerup_shell > 0) {
        items[count].icon = "gfx/hud/icons/powerup/warshell";
        items[count].time_sec = telem->powerup_shell;
        items[count].hide_timer = telem->instagib;
        ++count;
    }
    if (telem->powerup_regen > 0) {
        items[count].icon = "gfx/hud/icons/powerup/regen";
        items[count].time_sec = telem->powerup_regen;
        items[count].hide_timer = false;
        ++count;
    }

    if (count == 0) {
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

    const bool vertical = (w->style.layout_dir != 0);
    const int step = item_px + gap_px;
    const int span = count * item_px + (count - 1) * gap_px;

    const int start_x = inner.x + (vertical ? ((inner.w - item_px) / 2) : ((inner.w - span) / 2));
    const int start_y = inner.y + (vertical ? ((inner.h - span) / 2) : ((inner.h - item_px) / 2));

    for (int i = 0; i < count; ++i) {
        const int ix = vertical ? start_x : (start_x + i * step);
        const int iy = vertical ? (start_y + i * step) : start_y;

        if (w->style.show_icon) {
            shader_s *sh = RegisterPicCached(host, items[i].icon);
            if (sh) {
                HudDrawIcon(host, ix, iy, item_px, item_px, sh, fg);
            }
        }

        if (w->style.show_value && !items[i].hide_timer) {
            const int num_h = (std::max)(8, item_px / 2);
            if (w->style.numeric_sprites) {
                DrawSbNums(host, w, vp, ix, iy + (item_px - num_h) / 2, item_px, num_h,
                           HUD_ALIGN_CENTER_MIDDLE, items[i].time_sec, fg);
            } else {
                char tbuf[16];
                std::snprintf(tbuf, sizeof(tbuf), "%d", items[i].time_sec);
                DrawStyledText(host, w, vp, ix + item_px / 2, iy + item_px / 2, HUD_ALIGN_CENTER_MIDDLE, tbuf, fg);
            }
        }
    }
}

void DrawPickupWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->show_pickup == 0 || telem->pickup_item == 0) {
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
    const int cy = inner.y + inner.h / 2;
    const int gap_px = (std::max)(2, HudSafeRoundInt(2.0f * vp->unit_px));

    if (w->style.show_icon) {
        shader_s *icon_sh = (telem->pickup_icon[0] != '\0') ? RegisterPicCached(host, telem->pickup_icon) : nullptr;
        int icon_px = inner.h;
        if (w->style.icon_size > 0.0f) {
            icon_px = (std::min)(inner.h, (std::max)(1, HudSafeRoundInt(w->style.icon_size * vp->unit_px)));
        }
        icon_px = (std::min)(icon_px, cur_w);
        if (icon_sh && icon_px > 0) {
            HudDrawIcon(host, cur_x, inner.y + (inner.h - icon_px) / 2, icon_px, icon_px, icon_sh, fg);
            cur_x += icon_px + gap_px;
            cur_w = (std::max)(0, cur_w - (icon_px + gap_px));
        } else {
            DrawStyledText(host, w, vp, cur_x, cy, HUD_ALIGN_LEFT_MIDDLE, "+", fg);
            const int plus_adv = (std::max)(6, HudSafeRoundInt(5.0f * vp->unit_px));
            cur_x += plus_adv;
            cur_w = (std::max)(0, cur_w - plus_adv);
        }
    }

    if (cur_w > 0 && telem->pickup_name[0] != '\0') {
        hud_inner_rect_t tr = { cur_x, inner.y, cur_w, inner.h };
        const int align = AlignMiddleForTextAlign(w->style.text_align);
        const int tx = AnchorXForTextAlign(tr, w->style.text_align);
        if (w->style.show_label) {
            const int ms = (telem->clock_ms > 0) ? telem->clock_ms : 0;
            const int minutes = ms / 60000;
            const int seconds = (ms / 1000) % 60;
            char full[128];
            std::snprintf(full, sizeof(full), "%02d:%02d  %s", minutes, seconds, telem->pickup_name);
            DrawStyledText(host, w, vp, tx, cy, align, full, fg);
        } else {
            DrawStyledText(host, w, vp, tx, cy, align, telem->pickup_name, fg);
        }
    }
}

void DrawStunnedWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->stunned == 0) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);
    DrawWidgetChrome(host, w, vp, bg);

    const hud_inner_rect_t inner = ComputeInnerRect(w, vp);
    if (inner.w <= 0 || inner.h <= 0) {
        return;
    }

    const int align = AlignMiddleForTextAlign(w->style.text_align);
    const int tx = AnchorXForTextAlign(inner, w->style.text_align);
    DrawStyledText(host, w, vp, tx, inner.y + inner.h / 2, align, "STUNNED", fg);
}

void DrawDamageIndicatorWidget(const hud_host_t *host, hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    (void)vp;
    shader_s *dmg_sh = RegisterPicCached(host, "gfx/hud/damage");
    if (!dmg_sh) {
        return;
    }

    float fg[4], bg[4];
    EvalWidgetColors(w, telem, fg, bg);

    const int x = w->resolved_x;
    const int y = w->resolved_y;
    const int width = w->resolved_w;
    const int height = w->resolved_h;
    if (width <= 0 || height <= 0) {
        return;
    }

    const int edge_h = (std::max)(1, (std::min)(height / 3, HudSafeRoundInt(30.0f * vp->unit_px)));
    const int edge_w = (std::max)(1, (std::min)(width / 3, HudSafeRoundInt(30.0f * vp->unit_px)));

    // 0 = top
    if (telem->damage_dir[0] > 0.0f) {
        const float col[4] = { fg[0], fg[1], fg[2], Clamp01(fg[3] * Clamp01(telem->damage_dir[0])) };
        const int span = (std::min)(width, edge_h * 4);
        const int sx = x + (width - span) / 2;
        const int s1 = span * 3 / 8;
        const int s2 = span - 2 * s1;
        HudDrawSubIcon(host, sx, y, s1, edge_h, 0.0f, 0.0f, 0.5f, 1.0f, dmg_sh, col);
        HudDrawSubIcon(host, sx + s1, y, s2, edge_h, 0.5f, 0.0f, 0.5f, 1.0f, dmg_sh, col);
        HudDrawSubIcon(host, sx + s1 + s2, y, s1, edge_h, 0.5f, 0.0f, 1.0f, 1.0f, dmg_sh, col);
    }

    // 1 = right
    if (telem->damage_dir[1] > 0.0f) {
        const float col[4] = { fg[0], fg[1], fg[2], Clamp01(fg[3] * Clamp01(telem->damage_dir[1])) };
        const int span = (std::min)(height, edge_w * 4);
        const int sy = y + (height - span) / 2;
        HudDrawRotatedIcon(host, x + width - edge_w, sy, edge_w, span, -90.0f, dmg_sh, col);
    }

    // 2 = bottom
    if (telem->damage_dir[2] > 0.0f) {
        const float col[4] = { fg[0], fg[1], fg[2], Clamp01(fg[3] * Clamp01(telem->damage_dir[2])) };
        const int span = (std::min)(width, edge_h * 4);
        const int sx = x + (width - span) / 2;
        const int sy = y + height - edge_h;
        const int s1 = span * 3 / 8;
        const int s2 = span - 2 * s1;
        HudDrawSubIcon(host, sx, sy, s1, edge_h, 0.0f, 1.0f, 0.5f, 0.0f, dmg_sh, col);
        HudDrawSubIcon(host, sx + s1, sy, s2, edge_h, 0.5f, 1.0f, 0.5f, 0.0f, dmg_sh, col);
        HudDrawSubIcon(host, sx + s1 + s2, sy, s1, edge_h, 0.5f, 1.0f, 1.0f, 0.0f, dmg_sh, col);
    }

    // 3 = left
    if (telem->damage_dir[3] > 0.0f) {
        const float col[4] = { fg[0], fg[1], fg[2], Clamp01(fg[3] * Clamp01(telem->damage_dir[3])) };
        const int span = (std::min)(height, edge_w * 4);
        const int sy = y + (height - span) / 2;
        HudDrawRotatedIcon(host, x, sy, edge_w, span, 90.0f, dmg_sh, col);
    }
}

void DrawCrosshairPass(const hud_host_t *host, const hud_viewport_t *vp, const char *font_family,
                       int idx, int size, const float color[4], int cx, int cy)
{
    if (!host || !vp || !color || idx < 1 || idx > 26 || size <= 0 ||
        !std::isfinite(color[0]) || !std::isfinite(color[1]) ||
        !std::isfinite(color[2]) || !std::isfinite(color[3]) ||
        !(color[3] > 0.0f)) {
        return;
    }

    const int clamped_size = (size > 512) ? 512 : size;
    int px = HudSafeRoundInt(std::ceil(static_cast<float>(clamped_size) * 0.6f * vp->unit_px)) | 1;
    if (px < 1) {
        px = 1;
    }

    const char *family = (font_family && font_family[0] != '\0') ? font_family : "Warsow Crosshairs";
    const wchar_t outline_ch = static_cast<wchar_t>('A' - 1 + idx);
    const wchar_t fg_ch = static_cast<wchar_t>('a' - 1 + idx);

    float black[4] = { 0.0f, 0.0f, 0.0f, color[3] };
    float fg_mut[4] = { color[0], color[1], color[2], color[3] };

    auto lookupCrosshairFont = [&](bool is_special) -> qfontface_s * {
        for (int i = 0; i < 4; ++i) {
            const hud_crosshair_font_entry_t &e = s_crosshair_font_cache[i];
            if (e.font != nullptr &&
                e.host == host &&
                e.user == host->user &&
                e.is_special == is_special &&
                e.reg_special == host->RegisterSpecialFont &&
                e.reg_font == host->RegisterFont &&
                e.px == px &&
                std::strcmp(e.family, family) == 0) {
                return e.font;
            }
        }
        return nullptr;
    };

    auto storeCrosshairFont = [&](bool is_special, qfontface_s *font) {
        if (!font || std::strlen(family) >= sizeof(s_crosshair_font_cache[0].family)) {
            return;
        }
        int slot = -1;
        for (int i = 0; i < 4; ++i) {
            if (s_crosshair_font_cache[i].font == nullptr) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            slot = s_crosshair_font_next & 3;
            ++s_crosshair_font_next;
        }
        hud_crosshair_font_entry_t &e = s_crosshair_font_cache[slot];
        e.host = host;
        e.user = host->user;
        e.is_special = is_special;
        e.reg_special = host->RegisterSpecialFont;
        e.reg_font = host->RegisterFont;
        e.px = px;
        CopyCacheStr(e.family, sizeof(e.family), family);
        e.font = font;
    };

    if (host->RegisterSpecialFont && host->DrawRawChar) {
        qfontface_s *font = lookupCrosshairFont(true);
        if (!font) {
            font = host->RegisterSpecialFont(family, HUD_FONT_NORMAL, static_cast<unsigned int>(px));
            if (!font) {
                font = host->RegisterSpecialFont("Warsow Crosshairs", HUD_FONT_NORMAL, static_cast<unsigned int>(px));
            }
            storeCrosshairFont(true, font);
        }
        if (font) {
            const int draw_x = cx - px / 2;
            const int draw_y = cy - px / 2;
            host->DrawRawChar(draw_x, draw_y, outline_ch, font, black);
            host->DrawRawChar(draw_x, draw_y, fg_ch, font, fg_mut);
            return;
        }
    }

    if (host->RegisterFont && host->DrawString) {
        qfontface_s *font = lookupCrosshairFont(false);
        if (!font) {
            font = host->RegisterFont(family, HUD_FONT_NORMAL, static_cast<unsigned int>(px));
            if (!font) {
                font = host->RegisterFont("Warsow Crosshairs", HUD_FONT_NORMAL, static_cast<unsigned int>(px));
            }
            storeCrosshairFont(false, font);
        }
        if (font) {
            char s_outline[2] = { static_cast<char>('A' - 1 + idx), '\0' };
            char s_fg[2] = { static_cast<char>('a' - 1 + idx), '\0' };
            host->DrawString(cx, cy, HUD_ALIGN_CENTER_MIDDLE, s_outline, font, black, 0);
            host->DrawString(cx, cy, HUD_ALIGN_CENTER_MIDDLE, s_fg, font, fg_mut, 0);
        }
    }
}

void DrawCrosshairWidget(const hud_host_t *host, const hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (telem->scoreboard_shown || telem->weapon == HUD_WEAP_NONE) {
        return;
    }

    const int cx = w->resolved_x + w->resolved_w / 2;
    const int cy = w->resolved_y + w->resolved_h / 2;

    if (telem->crosshair_is_strong &&
        telem->crosshair_strong_index > 0 &&
        telem->crosshair_strong_size > 0) {
        DrawCrosshairPass(host, vp, telem->crosshair_font,
                          telem->crosshair_strong_index, telem->crosshair_strong_size,
                          telem->crosshair_strong_color, cx, cy);
    }

    if (telem->crosshair_index > 0 && telem->crosshair_size > 0) {
        DrawCrosshairPass(host, vp, telem->crosshair_font,
                          telem->crosshair_index, telem->crosshair_size,
                          telem->crosshair_color, cx, cy);
    }
}

void DrawZoomWidget(const hud_host_t *host, const hud_widget_t *w, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    (void)vp;
    if (!telem->zoomed || telem->show_zoom_effect <= 0 || w->resolved_w <= 0 || w->resolved_h <= 0) {
        return;
    }

    const char *shader_name = (w->param_str[0] != '\0') ? w->param_str : "gfx/hud/zoom";
    shader_s *sh = RegisterPicCached(host, shader_name);
    if (!sh) {
        return;
    }

    float fg[4] = {
        w->style.fg_color[0],
        w->style.fg_color[1],
        w->style.fg_color[2],
        w->style.fg_color[3]
    };
    if (w->style.use_team_color) {
        fg[0] = telem->team_color[0];
        fg[1] = telem->team_color[1];
        fg[2] = telem->team_color[2];
    }
    if (fg[3] <= 0.0f) {
        return;
    }

    const int aspect_w = static_cast<int>(std::floor(static_cast<float>(w->resolved_h) * (16.0f / 9.0f) + 0.5f));
    const int draw_w = (w->resolved_w >= aspect_w) ? w->resolved_w : aspect_w;
    const int draw_x = w->resolved_x + (w->resolved_w - draw_w) / 2;

    const bool scissored = HudPushScissor(host, w->resolved_x, w->resolved_y, w->resolved_w, w->resolved_h);
    HudDrawIcon(host, draw_x, w->resolved_y, draw_w, w->resolved_h, sh, fg);
    if (scissored) {
        HudPopScissor(host);
    }
}

} // namespace

void HudSetInfoWidgetRenderer(hud_draw_info_widget_fn fn)
{
    s_info_renderer = fn;
}

void HudInvalidateShaderCache(void)
{
    s_shader_cache.count = 0;
    s_shader_cache.host = nullptr;
    s_shader_cache.user = nullptr;
    s_shader_cache.register_pic = nullptr;
    HudInvalidateInfoShaderCache();
}

void HudInvalidateFontCache(hud_profile_t *profile)
{
    InvalidateStaticFontCaches();
    HudInvalidateShaderCache();

    if (!profile) {
        return;
    }

    const int count = (profile->num_widgets < 0)
        ? 0
        : ((profile->num_widgets > HUD_MAX_WIDGETS) ? HUD_MAX_WIDGETS : profile->num_widgets);

    for (int i = 0; i < count; ++i) {
        profile->widgets[i].cached_font = nullptr;
        profile->widgets[i].cached_font_px = 0;
        profile->widgets[i].cached_font_epoch = 0;
        profile->widgets[i].cached_font_key = 0;
    }
}

qfontface_s *HudAcquireWidgetFont(const hud_host_t *host, hud_widget_t *w,
                                  const hud_viewport_t *vp, bool special_font)
{
    if (!host || !w || !vp) {
        return nullptr;
    }

    const int px = HudScaleFontPx(vp, w->style.font_size);
    const char *raw_family = w->style.font_family;
    const bool is_sys = (raw_family[0] == '\0' || StrCaseEq(raw_family, "con_fontSystem"));
    const bool is_mono = (!is_sys && StrCaseEq(raw_family, "con_fontSystemMono"));

    const char *family = raw_family;
    std::uint32_t expected_epoch = 0;

    if (is_sys) {
        const char *cvar_fam = host->CvarString ? host->CvarString("con_fontSystemFamily") : nullptr;
        family = (cvar_fam && cvar_fam[0] != '\0') ? cvar_fam : "Droid Sans";
        if (!s_sys_font_tracker.has_sys ||
            s_sys_font_tracker.sys_host != host ||
            s_sys_font_tracker.sys_user != host->user ||
            s_sys_font_tracker.sys_cvar_fn != host->CvarString ||
            std::strcmp(s_sys_font_tracker.sys_family, family) != 0) {
            s_sys_font_tracker.sys_host = host;
            s_sys_font_tracker.sys_user = host->user;
            s_sys_font_tracker.sys_cvar_fn = host->CvarString;
            s_sys_font_tracker.has_sys = true;
            CopyCacheStr(s_sys_font_tracker.sys_family, sizeof(s_sys_font_tracker.sys_family), family);
            ++s_sys_font_epoch;
            if (s_sys_font_epoch == 0) {
                s_sys_font_epoch = 1;
            }
        }
        expected_epoch = s_sys_font_epoch;
    } else if (is_mono) {
        const char *cvar_fam = host->CvarString ? host->CvarString("con_fontSystemMonoFamily") : nullptr;
        family = (cvar_fam && cvar_fam[0] != '\0') ? cvar_fam : "Droid Sans Mono";
        if (!s_sys_font_tracker.has_mono ||
            s_sys_font_tracker.mono_host != host ||
            s_sys_font_tracker.mono_user != host->user ||
            s_sys_font_tracker.mono_cvar_fn != host->CvarString ||
            std::strcmp(s_sys_font_tracker.mono_family, family) != 0) {
            s_sys_font_tracker.mono_host = host;
            s_sys_font_tracker.mono_user = host->user;
            s_sys_font_tracker.mono_cvar_fn = host->CvarString;
            s_sys_font_tracker.has_mono = true;
            CopyCacheStr(s_sys_font_tracker.mono_family, sizeof(s_sys_font_tracker.mono_family), family);
            ++s_mono_font_epoch;
            if (s_mono_font_epoch == 0) {
                s_mono_font_epoch = 1;
            }
        }
        expected_epoch = s_mono_font_epoch;
    }

    std::uint64_t key = 14695981039346656037ULL;
    key = Fnv1aUpdateBytes(key, &host, sizeof(host));
    key = Fnv1aUpdateBytes(key, &host->RegisterFont, sizeof(host->RegisterFont));
    key = Fnv1aUpdateBytes(key, &host->RegisterSpecialFont, sizeof(host->RegisterSpecialFont));
    key = Fnv1aUpdateCString(key, raw_family);
    key = Fnv1aUpdateCString(key, family);
    key = Fnv1aUpdateBytes(key, &w->style.font_style, sizeof(w->style.font_style));
    const std::uint8_t sp_flag = special_font ? 1u : 0u;
    key = Fnv1aUpdateBytes(key, &sp_flag, sizeof(sp_flag));

    if (w->cached_font != nullptr && w->cached_font_px == px && w->cached_font_key == key &&
        ((!is_sys && !is_mono) || w->cached_font_epoch == expected_epoch)) {
        return w->cached_font;
    }

    qfontface_s *font = nullptr;
    if (special_font && host->RegisterSpecialFont) {
        font = host->RegisterSpecialFont(family, static_cast<int>(w->style.font_style), static_cast<unsigned int>(px));
    }
    if (!font && host->RegisterFont) {
        font = host->RegisterFont(family, static_cast<int>(w->style.font_style), static_cast<unsigned int>(px));
    }

    w->cached_font = font;
    w->cached_font_px = px;
    w->cached_font_epoch = expected_epoch;
    w->cached_font_key = key;
    return font;
}

void HudLayoutProfile(hud_profile_t *profile, const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!profile || !vp) {
        return;
    }

    const int count = (profile->num_widgets < 0)
        ? 0
        : ((profile->num_widgets > HUD_MAX_WIDGETS) ? HUD_MAX_WIDGETS : profile->num_widgets);
    const std::uint32_t vis_mask = telem ? HudComputeVisibilityMask(telem) : 0u;

    for (int order_i = 0; order_i < count; ++order_i) {
        const int idx = profile->eval_order[order_i];
        if (idx < 0 || idx >= count) {
            continue;
        }

        hud_widget_t *w = &profile->widgets[idx];
        if (!w->enabled) {
            w->resolved_x = 0;
            w->resolved_y = 0;
            w->resolved_w = 0;
            w->resolved_h = 0;
            w->resolved_visible = false;
            continue;
        }

        hud_rect_t parent_rect_val;
        const hud_rect_t *parent_rect = nullptr;
        if (w->parent_index >= 0 && w->parent_index < count && w->parent_index != idx) {
            const hud_widget_t &parent = profile->widgets[w->parent_index];
            if (parent.enabled) {
                parent_rect_val.x = parent.resolved_x;
                parent_rect_val.y = parent.resolved_y;
                parent_rect_val.w = parent.resolved_w;
                parent_rect_val.h = parent.resolved_h;
                parent_rect = &parent_rect_val;
            }
        }

        const bool parity_center_x = (w->parent_index < 0 &&
                                      w->anchor_h == HUD_ANCHOR_CENTER &&
                                      w->pivot_h == HUD_ANCHOR_CENTER);

        const hud_rect_t rect = HudResolveRect(
            vp, parent_rect, w->use_safe_area,
            w->anchor_h, w->anchor_v, w->pivot_h, w->pivot_v,
            w->x, w->y, w->w, w->h, parity_center_x);

        w->resolved_x = rect.x;
        w->resolved_y = rect.y;
        w->resolved_w = rect.w;
        w->resolved_h = rect.h;

        bool vis = HudEvalVisibility(w, vis_mask);
        if (w->inherit_vis && w->parent_index >= 0 && w->parent_index < count) {
            if (!profile->widgets[w->parent_index].resolved_visible) {
                vis = false;
            }
        }
        w->resolved_visible = vis;
    }
}

void HudRenderWidget(const hud_host_t *host, hud_widget_t *w,
                     const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!host || !w || !vp || !telem) {
        return;
    }

    switch (w->type) {
    case HUD_W_HEALTH:
        DrawHealthWidget(host, w, vp, telem);
        break;
    case HUD_W_ARMOR:
        DrawArmorWidget(host, w, vp, telem);
        break;
    case HUD_W_EFFECTIVE_HEALTH:
        DrawEffectiveHealthWidget(host, w, vp, telem);
        break;
    case HUD_W_AMMO:
        DrawAmmoWidget(host, w, vp, telem);
        break;
    case HUD_W_AMMO_WARNING:
        DrawAmmoWarningWidget(host, w, vp, telem);
        break;
    case HUD_W_WEAPON_BAR:
        DrawWeaponBarWidget(host, w, vp, telem);
        break;
    case HUD_W_WEAPON_CROSS:
        DrawWeaponCrossWidget(host, w, vp, telem);
        break;
    case HUD_W_CLOCK:
        DrawClockWidget(host, w, vp, telem);
        break;
    case HUD_W_SCORES_TEAM:
        DrawScoresTeamWidget(host, w, vp, telem);
        break;
    case HUD_W_SCORES_INDIVIDUAL:
        DrawScoresIndividualWidget(host, w, vp, telem);
        break;
    case HUD_W_POWERUPS:
        DrawPowerupsWidget(host, w, vp, telem);
        break;
    case HUD_W_PICKUP:
        DrawPickupWidget(host, w, vp, telem);
        break;
    case HUD_W_STUNNED:
        DrawStunnedWidget(host, w, vp, telem);
        break;
    case HUD_W_DAMAGE_INDICATOR:
        DrawDamageIndicatorWidget(host, w, vp, telem);
        break;
    case HUD_W_CROSSHAIR:
        DrawCrosshairWidget(host, w, vp, telem);
        break;
    case HUD_W_ZOOM:
        DrawZoomWidget(host, w, vp, telem);
        break;
    default: {
        const hud_draw_info_widget_fn info_fn = s_info_renderer ? s_info_renderer : HudDrawInfoWidget;
        info_fn(host, w, vp, telem);
        break;
    }
    }
}

void HudRenderProfile(const hud_host_t *host, hud_profile_t *profile,
                      const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    if (!host || !profile || !vp) {
        return;
    }

    hud_telemetry_t fallback_telem;
    if (!telem) {
        HudTelemetryInit(&fallback_telem);
        telem = &fallback_telem;
    }

    const int count = (profile->num_widgets < 0)
        ? 0
        : ((profile->num_widgets > HUD_MAX_WIDGETS) ? HUD_MAX_WIDGETS : profile->num_widgets);

    for (int order_i = 0; order_i < count; ++order_i) {
        const int idx = profile->draw_order[order_i];
        if (idx < 0 || idx >= count) {
            continue;
        }

        hud_widget_t *w = &profile->widgets[idx];
        if (!w->enabled || !w->resolved_visible) {
            continue;
        }

        HudRenderWidget(host, w, vp, telem);
    }
}

void HudDrawFrame(const hud_host_t *host, hud_profile_t *profile,
                  const hud_viewport_t *vp, const hud_telemetry_t *telem)
{
    HudLayoutProfile(profile, vp, telem);
    HudRenderProfile(host, profile, vp, telem);
}
