#include "hud_editor.h"

#include "hud_coord.h"
#include "hud_draw2d.h"
#include "hud_format.h"
#include "hud_legacy_import.h"
#include "hud_telemetry.h"
#include "hud_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

static const int kUndoRingSlots = HUD_EDITOR_MAX_UNDO + 1; // 65 slots = 64 undo transitions
static const std::size_t kIoBufSize = 128u * 1024u;
static constexpr int HUD_MAX_POLY_VERTS = 128;

static const int kGridPow2Count = 7;
static const float kGridPow2Steps[kGridPow2Count] = { 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f };
static const char *const kGridPow2Labels[kGridPow2Count] = {
    "0.5 hu", "1 hu", "2 hu", "4 hu", "8 hu", "16 hu", "32 hu"
};

int NearestPow2GridIndex(float hu)
{
    if (!(hu > 0.0f)) {
        return 2; // 2 hu
    }
    int best = 0;
    float best_err = 1e9f;
    const float log_hu = std::log(hu);
    for (int i = 0; i < kGridPow2Count; ++i) {
        const float err = std::fabs(log_hu - std::log(kGridPow2Steps[i]));
        if (err < best_err) {
            best_err = err;
            best = i;
        }
    }
    return best;
}

float ComputeVisualGridStepHu(float snap_hu, float unit_px, float preview_scale)
{
    float vis_hu = (snap_hu > 0.0f) ? snap_hu : 2.0f;
    const float scale = (unit_px > 0.0f && preview_scale > 0.0f) ? (unit_px * preview_scale) : 1.0f;
    while (vis_hu * scale < 10.0f && vis_hu < 64.0f) {
        vis_hu *= 2.0f;
    }
    return vis_hu;
}

void FormatGridHu(float hu, char *out, std::size_t cap)
{
    if (!out || cap == 0) return;
    if (std::fabs(hu - std::floor(hu + 0.5f)) < 0.05f) {
        std::snprintf(out, cap, "%.0fhu", (double)std::floor(hu + 0.5f));
    } else {
        std::snprintf(out, cap, "%.1fhu", (double)hu);
    }
}

enum hud_ed_drag_mode_t {
    DRAG_NONE = 0,
    DRAG_MOVE,
    DRAG_RESIZE_NW,
    DRAG_RESIZE_N,
    DRAG_RESIZE_NE,
    DRAG_RESIZE_E,
    DRAG_RESIZE_SE,
    DRAG_RESIZE_S,
    DRAG_RESIZE_SW,
    DRAG_RESIZE_W
};

enum hud_ed_cursor_t {
    CUR_ARROW = 0,
    CUR_MOVE,
    CUR_EW,
    CUR_NS,
    CUR_NWSE,
    CUR_NESW
};

enum hud_ed_dirty_action_t {
    DIRTY_ACT_NONE = 0,
    DIRTY_ACT_CLOSE,
    DIRTY_ACT_SWITCH_PROFILE
};

struct hud_ed_snap_guide_t {
    bool vertical;
    int pos_px;
    bool is_center;
};

struct hud_ed_saved_dim_t {
    hud_dim_t x, y, w, h;
};

static const float kColWorkspaceBg[4]  = { 0.055f, 0.051f, 0.071f, 1.00f };
static const float kColBackdropDark[4] = { 0.067f, 0.063f, 0.086f, 1.00f };
static const float kColBackdropMid[4]  = { 0.216f, 0.200f, 0.255f, 1.00f };
static const float kColBackdropLit[4]  = { 0.745f, 0.733f, 0.776f, 1.00f };
static const float kColCheckerA[4]     = { 0.145f, 0.137f, 0.176f, 1.00f };
static const float kColCheckerB[4]     = { 0.220f, 0.208f, 0.263f, 1.00f };
static const float kColGridMinor[4]    = { 0.180f, 0.165f, 0.235f, 0.45f };
static const float kColGridMajor[4]    = { 0.255f, 0.227f, 0.325f, 0.65f };
static const float kColToolbarBg[4]    = { 0.086f, 0.078f, 0.110f, 0.96f };
static const float kColPanelBg[4]      = { 0.094f, 0.086f, 0.122f, 0.96f };
static const float kColSectionBg[4]    = { 0.125f, 0.114f, 0.161f, 0.98f };
static const float kColPanelBorder[4]  = { 0.255f, 0.227f, 0.325f, 0.95f };
static const float kColDivider[4]      = { 0.227f, 0.200f, 0.294f, 0.85f };
static const float kColChromeFocus[4]  = { 0.486f, 0.463f, 0.569f, 1.00f };
static const float kColButtonText[4]   = { 0.600f, 0.800f, 1.000f, 1.00f };
static const float kColWarnBannerBg[4] = { 0.460f, 0.210f, 0.080f, 0.95f };
static const float kColWarnBorder[4]   = { 0.960f, 0.660f, 0.240f, 1.00f };
static const float kColInfoBannerBg[4] = { 0.145f, 0.133f, 0.184f, 0.96f };
static const float kColInfoBorder[4]   = { 0.486f, 0.463f, 0.569f, 1.00f };
static const float kColSelOutline[4]   = { 0.545f, 0.718f, 0.894f, 1.00f };
static const float kColMultiOutline[4] = { 0.440f, 0.900f, 0.620f, 0.95f };
static const float kColHoverOutline[4] = { 1.000f, 1.000f, 1.000f, 0.45f };
static const float kColHiddenOutline[4]= { 0.900f, 0.600f, 0.240f, 0.58f };
static const float kColSafeArea[4]     = { 0.545f, 0.718f, 0.894f, 0.62f };
static const float kColSnapEdge[4]     = { 0.600f, 0.800f, 1.000f, 0.92f };
static const float kColSnapCenter[4]   = { 0.922f, 0.549f, 0.541f, 0.92f };
static const float kColAnchorLine[4]   = { 0.980f, 0.800f, 0.280f, 0.55f };
static const float kColAnchorFill[4]   = { 0.980f, 0.800f, 0.280f, 0.95f };
static const float kColTextWhite[4]    = { 0.960f, 0.950f, 0.980f, 1.00f };
static const float kColTextDim[4]      = { 0.675f, 0.647f, 0.725f, 1.00f };
static const float kColErrorText[4]    = { 1.000f, 0.460f, 0.440f, 1.00f };
static const float kColOkText[4]       = { 0.440f, 0.900f, 0.600f, 1.00f };
static const float kColHandleFill[4]   = { 1.000f, 1.000f, 1.000f, 1.00f };
static const float kColHandleBorder[4] = { 0.180f, 0.300f, 0.480f, 1.00f };
static const float kColToastBg[4]      = { 0.106f, 0.094f, 0.141f, 0.97f };
static const float kColPillBg[4]       = { 0.078f, 0.071f, 0.098f, 0.94f };
static const float kColModalShade[4]   = { 0.040f, 0.035f, 0.055f, 0.66f };
static const float kColStatusBg[4]     = { 0.078f, 0.071f, 0.098f, 0.96f };
static const float kColBezelShadow[4]  = { 0.000f, 0.000f, 0.000f, 0.48f };
static const float kColBezelBorder[4]  = { 0.310f, 0.278f, 0.392f, 0.95f };

float ClampF(float v, float lo, float hi)
{
    if (!(v >= lo)) return lo;
    if (v > hi) return hi;
    return v;
}

bool IsSafeEditorProfileName(const char *raw)
{
    if (!raw || !raw[0]) return false;
    std::size_t len = 0;
    while (raw[len] != '\0') {
        const unsigned char ch = (unsigned char)raw[len];
        if (ch < 0x20u || ch == 0x7fu || ch == '/' || ch == '\\' || ch == ':') {
            return false;
        }
        ++len;
        if (len > 85u) return false;
    }
    if (std::strcmp(raw, ".") == 0 || std::strcmp(raw, "..") == 0 ||
        std::strstr(raw, "..") != nullptr) {
        return false;
    }
    return true;
}

int ClampI(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void CopyStr(char *dst, std::size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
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

bool StrIEq(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = *a;
        char cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool StrContainsI(const char *haystack, const char *needle)
{
    if (!needle || needle[0] == '\0') return true;
    if (!haystack) return false;
    const std::size_t nlen = std::strlen(needle);
    for (std::size_t i = 0; haystack[i] != '\0'; ++i) {
        bool match = true;
        for (std::size_t j = 0; j < nlen; ++j) {
            char ch = haystack[i + j];
            if (ch == '\0') { match = false; break; }
            char cn = needle[j];
            if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
            if (cn >= 'A' && cn <= 'Z') cn = (char)(cn - 'A' + 'a');
            if (ch != cn) { match = false; break; }
        }
        if (match) return true;
    }
    return false;
}

void EditorLogBridge(const char *msg, void *user)
{
    const hud_host_t *host = static_cast<const hud_host_t *>(user);
    if (host && host->Log && msg) {
        host->Log(msg, host->user);
    }
}

void AnchorCoord(const hud_rect_t &parent, hud_anchor_h_t ah, hud_anchor_v_t av,
                 float *out_x, float *out_y)
{
    float ax = (float)parent.x;
    if (ah == HUD_ANCHOR_CENTER) ax += (float)parent.w * 0.5f;
    else if (ah == HUD_ANCHOR_RIGHT) ax += (float)parent.w;

    float ay = (float)parent.y;
    if (av == HUD_ANCHOR_MIDDLE) ay += (float)parent.h * 0.5f;
    else if (av == HUD_ANCHOR_BOTTOM) ay += (float)parent.h;

    if (out_x) *out_x = ax;
    if (out_y) *out_y = ay;
}

void GetWidgetFloatParentRect(const hud_profile_t *prof, const hud_viewport_t *vp, const hud_widget_t *w,
                              float *out_x, float *out_y, float *out_w, float *out_h)
{
    if (w->parent_index >= 0 && w->parent_index < prof->num_widgets &&
        prof->widgets[w->parent_index].enabled) {
        const hud_widget_t &p = prof->widgets[w->parent_index];
        *out_x = (float)p.resolved_x;
        *out_y = (float)p.resolved_y;
        *out_w = (float)(std::max)(0, p.resolved_w);
        *out_h = (float)(std::max)(0, p.resolved_h);
    } else if (w->use_safe_area) {
        *out_x = vp->safe_x;
        *out_y = vp->safe_y;
        *out_w = vp->safe_w;
        *out_h = vp->safe_h;
    } else {
        *out_x = vp->screen_x;
        *out_y = vp->screen_y;
        *out_w = vp->screen_w;
        *out_h = vp->screen_h;
    }
}

hud_rect_t WidgetParentRect(const hud_profile_t *prof, const hud_viewport_t *vp, const hud_widget_t *w)
{
    if (w->parent_index >= 0 && w->parent_index < prof->num_widgets &&
        prof->widgets[w->parent_index].enabled) {
        const hud_widget_t &p = prof->widgets[w->parent_index];
        hud_rect_t pr = { p.resolved_x, p.resolved_y, p.resolved_w, p.resolved_h };
        return pr;
    }
    if (w->use_safe_area) {
        hud_rect_t sr = {
            (int)std::floor(vp->safe_x + 0.5f),
            (int)std::floor(vp->safe_y + 0.5f),
            (int)std::floor(vp->safe_w + 0.5f),
            (int)std::floor(vp->safe_h + 0.5f)
        };
        return sr;
    }
    hud_rect_t scr = { 0, 0, vp->vid_w, vp->vid_h };
    return scr;
}

float GetDimConvertAxisPx(const hud_profile_t *prof, const hud_viewport_t *vp,
                          const hud_widget_t &w, bool is_x_axis)
{
    const hud_rect_t pr = WidgetParentRect(prof, vp, &w);
    const float parent_px = is_x_axis ? (float)pr.w : (float)pr.h;
    if (parent_px > 0.0f) {
        return parent_px;
    }
    const float safe_axis = is_x_axis ? vp->safe_w : vp->safe_h;
    if (safe_axis > 0.0f) {
        return safe_axis;
    }
    const float vid_axis = is_x_axis ? (float)vp->vid_w : (float)vp->vid_h;
    return (vid_axis > 0.0f) ? vid_axis : 1.0f;
}

float DimValueToPx(float value, hud_unit_t unit, float unit_px, float parent_axis_px)
{
    if (!std::isfinite(value)) return 0.0f;
    if (unit == HUD_UNIT_PX) return value;
    if (unit == HUD_UNIT_PCT) return (value * 0.01f) * parent_axis_px;
    return value * unit_px;
}

float PixelsToDimDelta(float delta_px, hud_unit_t unit, float unit_px, float parent_axis_px)
{
    if (unit == HUD_UNIT_PX) {
        return delta_px;
    }
    if (unit == HUD_UNIT_PCT) {
        const float denom = (parent_axis_px > 1.0f) ? parent_axis_px : 1.0f;
        return (delta_px / denom) * 100.0f;
    }
    const float denom = (unit_px > 1e-4f) ? unit_px : 1.0f;
    return delta_px / denom;
}

bool IsDescendantOf(const hud_profile_t *prof, int candidate_idx, int ancestor_idx)
{
    if (!prof || candidate_idx < 0 || ancestor_idx < 0) return false;
    int cur = candidate_idx;
    for (int guard = 0; guard < HUD_MAX_WIDGETS && cur >= 0 && cur < prof->num_widgets; ++guard) {
        if (cur == ancestor_idx) return true;
        cur = prof->widgets[cur].parent_index;
    }
    return false;
}

bool IsFullScreenOverlay(const hud_widget_t &w, int vid_w, int vid_h)
{
    if (vid_w <= 0 || vid_h <= 0) return false;
    return (w.resolved_w >= (int)(vid_w * 0.90f) && w.resolved_h >= (int)(vid_h * 0.90f));
}

void HandleCanvasCoords(const hud_widget_t &w, int handle_idx, float *out_cx, float *out_cy)
{
    const float x0 = (float)w.resolved_x;
    const float xm = (float)w.resolved_x + (float)w.resolved_w * 0.5f;
    const float x1 = (float)(w.resolved_x + w.resolved_w);
    const float y0 = (float)w.resolved_y;
    const float ym = (float)w.resolved_y + (float)w.resolved_h * 0.5f;
    const float y1 = (float)(w.resolved_y + w.resolved_h);

    float cx = x0, cy = y0;
    switch (handle_idx) {
    case 0: cx = x0; cy = y0; break;
    case 1: cx = xm; cy = y0; break;
    case 2: cx = x1; cy = y0; break;
    case 3: cx = x1; cy = ym; break;
    case 4: cx = x1; cy = y1; break;
    case 5: cx = xm; cy = y1; break;
    case 6: cx = x0; cy = y1; break;
    case 7: cx = x0; cy = ym; break;
    default: break;
    }
    if (out_cx) *out_cx = cx;
    if (out_cy) *out_cy = cy;
}

hud_ed_cursor_t CursorForHandle(int handle_idx)
{
    switch (handle_idx) {
    case 0: case 4: return CUR_NWSE;
    case 2: case 6: return CUR_NESW;
    case 1: case 5: return CUR_NS;
    case 3: case 7: return CUR_EW;
    default:        return CUR_ARROW;
    }
}

void DrawSoftwareCursor(const hud_host_t *host, int mx, int my, hud_ed_cursor_t cur)
{
    if (!host) return;
    const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const float black[4] = { 0.0f, 0.0f, 0.0f, 0.95f };

    if (cur == CUR_ARROW) {
        const float verts[4][4] = {
            { (float)mx,        (float)my,        0.0f, 1.0f },
            { (float)(mx + 12), (float)(my + 11), 0.0f, 1.0f },
            { (float)(mx + 5),  (float)(my + 11), 0.0f, 1.0f },
            { (float)mx,        (float)(my + 16), 0.0f, 1.0f }
        };
        const float st[4][2] = { {0,0}, {1,0}, {1,1}, {0,1} };
        const std::uint8_t col_w[4][4] = {
            {255,255,255,255}, {255,255,255,255}, {255,255,255,255}, {255,255,255,255}
        };
        const unsigned short elems[6] = { 0, 1, 2, 0, 2, 3 };
        if (host->DrawPoly2D && host->WhiteShader) {
            host->DrawPoly2D(4, verts, st, col_w, 6, elems, host->WhiteShader());
        } else {
            HudDrawRect(host, mx, my, 8, 12, white);
        }
        HudDrawLine(host, (float)mx, (float)my, (float)(mx + 12), (float)(my + 11), 1.5f, black);
        HudDrawLine(host, (float)(mx + 12), (float)(my + 11), (float)(mx + 5), (float)(my + 11), 1.5f, black);
        HudDrawLine(host, (float)(mx + 5), (float)(my + 11), (float)mx, (float)(my + 16), 1.5f, black);
        HudDrawLine(host, (float)mx, (float)(my + 16), (float)mx, (float)my, 1.5f, black);
        return;
    }

    if (cur == CUR_MOVE) {
        HudDrawLine(host, (float)(mx - 8), (float)my, (float)(mx + 8), (float)my, 3.0f, black);
        HudDrawLine(host, (float)mx, (float)(my - 8), (float)mx, (float)(my + 8), 3.0f, black);
        HudDrawLine(host, (float)(mx - 7), (float)my, (float)(mx + 7), (float)my, 1.5f, white);
        HudDrawLine(host, (float)mx, (float)(my - 7), (float)mx, (float)(my + 7), 1.5f, white);
        return;
    }

    float dx = 0.0f, dy = 0.0f;
    if (cur == CUR_EW)        { dx = 8.0f; dy = 0.0f; }
    else if (cur == CUR_NS)   { dx = 0.0f; dy = 8.0f; }
    else if (cur == CUR_NWSE) { dx = 6.0f; dy = 6.0f; }
    else                      { dx = 6.0f; dy = -6.0f; }

    HudDrawLine(host, (float)mx - dx, (float)my - dy, (float)mx + dx, (float)my + dy, 3.5f, black);
    HudDrawLine(host, (float)mx - dx, (float)my - dy, (float)mx + dx, (float)my + dy, 1.8f, white);
}

void MakeUniqueWidgetId(const hud_profile_t *prof, const char *base, char *out_id, std::size_t cap)
{
    for (int suffix = 1; suffix < 999; ++suffix) {
        char cand[48];
        if (suffix == 1) {
            std::snprintf(cand, sizeof(cand), "%s", base ? base : "widget");
        } else {
            std::snprintf(cand, sizeof(cand), "%s_%d", base ? base : "widget", suffix);
        }
        bool exists = false;
        for (int i = 0; i < prof->num_widgets; ++i) {
            if (StrIEq(prof->widgets[i].id, cand)) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            CopyStr(out_id, cap, cand);
            return;
        }
    }
    CopyStr(out_id, cap, "widget_new");
}

bool WidgetUsesText(hud_widget_type_t t)
{
    switch (t) {
    case HUD_W_MINIMAP:
    case HUD_W_DAMAGE_INDICATOR:
    case HUD_W_CROSSHAIR:
    case HUD_W_CUSTOM_ICON:
    case HUD_W_ZOOM:
    case HUD_W_KEYSTATE:
    case HUD_W_NET_ICON:
    case HUD_W_STRAFE:
        return false;
    default:
        return true;
    }
}

bool WidgetUsesBar(hud_widget_type_t t)
{
    return (t == HUD_W_HEALTH || t == HUD_W_ARMOR || t == HUD_W_EFFECTIVE_HEALTH ||
            t == HUD_W_AMMO || t == HUD_W_SPEED || t == HUD_W_CUSTOM_BAR || t == HUD_W_DOWNLOAD);
}

bool WidgetUsesListLayout(hud_widget_type_t t)
{
    return (t == HUD_W_WEAPON_BAR || t == HUD_W_WEAPON_CROSS || t == HUD_W_ITEM_TIMERS ||
            t == HUD_W_POWERUPS || t == HUD_W_OBITUARIES || t == HUD_W_VOICES ||
            t == HUD_W_CHAT || t == HUD_W_AWARDS || t == HUD_W_TEAM_INFO ||
            t == HUD_W_TEAM_STATUS || t == HUD_W_RACE_TIMERS || t == HUD_W_TEAMMATES);
}

bool WidgetSupportsNumericSprites(hud_widget_type_t t)
{
    return (t == HUD_W_HEALTH || t == HUD_W_ARMOR || t == HUD_W_EFFECTIVE_HEALTH ||
            t == HUD_W_AMMO || t == HUD_W_WEAPON_BAR || t == HUD_W_WEAPON_CROSS ||
            t == HUD_W_SCORES_TEAM || t == HUD_W_SCORES_INDIVIDUAL ||
            t == HUD_W_POWERUPS || t == HUD_W_ITEM_TIMERS ||
            t == HUD_W_SPEED || t == HUD_W_FPS);
}

bool EvalSingleColorRuleMatch(const hud_color_rule_t &r, const hud_telemetry_t *telem)
{
    if (!telem || !std::isfinite(r.threshold)) return false;
    float val = 0.0f;
    switch (r.stat_id) {
    case HUD_STAT_HEALTH:      val = (float)telem->health; break;
    case HUD_STAT_ARMOR:       val = (float)telem->armor; break;
    case HUD_STAT_AMMO:        val = (float)telem->ammo; break;
    case HUD_STAT_AMMO_LOW:    val = (telem->ammo > 0 && telem->ammo < telem->ammo_low) ? 1.0f : 0.0f; break;
    case HUD_STAT_PICKUP_ITEM: val = (telem->show_pickup > 0) ? (float)telem->pickup_item : 0.0f; break;
    case HUD_STAT_SPEED:       val = (float)telem->speed; break;
    case HUD_STAT_SCORE:       val = (float)telem->score; break;
    case HUD_STAT_EFFECTIVE_HEALTH: {
        const int ehp = HudComputeEffectiveHealth(telem);
        if (ehp == HUD_STAT_NOTSET) return false;
        val = (float)ehp;
        break;
    }
    default:                   return false;
    }
    if (!std::isfinite(val)) return false;
    const bool eq = std::fabs(val - r.threshold) <= 1e-5f;
    switch (r.op) {
    case RULE_LT: return val < r.threshold;
    case RULE_LE: return val <= r.threshold;
    case RULE_GT: return val > r.threshold;
    case RULE_GE: return val >= r.threshold;
    case RULE_EQ: return eq;
    case RULE_NE: return !eq;
    default:      return false;
    }
}

void EvalActiveRuleOverrides(const hud_widget_t *w, const hud_telemetry_t *telem,
                             int *out_fg_rule, int *out_bg_rule)
{
    int fg_r = 0;
    int bg_r = 0;
    if (w && telem) {
        for (int i = 0; i < (int)w->style.num_rules && i < HUD_MAX_RULES; ++i) {
            const hud_color_rule_t &r = w->style.rules[i];
            if (EvalSingleColorRuleMatch(r, telem)) {
                if (r.override_fg) fg_r = i + 1;
                if (r.override_bg) bg_r = i + 1;
            }
        }
    }
    if (out_fg_rule) *out_fg_rule = fg_r;
    if (out_bg_rule) *out_bg_rule = bg_r;
}

} // namespace

struct hud_editor_t {
    hud_host_t host;
    hud_host_t preview_host; // persistent member so RegisterPicCached key never churns
    hud_editor_on_save_fn on_save;
    void *on_save_user;
    bool is_spec_slot;
    bool loaded_as_template;
    bool loaded_not_found;

    hud_profile_t profile;
    hud_profile_t saved_profile;

    // 64-step circular undo/redo ring buffer (65 slots = 64 transitions)
    hud_profile_t history[kUndoRingSlots];
    int history_rev[kUndoRingSlots];
    int history_head;
    int undo_avail;
    int redo_avail;
    int next_rev;
    int saved_rev;
    bool dirty;

    char current_file_base[64];
    bool in_live_match;
    bool close_requested;

    // Mock telemetry & viewport
    hud_telemetry_t telemetry;
    hud_telemetry_t full_preview_telem;
    hud_mock_preset_t mock_preset;
    hud_viewport_t viewport;
    int last_vid_w;
    int last_vid_h;

    // Workspace Fit / Zoom / Pan
    bool fit_mode;
    bool fit_mode_explicit;
    bool fit_mode_initialized;
    float canvas_zoom;
    float canvas_pan_x;
    float canvas_pan_y;
    hud_rect_t canvas_box;
    float preview_origin_x;
    float preview_origin_y;
    float preview_scale;
    float last_preview_scale;

    bool space_down;
    bool mmouse_down;
    bool mmouse_pressed;
    bool pan_active;
    bool pan_via_mouse3;
    int pan_start_mx;
    int pan_start_my;
    float pan_start_x;
    float pan_start_y;

    // Clean preview & Backdrop tester
    bool clean_preview;
    int backdrop_mode; // 0=Dark, 1=Mid, 2=Light, 3=Checker
    float ingame_dim;

    // UI context & fonts
    hud_ui_ctx_t ui;
    qfontface_s *ui_font;
    qfontface_s *ui_font_bold;
    int ui_font_px;

    // Selection & canvas interaction
    bool selected[HUD_MAX_WIDGETS];
    int primary_sel;
    int hovered_widget;
    hud_ed_drag_mode_t drag_mode;
    float drag_start_cx;
    float drag_start_cy;
    hud_ed_saved_dim_t drag_orig[HUD_MAX_WIDGETS];
    hud_rect_t drag_orig_rect;
    bool drag_dirty;
    hud_ed_cursor_t cursor_shape;

    // Marquee box selection
    bool marquee_active;
    bool marquee_additive;
    float marquee_start_cx;
    float marquee_start_cy;
    float marquee_cur_cx;
    float marquee_cur_cy;

    // Snap guides active during drag
    hud_ed_snap_guide_t snap_guides[4];
    int num_snap_guides;

    // Panel & view toggles
    bool panel_dock_right;
    bool panel_collapsed;
    bool show_grid;
    bool show_safe_area;
    bool show_hidden_widgets;

    // Outliner & Tabbed Inspector state
    int inspector_tab; // 0=Widget, 1=Theme, 2=Profile
    float outliner_scroll;
    float outliner_content_h;
    int outliner_scroll_to_idx;
    char outliner_filter[48];
    // Per-widget editor preview visibility override (preview-only; never mutates saved w.enabled):
    //   0 = follow active gametype preset, +1 = force-show, -1 = force-hide
    std::int8_t preview_vis_override[HUD_MAX_WIDGETS];
    bool add_menu_open;
    int add_cat_idx;
    int pending_outliner_click_idx;
    bool pending_outliner_shift;

    float inspector_scroll[3];
    float inspector_content_h[3];
    bool sec_identity;
    bool sec_layout;
    bool sec_typo;
    bool sec_display;
    bool sec_specific;
    bool sec_vis;
    bool sec_rules;

    // Global Theme tab controls (applied to all matching widgets on button click)
    int theme_font_idx;
    int theme_font_style;
    hud_dim_t theme_shadow_offset;
    float theme_shadow_color[4];
    float theme_bg_color[4];
    float theme_border_color[4];
    hud_dim_t theme_border_w;
    hud_dim_t theme_corner_r;

    // Profile Switcher list
    char profile_list[HUD_UI_MAX_DROPDOWN_ITEMS][64];
    int profile_list_count;
    int profile_list_sel;
    char file_list_buf[8192];

    // Debounced font registration during font-size slider drags
    bool font_drag_active;
    int font_drag_widget;
    float font_drag_size;
    unsigned int font_debounce_at_ms;
    bool font_pending_apply;

    // Modals
    bool save_as_open;
    char save_as_buf[64];
    char save_as_err[128];
    bool save_as_equip;

    bool dirty_confirm_open;
    hud_ed_dirty_action_t dirty_action;
    char dirty_pending_profile[64];

    bool help_modal_open;
    bool legacy_import_modal_open;
    char legacy_source_name[64];

    // Toast feedback
    char toast_msg[160];
    bool toast_is_error;
    unsigned int toast_until_ms;

    // Reusable file I/O buffer (avoids stack overflow)
    char io_buf[kIoBufSize];
};

namespace {

struct hud_ui_saved_pointer_t {
    int mouse_x;
    int mouse_y;
    bool mouse_down;
    bool mouse_pressed;
    bool mouse_released;
    bool mouse_dblclick;
    bool rmouse_down;
    bool rmouse_pressed;
    int wheel_delta;
};

hud_ui_saved_pointer_t MaskUiPointer(hud_ui_ctx_t *ui)
{
    hud_ui_saved_pointer_t s = {
        ui->mouse_x, ui->mouse_y,
        ui->mouse_down, ui->mouse_pressed, ui->mouse_released, ui->mouse_dblclick,
        ui->rmouse_down, ui->rmouse_pressed, ui->wheel_delta
    };
    ui->mouse_x = -1;
    ui->mouse_y = -1;
    ui->mouse_down = false;
    ui->mouse_pressed = false;
    ui->mouse_released = false;
    ui->mouse_dblclick = false;
    ui->rmouse_down = false;
    ui->rmouse_pressed = false;
    ui->wheel_delta = 0;
    return s;
}

void RestoreUiPointer(hud_ui_ctx_t *ui, const hud_ui_saved_pointer_t &s)
{
    ui->mouse_x = s.mouse_x;
    ui->mouse_y = s.mouse_y;
    ui->mouse_down = s.mouse_down;
    ui->mouse_pressed = s.mouse_pressed;
    ui->mouse_released = s.mouse_released;
    ui->mouse_dblclick = s.mouse_dblclick;
    ui->rmouse_down = s.rmouse_down;
    ui->rmouse_pressed = s.rmouse_pressed;
    ui->wheel_delta = s.wheel_delta;
}

hud_editor_t *s_preview_ed = nullptr;

void PreviewMapRectToScreen(const hud_editor_t *ed, int cx, int cy, int cw, int ch,
                            int *out_sx, int *out_sy, int *out_sw, int *out_sh)
{
    const float x0 = ed->preview_origin_x + (float)cx * ed->preview_scale;
    const float y0 = ed->preview_origin_y + (float)cy * ed->preview_scale;
    const float x1 = ed->preview_origin_x + (float)(cx + cw) * ed->preview_scale;
    const float y1 = ed->preview_origin_y + (float)(cy + ch) * ed->preview_scale;
    const int sx = (int)std::lroundf(x0);
    const int sy = (int)std::lroundf(y0);
    *out_sx = sx;
    *out_sy = sy;
    *out_sw = (int)std::lroundf(x1) - sx;
    *out_sh = (int)std::lroundf(y1) - sy;
}

void Preview_DrawStretchPic(int x, int y, int w, int h, float s1, float t1, float s2, float t2,
                            const float *color, const shader_s *shader)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.DrawStretchPic) return;
    int sx = 0, sy = 0, sw = 0, sh = 0;
    PreviewMapRectToScreen(ed, x, y, w, h, &sx, &sy, &sw, &sh);
    if (sw > 0 && sh > 0) {
        ed->host.DrawStretchPic(sx, sy, sw, sh, s1, t1, s2, t2, color, shader);
    }
}

void Preview_DrawRotatedStretchPic(int x, int y, int w, int h, float s1, float t1, float s2, float t2,
                                   float angle, const float *color, const shader_s *shader)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.DrawRotatedStretchPic) return;
    int sx = 0, sy = 0, sw = 0, sh = 0;
    PreviewMapRectToScreen(ed, x, y, w, h, &sx, &sy, &sw, &sh);
    if (sw > 0 && sh > 0) {
        ed->host.DrawRotatedStretchPic(sx, sy, sw, sh, s1, t1, s2, t2, angle, color, shader);
    }
}

void Preview_DrawStretchPoly(const poly_s *poly, float x_offset, float y_offset)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.DrawStretchPoly) return;
    ed->host.DrawStretchPoly(poly,
                             ed->preview_origin_x + x_offset * ed->preview_scale,
                             ed->preview_origin_y + y_offset * ed->preview_scale);
}

void Preview_DrawPoly2D(int numverts, const float (*verts)[4], const float (*stcoords)[2],
                        const std::uint8_t (*colors)[4], int numelems, const unsigned short *elems,
                        const shader_s *shader)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.DrawPoly2D || numverts <= 0 || !verts) return;

    const int nv = (numverts <= HUD_MAX_POLY_VERTS) ? numverts : HUD_MAX_POLY_VERTS;
    float mapped_verts[HUD_MAX_POLY_VERTS][4];
    for (int i = 0; i < nv; ++i) {
        mapped_verts[i][0] = ed->preview_origin_x + verts[i][0] * ed->preview_scale;
        mapped_verts[i][1] = ed->preview_origin_y + verts[i][1] * ed->preview_scale;
        mapped_verts[i][2] = verts[i][2];
        mapped_verts[i][3] = verts[i][3];
    }

    if (numverts <= HUD_MAX_POLY_VERTS) {
        ed->host.DrawPoly2D(nv, mapped_verts, stcoords, colors, numelems, elems, shader);
        return;
    }

    // Clamp indices if numverts exceeded HUD_MAX_POLY_VERTS (zero heap allocs)
    if (!elems || numelems <= 0) {
        ed->host.DrawPoly2D(nv, mapped_verts, stcoords, colors, 0, nullptr, shader);
        return;
    }
    unsigned short safe_elems[HUD_MAX_POLY_VERTS * 6];
    int out_elems = 0;
    const int cap_elems = HUD_MAX_POLY_VERTS * 6;
    for (int i = 0; i + 2 < numelems && out_elems + 3 <= cap_elems; i += 3) {
        if (elems[i] < (unsigned short)nv &&
            elems[i + 1] < (unsigned short)nv &&
            elems[i + 2] < (unsigned short)nv) {
            safe_elems[out_elems++] = elems[i];
            safe_elems[out_elems++] = elems[i + 1];
            safe_elems[out_elems++] = elems[i + 2];
        }
    }
    if (out_elems > 0) {
        ed->host.DrawPoly2D(nv, mapped_verts, stcoords, colors, out_elems, safe_elems, shader);
    }
}

void Preview_GetScissor(int *x, int *y, int *w, int *h)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.GetScissor) {
        if (x) *x = 0;
        if (y) *y = 0;
        if (w) *w = ed ? ed->last_vid_w : 0;
        if (h) *h = ed ? ed->last_vid_h : 0;
        return;
    }
    int sx = 0, sy = 0, sw = 0, sh = 0;
    ed->host.GetScissor(&sx, &sy, &sw, &sh);
    if (sw <= 0 || sh <= 0) {
        if (x) *x = 0;
        if (y) *y = 0;
        if (w) *w = 0;
        if (h) *h = 0;
        return;
    }
    const float inv = (ed->preview_scale > 1e-4f) ? (1.0f / ed->preview_scale) : 1.0f;
    const float cx0 = ((float)sx - ed->preview_origin_x) * inv;
    const float cy0 = ((float)sy - ed->preview_origin_y) * inv;
    const float cx1 = ((float)(sx + sw) - ed->preview_origin_x) * inv;
    const float cy1 = ((float)(sy + sh) - ed->preview_origin_y) * inv;
    const int ix0 = (int)std::floor(cx0);
    const int iy0 = (int)std::floor(cy0);
    const int ix1 = (int)std::ceil(cx1);
    const int iy1 = (int)std::ceil(cy1);
    if (x) *x = ix0;
    if (y) *y = iy0;
    if (w) *w = (ix1 > ix0) ? (ix1 - ix0) : 0;
    if (h) *h = (iy1 > iy0) ? (iy1 - iy0) : 0;
}

void Preview_SetScissor(int x, int y, int w, int h)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.SetScissor) return;
    int sx = 0, sy = 0, sw = 0, sh = 0;
    PreviewMapRectToScreen(ed, x, y, w, h, &sx, &sy, &sw, &sh);
    const int rx0 = (std::max)(sx, ed->canvas_box.x);
    const int ry0 = (std::max)(sy, ed->canvas_box.y);
    const int rx1 = (std::min)(sx + sw, ed->canvas_box.x + ed->canvas_box.w);
    const int ry1 = (std::min)(sy + sh, ed->canvas_box.y + ed->canvas_box.h);
    ed->host.SetScissor(rx0, ry0, (rx1 > rx0) ? (rx1 - rx0) : 0, (ry1 > ry0) ? (ry1 - ry0) : 0);
}

qfontface_s *Preview_RegisterFont(const char *family, int style, unsigned int size)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.RegisterFont) return nullptr;
    unsigned int scaled = (unsigned int)std::lroundf((float)size * ed->preview_scale);
    if (scaled < 6u) scaled = 6u;
    return ed->host.RegisterFont(family, style, scaled);
}

qfontface_s *Preview_RegisterSpecialFont(const char *family, int style, unsigned int size)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed) return nullptr;
    unsigned int scaled = (unsigned int)std::lroundf((float)size * ed->preview_scale);
    if (scaled < 6u) scaled = 6u;
    if (ed->host.RegisterSpecialFont) {
        return ed->host.RegisterSpecialFont(family, style, scaled);
    }
    if (ed->host.RegisterFont) {
        return ed->host.RegisterFont(family, style, scaled);
    }
    return nullptr;
}

int Preview_DrawString(int x, int y, int align, const char *str, qfontface_s *font, float *color, int flags)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.DrawString) return 0;
    const int sx = (int)std::lroundf(ed->preview_origin_x + (float)x * ed->preview_scale);
    const int sy = (int)std::lroundf(ed->preview_origin_y + (float)y * ed->preview_scale);
    return ed->host.DrawString(sx, sy, align, str, font, color, flags);
}

std::size_t Preview_DrawStringWidth(int x, int y, int align, const char *str, std::size_t maxwidth,
                                    qfontface_s *font, float *color, int flags)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.DrawStringWidth) return 0;
    const int sx = (int)std::lroundf(ed->preview_origin_x + (float)x * ed->preview_scale);
    const int sy = (int)std::lroundf(ed->preview_origin_y + (float)y * ed->preview_scale);
    const std::size_t scaled_max = (maxwidth == 0) ? 0
        : (std::size_t)(std::max)(1, (int)std::lroundf((float)maxwidth * ed->preview_scale));
    const std::size_t ret = ed->host.DrawStringWidth(sx, sy, align, str, scaled_max, font, color, flags);
    if (ret == 0) return 0;
    const float inv = (ed->preview_scale > 1e-4f) ? (1.0f / ed->preview_scale) : 1.0f;
    return (std::size_t)(std::max)(1, (int)std::lroundf((float)ret * inv));
}

void Preview_DrawClampString(int x, int y, const char *str, int xmin, int ymin, int xmax, int ymax,
                             qfontface_s *font, float *color, int flags)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.DrawClampString) return;
    const int sx   = (int)std::lroundf(ed->preview_origin_x + (float)x * ed->preview_scale);
    const int sy   = (int)std::lroundf(ed->preview_origin_y + (float)y * ed->preview_scale);
    const int sminx = (int)std::lroundf(ed->preview_origin_x + (float)xmin * ed->preview_scale);
    const int sminy = (int)std::lroundf(ed->preview_origin_y + (float)ymin * ed->preview_scale);
    const int smaxx = (int)std::lroundf(ed->preview_origin_x + (float)xmax * ed->preview_scale);
    const int smaxy = (int)std::lroundf(ed->preview_origin_y + (float)ymax * ed->preview_scale);
    ed->host.DrawClampString(sx, sy, str, sminx, sminy, smaxx, smaxy, font, color, flags);
}

void Preview_DrawRawChar(int x, int y, wchar_t num, qfontface_s *font, float *color)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.DrawRawChar) return;
    const int sx = (int)std::lroundf(ed->preview_origin_x + (float)x * ed->preview_scale);
    const int sy = (int)std::lroundf(ed->preview_origin_y + (float)y * ed->preview_scale);
    ed->host.DrawRawChar(sx, sy, num, font, color);
}

std::size_t Preview_FontHeight(qfontface_s *font)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.FontHeight) return 0;
    const std::size_t px = ed->host.FontHeight(font);
    if (px == 0) return 0;
    const float inv = (ed->preview_scale > 1e-4f) ? (1.0f / ed->preview_scale) : 1.0f;
    return (std::size_t)(std::max)(1, (int)std::lroundf((float)px * inv));
}

std::size_t Preview_StrWidth(const char *str, qfontface_s *font, std::size_t maxlen, int flags)
{
    hud_editor_t *ed = s_preview_ed;
    if (!ed || !ed->host.StrWidth) return 0;
    const std::size_t px = ed->host.StrWidth(str, font, maxlen, flags);
    if (px == 0) return 0;
    const float inv = (ed->preview_scale > 1e-4f) ? (1.0f / ed->preview_scale) : 1.0f;
    return (std::size_t)(std::max)(1, (int)std::lroundf((float)px * inv));
}

void SyncPreviewHost(hud_editor_t *ed)
{
    ed->preview_host = ed->host;
    ed->preview_host.user = ed;
    ed->preview_host.DrawStretchPic        = ed->host.DrawStretchPic ? Preview_DrawStretchPic : nullptr;
    ed->preview_host.DrawRotatedStretchPic = ed->host.DrawRotatedStretchPic ? Preview_DrawRotatedStretchPic : nullptr;
    ed->preview_host.DrawStretchPoly       = ed->host.DrawStretchPoly ? Preview_DrawStretchPoly : nullptr;
    ed->preview_host.DrawPoly2D            = ed->host.DrawPoly2D ? Preview_DrawPoly2D : nullptr;
    ed->preview_host.GetScissor            = Preview_GetScissor;
    ed->preview_host.SetScissor            = Preview_SetScissor;
    ed->preview_host.RegisterFont          = ed->host.RegisterFont ? Preview_RegisterFont : nullptr;
    ed->preview_host.RegisterSpecialFont   = (ed->host.RegisterSpecialFont || ed->host.RegisterFont) ? Preview_RegisterSpecialFont : nullptr;
    ed->preview_host.DrawString            = ed->host.DrawString ? Preview_DrawString : nullptr;
    ed->preview_host.DrawStringWidth       = ed->host.DrawStringWidth ? Preview_DrawStringWidth : nullptr;
    ed->preview_host.DrawClampString       = ed->host.DrawClampString ? Preview_DrawClampString : nullptr;
    ed->preview_host.DrawRawChar           = ed->host.DrawRawChar ? Preview_DrawRawChar : nullptr;
    ed->preview_host.FontHeight            = ed->host.FontHeight ? Preview_FontHeight : nullptr;
    ed->preview_host.StrWidth              = ed->host.StrWidth ? Preview_StrWidth : nullptr;
}

void ComputeChromeRects(const hud_editor_t *ed, int vid_w, int vid_h, float s,
                        hud_rect_t *out_tb, hud_rect_t *out_banner,
                        hud_rect_t *out_status, hud_rect_t *out_panel, hud_rect_t *out_canvas)
{
    const int tb_h = (int)std::lroundf(34.0f * s);
    const int banner_h = (ed->in_live_match || ed->loaded_as_template) ? (int)std::lroundf(22.0f * s) : 0;
    const int status_h = (int)std::lroundf(22.0f * s);
    const int max_pw = (std::max)(0, (vid_w * 45) / 100);
    const int min_pw = (max_pw < 270) ? max_pw : 270;
    const int panel_w = ed->panel_collapsed ? 0 : ClampI((int)std::lroundf(330.0f * s), min_pw, max_pw);
    const int mid_h = (std::max)(1, vid_h - tb_h - banner_h - status_h);

    if (out_tb)     { *out_tb     = { 0, 0, vid_w, tb_h }; }
    if (out_banner) { *out_banner = { 0, tb_h, vid_w, banner_h }; }
    if (out_status) { *out_status = { 0, vid_h - status_h, vid_w, status_h }; }
    if (out_panel)  { *out_panel  = { ed->panel_dock_right ? (vid_w - panel_w) : 0, tb_h + banner_h, panel_w, mid_h }; }
    if (out_canvas) { *out_canvas = { ed->panel_dock_right ? 0 : panel_w, tb_h + banner_h, (std::max)(1, vid_w - panel_w), mid_h }; }
}

void ComputeTransformForZoom(const hud_editor_t *ed, int vid_w, int vid_h, float s,
                             const hud_rect_t &canvas_box, float zoom, float pan_x, float pan_y,
                             float *out_ox, float *out_oy, float *out_scale,
                             float *out_base_ox = nullptr, float *out_base_oy = nullptr)
{
    float scale = zoom;
    float base_ox = 0.0f;
    float base_oy = 0.0f;

    if (ed->fit_mode) {
        const float pad_px = 24.0f * s;
        const float avail_w = ((float)canvas_box.w > pad_px + 16.0f) ? ((float)canvas_box.w - pad_px) : (float)canvas_box.w;
        const float avail_h = ((float)canvas_box.h > pad_px + 16.0f) ? ((float)canvas_box.h - pad_px) : (float)canvas_box.h;
        float fit_scale = (std::min)(avail_w / (float)vid_w, avail_h / (float)vid_h);
        if (fit_scale < 0.05f) fit_scale = 0.05f;
        scale = fit_scale * zoom;
        base_ox = (float)canvas_box.x + ((float)canvas_box.w - (float)vid_w * scale) * 0.5f;
        base_oy = (float)canvas_box.y + ((float)canvas_box.h - (float)vid_h * scale) * 0.5f;
    } else {
        base_ox = ((float)vid_w - (float)vid_w * scale) * 0.5f;
        base_oy = ((float)vid_h - (float)vid_h * scale) * 0.5f;
    }

    if (out_base_ox) *out_base_ox = base_ox;
    if (out_base_oy) *out_base_oy = base_oy;
    if (out_ox) *out_ox = base_ox + pan_x;
    if (out_oy) *out_oy = base_oy + pan_y;
    if (out_scale) *out_scale = scale;
}

void UpdatePreviewTransform(hud_editor_t *ed)
{
    const int vid_w = (ed->last_vid_w > 0) ? ed->last_vid_w : 1280;
    const int vid_h = (ed->last_vid_h > 0) ? ed->last_vid_h : 720;
    const float s = (ed->ui.ui_scale > 0.1f) ? ed->ui.ui_scale : ClampF((float)vid_h / 1080.0f, 0.78f, 1.85f);
    ComputeChromeRects(ed, vid_w, vid_h, s, nullptr, nullptr, nullptr, nullptr, &ed->canvas_box);

    float base_ox = 0.0f, base_oy = 0.0f, scale = 1.0f;
    ComputeTransformForZoom(ed, vid_w, vid_h, s, ed->canvas_box,
                            ed->canvas_zoom, 0.0f, 0.0f,
                            nullptr, nullptr, &scale, &base_ox, &base_oy);

    const float min_dim = (float)(std::min)(ed->canvas_box.w, ed->canvas_box.h);
    const float margin = (std::min)(64.0f * s, 0.25f * min_dim);
    const float vw_scaled = (float)vid_w * scale;
    const float vh_scaled = (float)vid_h * scale;
    const float min_pan_x = ((float)ed->canvas_box.x + margin) - base_ox - vw_scaled;
    const float max_pan_x = ((float)(ed->canvas_box.x + ed->canvas_box.w) - margin) - base_ox;
    const float min_pan_y = ((float)ed->canvas_box.y + margin) - base_oy - vh_scaled;
    const float max_pan_y = ((float)(ed->canvas_box.y + ed->canvas_box.h) - margin) - base_oy;
    ed->canvas_pan_x = ClampF(ed->canvas_pan_x, min_pan_x, max_pan_x);
    ed->canvas_pan_y = ClampF(ed->canvas_pan_y, min_pan_y, max_pan_y);

    ed->preview_origin_x = base_ox + ed->canvas_pan_x;
    ed->preview_origin_y = base_oy + ed->canvas_pan_y;
    ed->preview_scale = scale;

    if (std::fabs(ed->preview_scale - ed->last_preview_scale) > 1e-3f) {
        HudInvalidateFontCache(&ed->profile);
        ed->last_preview_scale = ed->preview_scale;
    }
}

void SetToast(hud_editor_t *ed, const char *msg, bool is_error, unsigned int now_ms)
{
    if (!ed || !msg) return;
    CopyStr(ed->toast_msg, sizeof(ed->toast_msg), msg);
    ed->toast_is_error = is_error;
    ed->toast_until_ms = now_ms + 3200u;
}

void InitUndoBaseline(hud_editor_t *ed)
{
    ed->saved_profile = ed->profile;
    ed->history[0] = ed->profile;
    ed->history_rev[0] = 0;
    ed->history_head = 0;
    ed->undo_avail = 0;
    ed->redo_avail = 0;
    ed->next_rev = 1;
    ed->saved_rev = 0;
    ed->dirty = false;
}

void ClearSelection(hud_editor_t *ed)
{
    std::memset(ed->selected, 0, sizeof(ed->selected));
    ed->primary_sel = -1;
}

void ClearPreviewVisOverrides(hud_editor_t *ed)
{
    if (!ed) return;
    std::memset(ed->preview_vis_override, 0, sizeof(ed->preview_vis_override));
}

bool IsWidgetActiveInPreset(const hud_widget_t &w, const hud_telemetry_t *telem)
{
    if (!w.enabled || !w.resolved_visible) {
        return false;
    }
    if (!telem) {
        return true;
    }

    switch (w.type) {
    case HUD_W_HEALTH:
    case HUD_W_EFFECTIVE_HEALTH:
        return telem->health != HUD_STAT_NOTSET;
    case HUD_W_ARMOR:
        return telem->team != HUD_TEAM_SPECTATOR && telem->armor > 0;
    case HUD_W_AMMO:
        return telem->weapon > HUD_WEAP_NONE && telem->weapon < HUD_NUM_WEAPONS &&
               telem->health != HUD_STAT_NOTSET;
    case HUD_W_AMMO_WARNING:
        return !telem->instagib && telem->weapon > HUD_WEAP_GUNBLADE &&
               telem->weapon < HUD_NUM_WEAPONS &&
               (telem->ammo <= 0 || telem->ammo < telem->ammo_low);
    case HUD_W_WEAPON_BAR:
        return telem->show_weapon_bar != 0 && !telem->instagib && telem->weapon > HUD_WEAP_NONE;
    case HUD_W_WEAPON_CROSS:
        return !telem->instagib && telem->weapon_cross_alpha > 0.0f;
    case HUD_W_SCORES_TEAM:
        return telem->team_based &&
               telem->score_alpha != HUD_STAT_NOTSET &&
               telem->score_beta != HUD_STAT_NOTSET;
    case HUD_W_SCORES_INDIVIDUAL:
        if (w.param_int[0] == 1) {
            if (telem->team_based && telem->individual_gametype) {
                return telem->score_alpha != HUD_STAT_NOTSET &&
                       telem->score_beta != HUD_STAT_NOTSET &&
                       (telem->team == HUD_TEAM_ALPHA || telem->team == HUD_TEAM_BETA);
            }
            return !telem->individual_gametype && telem->score != HUD_STAT_NOTSET;
        }
        return !telem->team_based && telem->score != HUD_STAT_NOTSET;
    case HUD_W_POWERUPS:
        return !telem->race &&
               (telem->powerup_quad > 0 || telem->powerup_shell > 0 || telem->powerup_regen > 0);
    case HUD_W_PICKUP:
        return telem->show_pickup != 0 && telem->pickup_item != 0;
    case HUD_W_STUNNED:
        return telem->stunned != 0;
    case HUD_W_DAMAGE_INDICATOR:
        return telem->damage_dir[0] > 0.0f || telem->damage_dir[1] > 0.0f ||
               telem->damage_dir[2] > 0.0f || telem->damage_dir[3] > 0.0f;
    case HUD_W_CROSSHAIR:
        return !telem->scoreboard_shown && telem->weapon != HUD_WEAP_NONE;
    case HUD_W_ZOOM:
        return telem->zoomed && telem->show_zoom_effect > 0;
    case HUD_W_ITEM_TIMERS:
        return telem->show_item_timers != 0 && telem->num_item_timers > 0;
    case HUD_W_OBITUARIES:
        return telem->show_obituaries != 0 && telem->num_obituaries > 0;
    case HUD_W_VOICES:
        return telem->enable_voice && telem->num_voices > 0;
    case HUD_W_AWARDS:
        return telem->show_awards != 0 && telem->num_awards > 0;
    case HUD_W_POINTED_PLAYER:
        return telem->show_pointed_player != 0 && !telem->scoreboard_shown && telem->pointed_active;
    case HUD_W_TEAM_INFO:
        return telem->show_team_locations != 0 && telem->team_based &&
               !telem->individual_gametype && !telem->scoreboard_shown && telem->num_team_info > 0;
    case HUD_W_TEAM_STATUS:
        return telem->progress_self != 0 || telem->progress_other != 0 ||
               telem->progress_alpha != 0 || telem->progress_beta != 0 ||
               telem->image_self[0] != '\0' || telem->image_other[0] != '\0' ||
               telem->image_alpha[0] != '\0' || telem->image_beta[0] != '\0' ||
               telem->message_self[0] != '\0' || telem->message_other[0] != '\0' ||
               telem->message_alpha[0] != '\0' || telem->message_beta[0] != '\0';
    case HUD_W_STRAFE:
        return telem->show_strafe != 0 && (telem->race || telem->warmup);
    case HUD_W_RACE_TIMERS:
        return telem->race ||
               telem->race_time_self != HUD_STAT_NOTSET ||
               telem->race_time_best != HUD_STAT_NOTSET ||
               telem->race_time_record != HUD_STAT_NOTSET ||
               telem->race_time_alpha != HUD_STAT_NOTSET ||
               telem->race_time_beta != HUD_STAT_NOTSET;
    case HUD_W_NET_ICON:
        return !telem->demo_playing && telem->net_lagging;
    case HUD_W_CHASING:
        return telem->is_chasing && !telem->demo_tutorial && telem->chasing_name[0] != '\0';
    case HUD_W_DOWNLOAD:
        return telem->download_active;
    case HUD_W_TEAMMATES:
        return telem->team_based && !telem->individual_gametype &&
               telem->team >= HUD_TEAM_ALPHA && !telem->scoreboard_shown && telem->show_teammates != 0;
    default:
        return true;
    }
}

bool IsWidgetEditorVisible(const hud_editor_t *ed, int idx)
{
    if (!ed || idx < 0 || idx >= ed->profile.num_widgets) {
        return false;
    }
    const hud_widget_t &w = ed->profile.widgets[idx];
    const std::int8_t ov = ed->preview_vis_override[idx];
    if (ov < 0) return false;
    if (ov > 0) return true;

    if (IsWidgetActiveInPreset(w, &ed->telemetry)) {
        return true;
    }
    if (ed->show_hidden_widgets) {
        if (!w.enabled) return false;
        if (w.type == HUD_W_ZOOM) return false;
        if (w.type == HUD_W_CUSTOM_BOX && IsFullScreenOverlay(w, ed->last_vid_w, ed->last_vid_h)) {
            return false;
        }
        return true;
    }
    return false;
}

void MakeFullPreviewTelemetryBase(hud_telemetry_t *out, unsigned int time_ms)
{
    HudTelemetryMakeMock(out, HUD_MOCK_PLAYING, time_ms);
    out->is_chasing = true;
    CopyStr(out->chasing_name, sizeof(out->chasing_name), "PlayerOne");
    out->race_time_self = 248;
    out->race_time_best = 241;
    out->race_time_record = 235;
    out->race_time_alpha = 250;
    out->race_time_beta = 262;
    out->warmup = true;
    out->weapon_cross_alpha = 0.85f;
    out->stunned = 1;
    out->net_lagging = true;
    out->damage_dir[0] = 0.55f;
    out->damage_dir[1] = 0.45f;
    out->damage_dir[2] = 0.35f;
    out->damage_dir[3] = 0.65f;
    out->zoomed = true;
}

void SelectSingle(hud_editor_t *ed, int idx)
{
    if (ed && ed->primary_sel != idx) {
        HudEditor_FlushColorPicker(ed);
    }
    ClearSelection(ed);
    if (idx >= 0 && idx < ed->profile.num_widgets) {
        ed->selected[idx] = true;
        ed->primary_sel = idx;
        ed->outliner_scroll_to_idx = idx;
    }
}

int CountSelected(const hud_editor_t *ed)
{
    int cnt = 0;
    for (int i = 0; i < ed->profile.num_widgets; ++i) {
        if (ed->selected[i]) ++cnt;
    }
    return cnt;
}

void ClampSelection(hud_editor_t *ed)
{
    const int prev_primary = ed->primary_sel;
    int new_primary = ed->primary_sel;
    if (new_primary >= ed->profile.num_widgets) {
        new_primary = -1;
    }
    for (int i = ed->profile.num_widgets; i < HUD_MAX_WIDGETS; ++i) {
        ed->selected[i] = false;
    }
    if (new_primary < 0 || !ed->selected[new_primary]) {
        new_primary = -1;
        for (int i = 0; i < ed->profile.num_widgets; ++i) {
            if (ed->selected[i]) {
                new_primary = i;
                break;
            }
        }
    }
    if (new_primary != prev_primary) {
        HudEditor_FlushColorPicker(ed);
    }
    ed->primary_sel = new_primary;
}

void EnsureUiFonts(hud_editor_t *ed, int vid_h)
{
    const int target_px = ClampI((int)std::lroundf(13.0f * ClampF((float)vid_h / 1080.0f, 0.80f, 1.85f)), 11, 24);
    if (ed->ui_font && ed->ui_font_px == target_px) {
        return;
    }
    ed->ui_font_px = target_px;
    if (ed->host.RegisterFont) {
        ed->ui_font = ed->host.RegisterFont("default", HUD_FONT_NORMAL, (unsigned int)target_px);
        ed->ui_font_bold = ed->host.RegisterFont("default", HUD_FONT_BOLD, (unsigned int)target_px);
    } else {
        ed->ui_font = nullptr;
        ed->ui_font_bold = nullptr;
    }
}

void EnsureValidViewport(hud_editor_t *ed)
{
    if (ed->viewport.unit_px <= 0.0f) {
        const int vw = (ed->last_vid_w > 0) ? ed->last_vid_w : 1280;
        const int vh = (ed->last_vid_h > 0) ? ed->last_vid_h : 720;
        ed->viewport = HudComputeViewport(vw, vh, ed->profile.scale > 0.0f ? ed->profile.scale : 1.0f,
                                          ed->profile.safe_aspect_max, ed->profile.safe_margin);
    }
}

enum hud_load_result_t {
    HUD_LOAD_OK = 0,
    HUD_LOAD_NOT_FOUND,
    HUD_LOAD_LEGACY
};

hud_load_result_t LoadProfileFromHost(hud_editor_t *ed, const char *base_name)
{
    if (!ed || !IsSafeEditorProfileName(base_name) || !ed->host.FS_FOpenFile || !ed->host.FS_Read || !ed->host.FS_FCloseFile) {
        return HUD_LOAD_NOT_FOUND;
    }
    char path[96];
    const int pn = std::snprintf(path, sizeof(path), "huds/%s.hud", base_name);
    if (pn <= 0 || (std::size_t)pn >= sizeof(path)) {
        return HUD_LOAD_NOT_FOUND;
    }
    int filenum = 0;
    const int filelen = ed->host.FS_FOpenFile(path, &filenum, HUD_ED_FS_READ);
    if (filelen <= 0 || filenum == 0) {
        if (filenum != 0) ed->host.FS_FCloseFile(filenum);
        return HUD_LOAD_NOT_FOUND;
    }
    if ((std::size_t)filelen >= kIoBufSize) {
        ed->host.FS_FCloseFile(filenum);
        return HUD_LOAD_LEGACY;
    }
    const int read_n = ed->host.FS_Read(ed->io_buf, (std::size_t)filelen, filenum);
    ed->host.FS_FCloseFile(filenum);
    if (read_n <= 0) {
        return HUD_LOAD_LEGACY;
    }
    ed->io_buf[read_n] = '\0';
    if (!HudIsNativeFormat(ed->io_buf, (std::size_t)read_n)) {
        return HUD_LOAD_LEGACY;
    }
    return HudParseProfile(ed->io_buf, (std::size_t)read_n, &ed->profile, EditorLogBridge, &ed->host)
               ? HUD_LOAD_OK
               : HUD_LOAD_LEGACY;
}

bool WriteProfileToHost(hud_editor_t *ed, const char *filename, char *err_buf, std::size_t err_cap)
{
    if (!ed->host.FS_FOpenFile || !ed->host.FS_Write || !ed->host.FS_FCloseFile) {
        CopyStr(err_buf, err_cap, "Filesystem write unavailable");
        return false;
    }
    std::size_t formatted_len = 0;
    if (!HudFormatProfile(&ed->profile, ed->io_buf, kIoBufSize, &formatted_len)) {
        CopyStr(err_buf, err_cap, "Failed to serialize HUD profile");
        return false;
    }
    char path[128];
    std::snprintf(path, sizeof(path), "huds/%s", filename);
    int filenum = 0;
    if (ed->host.FS_FOpenFile(path, &filenum, HUD_ED_FS_WRITE) == -1 || filenum == 0) {
        CopyStr(err_buf, err_cap, "Failed to open HUD file for writing");
        return false;
    }
    const int written = ed->host.FS_Write(ed->io_buf, formatted_len, filenum);
    ed->host.FS_FCloseFile(filenum);
    if (written != (int)formatted_len) {
        CopyStr(err_buf, err_cap, "Incomplete write to HUD file");
        return false;
    }
    return true;
}

void RefreshProfileList(hud_editor_t *ed)
{
    ed->profile_list_count = 0;
    ed->profile_list_sel = 0;

    if (ed->host.FS_GetFileList) {
        const int total = ed->host.FS_GetFileList("huds", ".hud", nullptr, 0, 0, 0);
        const int cap_files = (total > 0 && total < HUD_UI_MAX_DROPDOWN_ITEMS) ? total : HUD_UI_MAX_DROPDOWN_ITEMS;
        const int got = ed->host.FS_GetFileList("huds", ".hud", ed->file_list_buf, sizeof(ed->file_list_buf), 0, cap_files);
        const char *p = ed->file_list_buf;
        const char *end = ed->file_list_buf + sizeof(ed->file_list_buf);
        for (int i = 0; i < got && p < end && ed->profile_list_count < HUD_UI_MAX_DROPDOWN_ITEMS; ++i) {
            const std::size_t len = std::strlen(p);
            if (len > 0) {
                char base[64];
                CopyStr(base, sizeof(base), p);
                const std::size_t blen = std::strlen(base);
                if (blen > 4 && StrIEq(base + blen - 4, ".hud")) {
                    base[blen - 4] = '\0';
                }
                // Skip touch-only profiles unless active
                const std::size_t tlen = std::strlen(base);
                const bool is_touch = (tlen >= 6 && StrIEq(base + tlen - 6, "_touch"));
                if (!is_touch || StrIEq(base, ed->current_file_base)) {
                    bool dup = false;
                    for (int k = 0; k < ed->profile_list_count; ++k) {
                        if (StrIEq(ed->profile_list[k], base)) { dup = true; break; }
                    }
                    if (!dup) {
                        CopyStr(ed->profile_list[ed->profile_list_count++], sizeof(ed->profile_list[0]), base);
                    }
                }
            }
            p += len + 1;
        }
    }

    if (ed->loaded_as_template || ed->current_file_base[0] == '\0') {
        // Insert "(template)" at slot 0 so active selection is clear
        if (ed->profile_list_count >= HUD_UI_MAX_DROPDOWN_ITEMS) {
            ed->profile_list_count = HUD_UI_MAX_DROPDOWN_ITEMS - 1;
        }
        for (int i = ed->profile_list_count; i > 0; --i) {
            CopyStr(ed->profile_list[i], sizeof(ed->profile_list[0]), ed->profile_list[i - 1]);
        }
        CopyStr(ed->profile_list[0], sizeof(ed->profile_list[0]), "(template)");
        ++ed->profile_list_count;
        ed->profile_list_sel = 0;
        return;
    }

    for (int i = 0; i < ed->profile_list_count; ++i) {
        if (StrIEq(ed->profile_list[i], ed->current_file_base)) {
            ed->profile_list_sel = i;
            return;
        }
    }
    if (ed->profile_list_count < HUD_UI_MAX_DROPDOWN_ITEMS) {
        ed->profile_list_sel = ed->profile_list_count;
        CopyStr(ed->profile_list[ed->profile_list_count++], sizeof(ed->profile_list[0]), ed->current_file_base);
    }
}

void SwitchToProfile(hud_editor_t *ed, const char *base_name)
{
    if (!ed || !base_name || !base_name[0]) return;
    HudEditor_FlushColorPicker(ed);
    const unsigned int now_ms = ed->host.Milliseconds ? ed->host.Milliseconds() : 0u;
    const hud_load_result_t res = LoadProfileFromHost(ed, base_name);
    if (res == HUD_LOAD_OK) {
        CopyStr(ed->current_file_base, sizeof(ed->current_file_base), base_name);
        ed->loaded_as_template = false;
        ed->loaded_not_found = false;
        ed->legacy_source_name[0] = '\0';
        ed->legacy_import_modal_open = false;
        char msg[128];
        std::snprintf(msg, sizeof(msg), "Loaded huds/%s.hud", base_name);
        SetToast(ed, msg, false, now_ms);
    } else {
        HudProfileResetDefault(&ed->profile);
        HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
        ed->loaded_as_template = true;
        ed->loaded_not_found = (res == HUD_LOAD_NOT_FOUND);
        ed->current_file_base[0] = '\0';
        if (res == HUD_LOAD_LEGACY) {
            CopyStr(ed->legacy_source_name, sizeof(ed->legacy_source_name), base_name);
            ed->legacy_import_modal_open = true;
            ed->ui.num_key_events = 0;
            ed->ui.last_key = 0;
        } else {
            ed->legacy_source_name[0] = '\0';
            ed->legacy_import_modal_open = false;
        }
        SetToast(ed,
                 ed->loaded_not_found
                     ? "HUD file not found - editing default template"
                     : "Legacy HUD detected - click Convert Legacy or edit default template",
                 false, now_ms);
    }
    HudInvalidateFontCache(&ed->profile);
    ClearSelection(ed);
    ClearPreviewVisOverrides(ed);
    ed->drag_mode = DRAG_NONE;
    ed->marquee_active = false;
    ed->font_drag_active = false;
    ed->font_drag_widget = -1;
    ed->font_pending_apply = false;
    ed->pending_outliner_click_idx = -1;
    ed->pending_outliner_shift = false;
    InitUndoBaseline(ed);
    RefreshProfileList(ed);
}

float ComputeEffectiveUserScale(const hud_editor_t *ed)
{
    float cvar_scale = 1.0f;
    if (ed->host.CvarValue) {
        const float v = ed->host.CvarValue("cg_hudScale");
        if (v > 0.05f && std::isfinite(v)) {
            cvar_scale = v;
        }
    }
    return ed->profile.scale * cvar_scale;
}

void OpenSaveAsModal(hud_editor_t *ed)
{
    ed->save_as_open = true;
    ed->save_as_err[0] = '\0';
    ed->save_as_equip = true;
    char check_fn[80];
    if (HudValidateSaveName(ed->current_file_base, check_fn, sizeof(check_fn))) {
        CopyStr(ed->save_as_buf, sizeof(ed->save_as_buf), ed->current_file_base);
    } else if (ed->legacy_source_name[0] != '\0') {
        char suggested[64];
        std::snprintf(suggested, sizeof(suggested), "%s_native", ed->legacy_source_name);
        CopyStr(ed->save_as_buf, sizeof(ed->save_as_buf), suggested);
    } else {
        const char *fallback = ed->current_file_base[0] ? ed->current_file_base
                                                        : (ed->is_spec_slot ? "spec" : "my_hud");
        std::snprintf(ed->save_as_buf, sizeof(ed->save_as_buf), "%s_custom", fallback);
    }
    HudUiFocusTextInput(&ed->ui, HudUiHashId("modal_saveas_in"), ed->save_as_buf, true);
    ed->ui.num_key_events = 0;
    ed->ui.last_key = 0;
}

void ExecutePendingDirtyAction(hud_editor_t *ed)
{
    const hud_ed_dirty_action_t act = ed->dirty_action;
    char pending_prof[64];
    CopyStr(pending_prof, sizeof(pending_prof), ed->dirty_pending_profile);
    ed->dirty_action = DIRTY_ACT_NONE;
    ed->dirty_pending_profile[0] = '\0';

    if (act == DIRTY_ACT_CLOSE) {
        ed->close_requested = true;
    } else if (act == DIRTY_ACT_SWITCH_PROFILE && pending_prof[0] != '\0') {
        SwitchToProfile(ed, pending_prof);
    }
}

bool HasSelectedAncestor(const hud_editor_t *ed, int idx)
{
    if (!ed || idx < 0 || idx >= ed->profile.num_widgets) return false;
    int cur = ed->profile.widgets[idx].parent_index;
    for (int guard = 0; guard < HUD_MAX_WIDGETS && cur >= 0 && cur < ed->profile.num_widgets; ++guard) {
        if (ed->selected[cur]) {
            return true;
        }
        cur = ed->profile.widgets[cur].parent_index;
    }
    return false;
}

void NudgeSelected(hud_editor_t *ed, float step_x, float step_y, bool is_px)
{
    EnsureValidViewport(ed);
    bool any = false;
    for (int i = 0; i < ed->profile.num_widgets; ++i) {
        if (!ed->selected[i]) continue;
        if (HasSelectedAncestor(ed, i)) continue;
        hud_widget_t &w = ed->profile.widgets[i];
        if (w.locked) continue;
        const hud_rect_t pr = WidgetParentRect(&ed->profile, &ed->viewport, &w);
        const float dx_px = is_px ? step_x : (step_x * ed->viewport.unit_px);
        const float dy_px = is_px ? step_y : (step_y * ed->viewport.unit_px);
        w.x.value += PixelsToDimDelta(dx_px, w.x.unit, ed->viewport.unit_px, (float)pr.w);
        w.y.value += PixelsToDimDelta(dy_px, w.y.unit, ed->viewport.unit_px, (float)pr.h);
        any = true;
    }
    if (any) {
        HudEditor_PushUndoSnapshot(ed);
    }
}

void DeleteSelected(hud_editor_t *ed)
{
    HudEditor_FlushColorPicker(ed);
    bool deleted_any = false;
    bool skipped_locked = false;
    bool new_selected[HUD_MAX_WIDGETS] = {};
    int dst = 0;
    for (int i = 0; i < ed->profile.num_widgets; ++i) {
        if (ed->selected[i]) {
            if (!ed->profile.widgets[i].locked) {
                deleted_any = true;
                continue;
            }
            skipped_locked = true;
        }
        if (dst != i) {
            ed->profile.widgets[dst] = ed->profile.widgets[i];
            ed->preview_vis_override[dst] = ed->preview_vis_override[i];
        }
        new_selected[dst] = ed->selected[i];
        ++dst;
    }
    if (skipped_locked) {
        const unsigned int now_ms = ed->host.Milliseconds ? ed->host.Milliseconds() : ed->ui.time_ms;
        SetToast(ed, "Unlock widget before deleting", true, now_ms);
    }
    if (deleted_any) {
        ed->font_drag_active = false;
        ed->font_drag_widget = -1;
        ed->font_pending_apply = false;
        for (int k = dst; k < HUD_MAX_WIDGETS; ++k) {
            ed->preview_vis_override[k] = 0;
        }
        ed->profile.num_widgets = dst;
        std::memcpy(ed->selected, new_selected, sizeof(ed->selected));
        ClampSelection(ed);
        HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
        HudInvalidateFontCache(&ed->profile);
        HudEditor_PushUndoSnapshot(ed);
    }
}

void DuplicateSelected(hud_editor_t *ed)
{
    if (!ed) return;
    HudEditor_FlushColorPicker(ed);
    EnsureValidViewport(ed);

    const int orig_count = ed->profile.num_widgets;
    int new_idx_for[HUD_MAX_WIDGETS];
    for (int i = 0; i < HUD_MAX_WIDGETS; ++i) {
        new_idx_for[i] = -1;
    }

    bool any_selected = false;
    bool any_created = false;
    bool hit_limit = false;
    int first_new = -1;

    for (int i = 0; i < orig_count; ++i) {
        if (!ed->selected[i]) continue;
        any_selected = true;
        if (ed->profile.num_widgets >= HUD_MAX_WIDGETS) {
            hit_limit = true;
            break;
        }
        hud_widget_t copy = ed->profile.widgets[i];
        MakeUniqueWidgetId(&ed->profile, copy.id, copy.id, sizeof(copy.id));
        if (!HasSelectedAncestor(ed, i)) {
            const hud_rect_t pr = WidgetParentRect(&ed->profile, &ed->viewport, &copy);
            copy.x.value += PixelsToDimDelta(4.0f * ed->viewport.unit_px, copy.x.unit, ed->viewport.unit_px, (float)pr.w);
            copy.y.value += PixelsToDimDelta(4.0f * ed->viewport.unit_px, copy.y.unit, ed->viewport.unit_px, (float)pr.h);
        }
        copy.cached_font = nullptr;
        copy.cached_font_px = 0;
        const int new_idx = ed->profile.num_widgets++;
        ed->profile.widgets[new_idx] = copy;
        ed->preview_vis_override[new_idx] = 0;
        new_idx_for[i] = new_idx;
        if (first_new < 0) first_new = new_idx;
        any_created = true;
    }

    if (!any_selected) return;

    if (any_created) {
        // Re-link duplicated children to their duplicated parents if both were selected
        for (int i = 0; i < orig_count; ++i) {
            const int dst = new_idx_for[i];
            if (dst < 0) continue;
            const int orig_p = ed->profile.widgets[i].parent_index;
            if (orig_p >= 0 && orig_p < orig_count && new_idx_for[orig_p] >= 0) {
                CopyStr(ed->profile.widgets[dst].parent_id,
                        sizeof(ed->profile.widgets[dst].parent_id),
                        ed->profile.widgets[new_idx_for[orig_p]].id);
            }
        }

        ClearSelection(ed);
        for (int i = 0; i < orig_count; ++i) {
            if (new_idx_for[i] >= 0) {
                ed->selected[new_idx_for[i]] = true;
            }
        }
        ed->primary_sel = first_new;
        ed->outliner_scroll_to_idx = first_new;
        HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
        HudEditor_PushUndoSnapshot(ed);
    }

    if (hit_limit) {
        const unsigned int now_ms = ed->host.Milliseconds ? ed->host.Milliseconds() : ed->ui.time_ms;
        SetToast(ed, "Widget limit reached (64/64)", true, now_ms);
    }
}

int HitTestSelectedCanvasWidget(const hud_editor_t *ed, float cx, float cy)
{
    const int ix = (int)std::lroundf(cx);
    const int iy = (int)std::lroundf(cy);
    auto hitOne = [&](int idx) -> bool {
        if (idx < 0 || idx >= ed->profile.num_widgets) return false;
        if (!ed->selected[idx] || !IsWidgetEditorVisible(ed, idx)) return false;
        const hud_widget_t &w = ed->profile.widgets[idx];
        if (IsFullScreenOverlay(w, ed->last_vid_w, ed->last_vid_h)) return false;
        hud_rect_t r = { w.resolved_x, w.resolved_y, w.resolved_w, w.resolved_h };
        if (r.w < 8) { r.x -= 4; r.w = 8; }
        if (r.h < 8) { r.y -= 4; r.h = 8; }
        return HudUiPointInRect(ix, iy, r);
    };
    if (hitOne(ed->primary_sel)) {
        return ed->primary_sel;
    }
    for (int ord = ed->profile.num_widgets - 1; ord >= 0; --ord) {
        const int idx = ed->profile.draw_order[ord];
        if (hitOne(idx)) return idx;
    }
    return -1;
}

int HitTestCanvasWidget(const hud_editor_t *ed, float cx, float cy, bool allow_fullscreen_only)
{
    const int ix = (int)std::lroundf(cx);
    const int iy = (int)std::lroundf(cy);
    for (int ord = ed->profile.num_widgets - 1; ord >= 0; --ord) {
        const int idx = ed->profile.draw_order[ord];
        if (idx < 0 || idx >= ed->profile.num_widgets) continue;
        if (!IsWidgetEditorVisible(ed, idx)) continue;
        const hud_widget_t &w = ed->profile.widgets[idx];
        hud_rect_t r = { w.resolved_x, w.resolved_y, w.resolved_w, w.resolved_h };
        if (r.w < 8) { r.x -= 4; r.w = 8; }
        if (r.h < 8) { r.y -= 4; r.h = 8; }
        if (!HudUiPointInRect(ix, iy, r)) continue;

        // Fullscreen overlays are selected via the Outliner so blank canvas clicks deselect & marquee cleanly.
        if (!allow_fullscreen_only && IsFullScreenOverlay(w, ed->last_vid_w, ed->last_vid_h)) {
            continue;
        }
        return idx;
    }
    return -1;
}

void CycleTabSelection(hud_editor_t *ed)
{
    float cx = 0.0f, cy = 0.0f;
    HudEditor_ScreenToCanvas(ed, (float)ed->ui.mouse_x, (float)ed->ui.mouse_y, &cx, &cy);
    const int ix = (int)std::lroundf(cx);
    const int iy = (int)std::lroundf(cy);

    int hits[HUD_MAX_WIDGETS];
    int nhits = 0;
    for (int ord = ed->profile.num_widgets - 1; ord >= 0; --ord) {
        const int idx = ed->profile.draw_order[ord];
        if (idx < 0 || idx >= ed->profile.num_widgets) continue;
        if (!IsWidgetEditorVisible(ed, idx)) continue;
        const hud_widget_t &w = ed->profile.widgets[idx];
        if (IsFullScreenOverlay(w, ed->last_vid_w, ed->last_vid_h)) continue;
        hud_rect_t r = { w.resolved_x, w.resolved_y, w.resolved_w, w.resolved_h };
        if (HudUiPointInRect(ix, iy, r)) {
            hits[nhits++] = idx;
        }
    }
    if (nhits > 0) {
        int pos = -1;
        for (int i = 0; i < nhits; ++i) {
            if (hits[i] == ed->primary_sel) {
                pos = i;
                break;
            }
        }
        SelectSingle(ed, hits[(pos + 1) % nhits]);
    } else if (ed->profile.num_widgets > 0) {
        SelectSingle(ed, (ed->primary_sel + 1) % ed->profile.num_widgets);
    }
}

void ComputeSnappedDelta(hud_editor_t *ed, int primary_idx, float raw_dx_px, float raw_dy_px,
                         float *out_dx_px, float *out_dy_px)
{
    ed->num_snap_guides = 0;
    float dx = raw_dx_px;
    float dy = raw_dy_px;

    if (ed->ui.alt_down || primary_idx < 0 || primary_idx >= ed->profile.num_widgets) {
        *out_dx_px = dx;
        *out_dy_px = dy;
        return;
    }

    const float scale = (ed->preview_scale > 1e-4f) ? ed->preview_scale : 1.0f;
    const float thresh = (6.0f * ed->ui.ui_scale) / scale;
    const hud_rect_t &orig = ed->drag_orig_rect;
    const float cand_x[3] = {
        (float)orig.x + dx,
        (float)orig.x + (float)orig.w * 0.5f + dx,
        (float)(orig.x + orig.w) + dx
    };
    const float cand_y[3] = {
        (float)orig.y + dy,
        (float)orig.y + (float)orig.h * 0.5f + dy,
        (float)(orig.y + orig.h) + dy
    };

    float best_dx_err = thresh + 1.0f;
    float best_dx_adj = 0.0f;
    int best_vx = 0;
    bool best_vx_center = false;
    bool snapped_x = false;

    float best_dy_err = thresh + 1.0f;
    float best_dy_adj = 0.0f;
    int best_vy = 0;
    bool best_vy_center = false;
    bool snapped_y = false;

    auto tryTargetX = [&](float target_x, bool is_center) {
        for (int k = 0; k < 3; ++k) {
            const float err = std::fabs(cand_x[k] - target_x);
            if (err < best_dx_err) {
                best_dx_err = err;
                best_dx_adj = target_x - cand_x[k];
                best_vx = (int)std::lroundf(target_x);
                best_vx_center = is_center;
                snapped_x = true;
            }
        }
    };
    auto tryTargetY = [&](float target_y, bool is_center) {
        for (int k = 0; k < 3; ++k) {
            const float err = std::fabs(cand_y[k] - target_y);
            if (err < best_dy_err) {
                best_dy_err = err;
                best_dy_adj = target_y - cand_y[k];
                best_vy = (int)std::lroundf(target_y);
                best_vy_center = is_center;
                snapped_y = true;
            }
        }
    };

    tryTargetX(ed->viewport.safe_x, false);
    tryTargetX(ed->viewport.safe_x + ed->viewport.safe_w, false);
    tryTargetX((float)ed->viewport.vid_w * 0.5f, true);

    tryTargetY(ed->viewport.safe_y, false);
    tryTargetY(ed->viewport.safe_y + ed->viewport.safe_h, false);
    tryTargetY((float)ed->viewport.vid_h * 0.5f, true);

    for (int i = 0; i < ed->profile.num_widgets; ++i) {
        if (ed->selected[i]) continue;
        if (!IsWidgetEditorVisible(ed, i)) continue;
        const hud_widget_t &sib = ed->profile.widgets[i];
        if (IsFullScreenOverlay(sib, ed->last_vid_w, ed->last_vid_h)) continue;
        tryTargetX((float)sib.resolved_x, false);
        tryTargetX((float)sib.resolved_x + (float)sib.resolved_w * 0.5f, true);
        tryTargetX((float)(sib.resolved_x + sib.resolved_w), false);

        tryTargetY((float)sib.resolved_y, false);
        tryTargetY((float)sib.resolved_y + (float)sib.resolved_h * 0.5f, true);
        tryTargetY((float)(sib.resolved_y + sib.resolved_h), false);
    }

    const float grid_px = ed->profile.editor_grid_size * ed->viewport.unit_px;
    const float origin_x = ed->viewport.safe_x;
    const float origin_y = ed->viewport.safe_y;
    const int piv_x = ClampI((int)ed->profile.widgets[primary_idx].pivot_h, 0, 2);
    const int piv_y = ClampI((int)ed->profile.widgets[primary_idx].pivot_v, 0, 2);

    if (snapped_x) {
        dx += best_dx_adj;
        if (ed->num_snap_guides < 4) {
            ed->snap_guides[ed->num_snap_guides].vertical = true;
            ed->snap_guides[ed->num_snap_guides].pos_px = best_vx;
            ed->snap_guides[ed->num_snap_guides].is_center = best_vx_center;
            ++ed->num_snap_guides;
        }
    } else if (grid_px >= 0.5f) {
        const float snapped_piv_x = origin_x + std::floor((cand_x[piv_x] - origin_x) / grid_px + 0.5f) * grid_px;
        dx += snapped_piv_x - cand_x[piv_x];
    }

    if (snapped_y) {
        dy += best_dy_adj;
        if (ed->num_snap_guides < 4) {
            ed->snap_guides[ed->num_snap_guides].vertical = false;
            ed->snap_guides[ed->num_snap_guides].pos_px = best_vy;
            ed->snap_guides[ed->num_snap_guides].is_center = best_vy_center;
            ++ed->num_snap_guides;
        }
    } else if (grid_px >= 0.5f) {
        const float snapped_piv_y = origin_y + std::floor((cand_y[piv_y] - origin_y) / grid_px + 0.5f) * grid_px;
        dy += snapped_piv_y - cand_y[piv_y];
    }

    *out_dx_px = dx;
    *out_dy_px = dy;
}

// Phase A: Continue active pan / marquee / widget drag BEFORE HudLayoutProfile
void UpdateCanvasPhaseA(hud_editor_t *ed)
{
    ed->num_snap_guides = 0;

    if (ed->pan_active) {
        const bool held = ed->pan_via_mouse3 ? ed->mmouse_down : ed->ui.mouse_down;
        if (!held) {
            ed->pan_active = false;
        } else {
            ed->canvas_pan_x = ed->pan_start_x + (float)(ed->ui.mouse_x - ed->pan_start_mx);
            ed->canvas_pan_y = ed->pan_start_y + (float)(ed->ui.mouse_y - ed->pan_start_my);
            UpdatePreviewTransform(ed);
        }
        return;
    }

    if (ed->marquee_active) {
        HudEditor_ScreenToCanvas(ed, (float)ed->ui.mouse_x, (float)ed->ui.mouse_y,
                                 &ed->marquee_cur_cx, &ed->marquee_cur_cy);
        if (!ed->ui.mouse_down) {
            const float x0 = (std::min)(ed->marquee_start_cx, ed->marquee_cur_cx);
            const float x1 = (std::max)(ed->marquee_start_cx, ed->marquee_cur_cx);
            const float y0 = (std::min)(ed->marquee_start_cy, ed->marquee_cur_cy);
            const float y1 = (std::max)(ed->marquee_start_cy, ed->marquee_cur_cy);
            if (!ed->marquee_additive) {
                ClearSelection(ed);
            }
            if ((x1 - x0) >= 3.0f || (y1 - y0) >= 3.0f) {
                for (int i = 0; i < ed->profile.num_widgets; ++i) {
                    if (!IsWidgetEditorVisible(ed, i)) continue;
                    const hud_widget_t &w = ed->profile.widgets[i];
                    if (IsFullScreenOverlay(w, ed->last_vid_w, ed->last_vid_h)) continue;
                    const float wx0 = (float)w.resolved_x;
                    const float wy0 = (float)w.resolved_y;
                    const float wx1 = wx0 + (float)w.resolved_w;
                    const float wy1 = wy0 + (float)w.resolved_h;
                    if (wx1 >= x0 && wx0 <= x1 && wy1 >= y0 && wy0 <= y1) {
                        ed->selected[i] = true;
                        if (ed->primary_sel < 0) {
                            ed->primary_sel = i;
                            ed->outliner_scroll_to_idx = i;
                        }
                    }
                }
            }
            ed->marquee_active = false;
        }
        return;
    }

    if (ed->drag_mode == DRAG_NONE) {
        return;
    }

    if (!ed->ui.mouse_down) {
        if (ed->drag_dirty) {
            HudEditor_PushUndoSnapshot(ed);
        }
        ed->drag_mode = DRAG_NONE;
        ed->drag_dirty = false;
        return;
    }

    float cur_cx = 0.0f, cur_cy = 0.0f;
    HudEditor_ScreenToCanvas(ed, (float)ed->ui.mouse_x, (float)ed->ui.mouse_y, &cur_cx, &cur_cy);
    const float raw_dx = cur_cx - ed->drag_start_cx;
    const float raw_dy = cur_cy - ed->drag_start_cy;

    if (ed->drag_mode == DRAG_MOVE) {
        ed->cursor_shape = CUR_MOVE;
        float snap_dx = raw_dx;
        float snap_dy = raw_dy;
        ComputeSnappedDelta(ed, ed->primary_sel, raw_dx, raw_dy, &snap_dx, &snap_dy);

        for (int i = 0; i < ed->profile.num_widgets; ++i) {
            if (!ed->selected[i]) continue;
            if (HasSelectedAncestor(ed, i)) continue;
            hud_widget_t &w = ed->profile.widgets[i];
            if (w.locked) continue;
            const hud_rect_t pr = WidgetParentRect(&ed->profile, &ed->viewport, &w);
            w.x.value = ed->drag_orig[i].x.value +
                        PixelsToDimDelta(snap_dx, w.x.unit, ed->viewport.unit_px, (float)pr.w);
            w.y.value = ed->drag_orig[i].y.value +
                        PixelsToDimDelta(snap_dy, w.y.unit, ed->viewport.unit_px, (float)pr.h);
            ed->drag_dirty = true;
        }
    } else if (ed->primary_sel >= 0 && ed->primary_sel < ed->profile.num_widgets) {
        const int idx = ed->primary_sel;
        hud_widget_t &w = ed->profile.widgets[idx];
        if (!w.locked) {
            const int h_idx = (int)ed->drag_mode - (int)DRAG_RESIZE_NW;
            ed->cursor_shape = CursorForHandle(h_idx);

            const bool has_left  = (ed->drag_mode == DRAG_RESIZE_NW || ed->drag_mode == DRAG_RESIZE_W || ed->drag_mode == DRAG_RESIZE_SW);
            const bool has_right = (ed->drag_mode == DRAG_RESIZE_NE || ed->drag_mode == DRAG_RESIZE_E || ed->drag_mode == DRAG_RESIZE_SE);
            const bool has_top   = (ed->drag_mode == DRAG_RESIZE_NW || ed->drag_mode == DRAG_RESIZE_N || ed->drag_mode == DRAG_RESIZE_NE);
            const bool has_bot   = (ed->drag_mode == DRAG_RESIZE_SW || ed->drag_mode == DRAG_RESIZE_S || ed->drag_mode == DRAG_RESIZE_SE);

            const hud_rect_t pr = WidgetParentRect(&ed->profile, &ed->viewport, &w);
            float dx_px = raw_dx;
            float dy_px = raw_dy;

            const float grid_px = ed->profile.editor_grid_size * ed->viewport.unit_px;
            if (!ed->ui.alt_down) {
                const float scale = (ed->preview_scale > 1e-4f) ? ed->preview_scale : 1.0f;
                const float thresh = (6.0f * ed->ui.ui_scale) / scale;
                const hud_rect_t &orig = ed->drag_orig_rect;

                if (has_left || has_right) {
                    const float base_edge_x = has_left ? (float)orig.x : (float)(orig.x + orig.w);
                    const float cand_x = base_edge_x + dx_px;
                    float best_err = thresh + 1.0f;
                    float best_target = cand_x;
                    bool best_center = false;
                    bool snapped_x = false;

                    auto tryResizeX = [&](float target_x, bool is_center) {
                        const float err = std::fabs(cand_x - target_x);
                        if (err < best_err) {
                            best_err = err;
                            best_target = target_x;
                            best_center = is_center;
                            snapped_x = true;
                        }
                    };
                    tryResizeX(ed->viewport.safe_x, false);
                    tryResizeX(ed->viewport.safe_x + ed->viewport.safe_w, false);
                    tryResizeX((float)ed->viewport.vid_w * 0.5f, true);
                    for (int i = 0; i < ed->profile.num_widgets; ++i) {
                        if (ed->selected[i] || !IsWidgetEditorVisible(ed, i)) continue;
                        const hud_widget_t &sib = ed->profile.widgets[i];
                        if (IsFullScreenOverlay(sib, ed->last_vid_w, ed->last_vid_h)) continue;
                        tryResizeX((float)sib.resolved_x, false);
                        tryResizeX((float)sib.resolved_x + (float)sib.resolved_w * 0.5f, true);
                        tryResizeX((float)(sib.resolved_x + sib.resolved_w), false);
                    }
                    if (snapped_x) {
                        dx_px += best_target - cand_x;
                        if (ed->num_snap_guides < 4) {
                            ed->snap_guides[ed->num_snap_guides].vertical = true;
                            ed->snap_guides[ed->num_snap_guides].pos_px = (int)std::lroundf(best_target);
                            ed->snap_guides[ed->num_snap_guides].is_center = best_center;
                            ++ed->num_snap_guides;
                        }
                    } else if (grid_px >= 0.5f) {
                        const float origin_x = ed->viewport.safe_x;
                        const float snapped_edge = origin_x + std::floor((cand_x - origin_x) / grid_px + 0.5f) * grid_px;
                        dx_px = snapped_edge - base_edge_x;
                    }
                }

                if (has_top || has_bot) {
                    const float base_edge_y = has_top ? (float)orig.y : (float)(orig.y + orig.h);
                    const float cand_y = base_edge_y + dy_px;
                    float best_err = thresh + 1.0f;
                    float best_target = cand_y;
                    bool best_center = false;
                    bool snapped_y = false;

                    auto tryResizeY = [&](float target_y, bool is_center) {
                        const float err = std::fabs(cand_y - target_y);
                        if (err < best_err) {
                            best_err = err;
                            best_target = target_y;
                            best_center = is_center;
                            snapped_y = true;
                        }
                    };
                    tryResizeY(ed->viewport.safe_y, false);
                    tryResizeY(ed->viewport.safe_y + ed->viewport.safe_h, false);
                    tryResizeY((float)ed->viewport.vid_h * 0.5f, true);
                    for (int i = 0; i < ed->profile.num_widgets; ++i) {
                        if (ed->selected[i] || !IsWidgetEditorVisible(ed, i)) continue;
                        const hud_widget_t &sib = ed->profile.widgets[i];
                        if (IsFullScreenOverlay(sib, ed->last_vid_w, ed->last_vid_h)) continue;
                        tryResizeY((float)sib.resolved_y, false);
                        tryResizeY((float)sib.resolved_y + (float)sib.resolved_h * 0.5f, true);
                        tryResizeY((float)(sib.resolved_y + sib.resolved_h), false);
                    }
                    if (snapped_y) {
                        dy_px += best_target - cand_y;
                        if (ed->num_snap_guides < 4) {
                            ed->snap_guides[ed->num_snap_guides].vertical = false;
                            ed->snap_guides[ed->num_snap_guides].pos_px = (int)std::lroundf(best_target);
                            ed->snap_guides[ed->num_snap_guides].is_center = best_center;
                            ++ed->num_snap_guides;
                        }
                    } else if (grid_px >= 0.5f) {
                        const float origin_y = ed->viewport.safe_y;
                        const float snapped_edge = origin_y + std::floor((cand_y - origin_y) / grid_px + 0.5f) * grid_px;
                        dy_px = snapped_edge - base_edge_y;
                    }
                }
            }

            const float raw_left_d  = has_left  ? dx_px : 0.0f;
            const float raw_right_d = has_right ? dx_px : 0.0f;
            const float raw_top_d   = has_top   ? dy_px : 0.0f;
            const float raw_bot_d   = has_bot   ? dy_px : 0.0f;

            const float raw_dw_px = raw_right_d - raw_left_d;
            const float raw_dh_px = raw_bot_d - raw_top_d;

            const float orig_w_px = DimValueToPx(ed->drag_orig[idx].w.value, w.w.unit, ed->viewport.unit_px, (float)pr.w);
            const float orig_h_px = DimValueToPx(ed->drag_orig[idx].h.value, w.h.unit, ed->viewport.unit_px, (float)pr.h);
            const float min_px = (std::max)(4.0f, 2.0f * ed->viewport.unit_px);

            const float clamped_w_px = (has_left || has_right) ? (std::max)(min_px, orig_w_px + raw_dw_px) : orig_w_px;
            const float clamped_h_px = (has_top  || has_bot)   ? (std::max)(min_px, orig_h_px + raw_dh_px) : orig_h_px;
            const float clamped_dw_px = clamped_w_px - orig_w_px;
            const float clamped_dh_px = clamped_h_px - orig_h_px;

            const float left_d = has_left ? -clamped_dw_px : 0.0f;
            const float top_d  = has_top  ? -clamped_dh_px : 0.0f;

            const float piv_x = (w.pivot_h == HUD_ANCHOR_LEFT) ? 0.0f : ((w.pivot_h == HUD_ANCHOR_CENTER) ? 0.5f : 1.0f);
            const float piv_y = (w.pivot_v == HUD_ANCHOR_TOP) ? 0.0f : ((w.pivot_v == HUD_ANCHOR_MIDDLE) ? 0.5f : 1.0f);
            const float pos_dx_px = left_d + clamped_dw_px * piv_x;
            const float pos_dy_px = top_d + clamped_dh_px * piv_y;

            if (has_left || has_right) {
                w.w.value = PixelsToDimDelta(clamped_w_px, w.w.unit, ed->viewport.unit_px, (float)pr.w);
                w.x.value = ed->drag_orig[idx].x.value +
                            PixelsToDimDelta(pos_dx_px, w.x.unit, ed->viewport.unit_px, (float)pr.w);
            }
            if (has_top || has_bot) {
                w.h.value = PixelsToDimDelta(clamped_h_px, w.h.unit, ed->viewport.unit_px, (float)pr.h);
                w.y.value = ed->drag_orig[idx].y.value +
                            PixelsToDimDelta(pos_dy_px, w.y.unit, ed->viewport.unit_px, (float)pr.h);
            }
            ed->drag_dirty = true;
        }
    }
}

// Phase B: New click, hover, wheel zoom (post-chrome, strictly guarded)
void UpdateCanvasPhaseB(hud_editor_t *ed, const hud_rect_t &toolbar_r, const hud_rect_t &banner_r,
                        const hud_rect_t &status_r, const hud_rect_t &panel_r)
{
    if (ed->drag_mode != DRAG_NONE || ed->pan_active || ed->marquee_active) {
        return;
    }

    ed->cursor_shape = CUR_ARROW;
    const int mx = ed->ui.mouse_x;
    const int my = ed->ui.mouse_y;
    const bool in_chrome = HudUiPointInRect(mx, my, toolbar_r) ||
                           (banner_r.h > 0 && HudUiPointInRect(mx, my, banner_r)) ||
                           HudUiPointInRect(mx, my, status_r) ||
                           (!ed->panel_collapsed && HudUiPointInRect(mx, my, panel_r));

    if (ed->ui.pointer_over_ui || HudUiHasOpenPopup(&ed->ui) || ed->add_menu_open ||
        ed->save_as_open || ed->dirty_confirm_open || ed->help_modal_open ||
        ed->legacy_import_modal_open || in_chrome ||
        !HudUiPointInRect(mx, my, ed->canvas_box)) {
        ed->hovered_widget = -1;
        return;
    }

    // Cursor-anchored scroll wheel zoom
    if (ed->ui.wheel_delta != 0) {
        float cx = 0.0f, cy = 0.0f;
        HudEditor_ScreenToCanvas(ed, (float)mx, (float)my, &cx, &cy);
        const float factor = (ed->ui.wheel_delta > 0) ? 1.12f : (1.0f / 1.12f);
        ed->canvas_zoom = ClampF(ed->canvas_zoom * factor, 0.5f, 4.0f);

        const float s = ed->ui.ui_scale;
        float new_ox = 0.0f, new_oy = 0.0f, new_scale = 1.0f, base_ox = 0.0f, base_oy = 0.0f;
        ComputeTransformForZoom(ed, ed->last_vid_w, ed->last_vid_h, s, ed->canvas_box,
                                ed->canvas_zoom, 0.0f, 0.0f, &new_ox, &new_oy, &new_scale,
                                &base_ox, &base_oy);
        ed->canvas_pan_x = (float)mx - cx * new_scale - base_ox;
        ed->canvas_pan_y = (float)my - cy * new_scale - base_oy;
        UpdatePreviewTransform(ed);
    }

    // Panning via Middle-mouse or Space + Left-drag
    if (ed->mmouse_pressed || (ed->space_down && ed->ui.mouse_pressed)) {
        ed->cursor_shape = CUR_MOVE;
        ed->pan_active = true;
        ed->pan_via_mouse3 = ed->mmouse_pressed;
        ed->pan_start_mx = mx;
        ed->pan_start_my = my;
        ed->pan_start_x = ed->canvas_pan_x;
        ed->pan_start_y = ed->canvas_pan_y;
        return;
    }

    const int handle_half = ClampI((int)std::lroundf(4.0f * ed->ui.ui_scale), 3, 6);

    // Check resize handles on primary selected unlocked visible widget (screen-space rects for crisp hit target)
    if (!ed->clean_preview && ed->primary_sel >= 0 && ed->primary_sel < ed->profile.num_widgets &&
        IsWidgetEditorVisible(ed, ed->primary_sel)) {
        const hud_widget_t &pw = ed->profile.widgets[ed->primary_sel];
        if (pw.enabled && !pw.locked) {
            for (int h = 0; h < 8; ++h) {
                float hcx = 0.0f, hcy = 0.0f, hsx = 0.0f, hsy = 0.0f;
                HandleCanvasCoords(pw, h, &hcx, &hcy);
                HudEditor_CanvasToScreen(ed, hcx, hcy, &hsx, &hsy);
                const hud_rect_t hr = {
                    (int)std::lroundf(hsx) - (handle_half + 2),
                    (int)std::lroundf(hsy) - (handle_half + 2),
                    (handle_half + 2) * 2 + 1,
                    (handle_half + 2) * 2 + 1
                };
                if (HudUiPointInRect(mx, my, hr)) {
                    ed->cursor_shape = CursorForHandle(h);
                    if (ed->ui.mouse_pressed) {
                        ed->ui.focus_text_id = 0;
                        ed->drag_mode = (hud_ed_drag_mode_t)((int)DRAG_RESIZE_NW + h);
                        HudEditor_ScreenToCanvas(ed, (float)mx, (float)my, &ed->drag_start_cx, &ed->drag_start_cy);
                        ed->drag_dirty = false;
                        ed->drag_orig_rect.x = pw.resolved_x;
                        ed->drag_orig_rect.y = pw.resolved_y;
                        ed->drag_orig_rect.w = pw.resolved_w;
                        ed->drag_orig_rect.h = pw.resolved_h;
                        ed->drag_orig[ed->primary_sel].x = pw.x;
                        ed->drag_orig[ed->primary_sel].y = pw.y;
                        ed->drag_orig[ed->primary_sel].w = pw.w;
                        ed->drag_orig[ed->primary_sel].h = pw.h;
                    }
                    return;
                }
            }
        }
    }

    float cx = 0.0f, cy = 0.0f;
    HudEditor_ScreenToCanvas(ed, (float)mx, (float)my, &cx, &cy);
    const int sel_hit = (!ed->ui.shift_down) ? HitTestSelectedCanvasWidget(ed, cx, cy) : -1;
    ed->hovered_widget = (sel_hit >= 0) ? sel_hit : HitTestCanvasWidget(ed, cx, cy, false);
    if (ed->hovered_widget >= 0 && !ed->profile.widgets[ed->hovered_widget].locked) {
        ed->cursor_shape = CUR_MOVE;
    }

    if (ed->ui.mouse_pressed && !ed->ui.any_control_interacted) {
        ed->ui.focus_text_id = 0;
        if (ed->hovered_widget >= 0) {
            const int hit = ed->hovered_widget;
            if (ed->ui.shift_down) {
                ed->selected[hit] = !ed->selected[hit];
                if (ed->selected[hit]) {
                    if (ed->primary_sel != hit) {
                        HudEditor_FlushColorPicker(ed);
                    }
                    ed->primary_sel = hit;
                    ed->outliner_scroll_to_idx = hit;
                } else {
                    ClampSelection(ed);
                }
            } else if (!ed->selected[hit]) {
                SelectSingle(ed, hit);
            } else {
                if (ed->primary_sel != hit) {
                    HudEditor_FlushColorPicker(ed);
                }
                ed->primary_sel = hit;
                ed->outliner_scroll_to_idx = hit;
            }

            if (ed->primary_sel >= 0 && !ed->profile.widgets[ed->primary_sel].locked) {
                ed->drag_mode = DRAG_MOVE;
                ed->drag_start_cx = cx;
                ed->drag_start_cy = cy;
                ed->drag_dirty = false;
                const hud_widget_t &pw = ed->profile.widgets[ed->primary_sel];
                ed->drag_orig_rect.x = pw.resolved_x;
                ed->drag_orig_rect.y = pw.resolved_y;
                ed->drag_orig_rect.w = pw.resolved_w;
                ed->drag_orig_rect.h = pw.resolved_h;
                for (int i = 0; i < ed->profile.num_widgets; ++i) {
                    ed->drag_orig[i].x = ed->profile.widgets[i].x;
                    ed->drag_orig[i].y = ed->profile.widgets[i].y;
                    ed->drag_orig[i].w = ed->profile.widgets[i].w;
                    ed->drag_orig[i].h = ed->profile.widgets[i].h;
                }
            }
        } else {
            if (!ed->ui.shift_down) {
                ClearSelection(ed);
            }
            ed->marquee_active = true;
            ed->marquee_additive = ed->ui.shift_down;
            ed->marquee_start_cx = cx;
            ed->marquee_start_cy = cy;
            ed->marquee_cur_cx = cx;
            ed->marquee_cur_cy = cy;
        }
    }
}

void DrawWorkspaceBackdrop(hud_editor_t *ed, bool in_game)
{
    const hud_host_t *host = &ed->host;
    if (in_game) {
        if (ed->ingame_dim > 0.005f) {
            const float dim_col[4] = { 0.0f, 0.0f, 0.0f, ClampF(ed->ingame_dim, 0.0f, 0.80f) };
            HudDrawRect(host, ed->canvas_box.x, ed->canvas_box.y, ed->canvas_box.w, ed->canvas_box.h, dim_col);
        }
        return;
    }

    HudDrawRect(host, ed->canvas_box.x, ed->canvas_box.y, ed->canvas_box.w, ed->canvas_box.h, kColWorkspaceBg);

    if (!HudPushScissor(host, ed->canvas_box.x, ed->canvas_box.y, ed->canvas_box.w, ed->canvas_box.h)) {
        return;
    }

    float sx0 = 0.0f, sy0 = 0.0f, sx1 = 0.0f, sy1 = 0.0f;
    HudEditor_CanvasToScreen(ed, 0.0f, 0.0f, &sx0, &sy0);
    HudEditor_CanvasToScreen(ed, (float)ed->last_vid_w, (float)ed->last_vid_h, &sx1, &sy1);
    const int vx = (int)std::lroundf(sx0);
    const int vy = (int)std::lroundf(sy0);
    const int vw = (int)std::lroundf(sx1) - vx;
    const int vh = (int)std::lroundf(sy1) - vy;

    // Subtle bezel drop shadow when fitted/zoomed
    if (ed->fit_mode || std::fabs(ed->canvas_zoom - 1.0f) > 1e-3f) {
        HudDrawRect(host, vx + 4, vy + 5, vw, vh, kColBezelShadow);
    }

    if (ed->backdrop_mode == 3) {
        const int cell = ClampI((int)std::lroundf(16.0f * ed->ui.ui_scale), 8, 32);
        HudDrawRect(host, vx, vy, vw, vh, kColCheckerA);
        if (HudPushScissor(host, vx, vy, vw, vh)) {
            const int vis_x0 = (std::max)(vx, ed->canvas_box.x);
            const int vis_y0 = (std::max)(vy, ed->canvas_box.y);
            const int vis_x1 = (std::min)(vx + vw, ed->canvas_box.x + ed->canvas_box.w);
            const int vis_y1 = (std::min)(vy + vh, ed->canvas_box.y + ed->canvas_box.h);
            if (vis_x1 > vis_x0 && vis_y1 > vis_y0) {
                const int first_row = (vis_y0 - vy) / cell;
                const int start_y = vy + first_row * cell;
                const shader_s *white = host->WhiteShader ? host->WhiteShader() : nullptr;
                if (host->DrawPoly2D && white) {
                    static const int kMaxBatchQuads = 32;
                    float verts[kMaxBatchQuads * 4][4];
                    float st[kMaxBatchQuads * 4][2];
                    std::uint8_t colors[kMaxBatchQuads * 4][4];
                    unsigned short elems[kMaxBatchQuads * 6];
                    const std::uint8_t br = (std::uint8_t)ClampI((int)std::lroundf(kColCheckerB[0] * 255.0f), 0, 255);
                    const std::uint8_t bg = (std::uint8_t)ClampI((int)std::lroundf(kColCheckerB[1] * 255.0f), 0, 255);
                    const std::uint8_t bb = (std::uint8_t)ClampI((int)std::lroundf(kColCheckerB[2] * 255.0f), 0, 255);
                    const std::uint8_t ba = (std::uint8_t)ClampI((int)std::lroundf(kColCheckerB[3] * 255.0f), 0, 255);
                    int q = 0;
                    auto flushBatch = [&]() {
                        if (q <= 0) return;
                        host->DrawPoly2D(q * 4, verts, st, colors, q * 6, elems, white);
                        q = 0;
                    };
                    for (int y = start_y, row = first_row; y < vis_y1; y += cell, ++row) {
                        const int row_x0 = vx + ((row & 1) ? cell : 0);
                        const int col_off = (vis_x0 > row_x0) ? (((vis_x0 - row_x0) / (cell * 2)) * (cell * 2)) : 0;
                        for (int x = row_x0 + col_off; x < vis_x1; x += cell * 2) {
                            const float fx0 = (float)x;
                            const float fy0 = (float)y;
                            const float fx1 = (float)(x + cell);
                            const float fy1 = (float)(y + cell);
                            const int v0 = q * 4;
                            const int e0 = q * 6;
                            verts[v0 + 0][0] = fx0; verts[v0 + 0][1] = fy0; verts[v0 + 0][2] = 0.0f; verts[v0 + 0][3] = 1.0f;
                            verts[v0 + 1][0] = fx1; verts[v0 + 1][1] = fy0; verts[v0 + 1][2] = 0.0f; verts[v0 + 1][3] = 1.0f;
                            verts[v0 + 2][0] = fx1; verts[v0 + 2][1] = fy1; verts[v0 + 2][2] = 0.0f; verts[v0 + 2][3] = 1.0f;
                            verts[v0 + 3][0] = fx0; verts[v0 + 3][1] = fy1; verts[v0 + 3][2] = 0.0f; verts[v0 + 3][3] = 1.0f;
                            for (int k = 0; k < 4; ++k) {
                                st[v0 + k][0] = 0.5f;
                                st[v0 + k][1] = 0.5f;
                                colors[v0 + k][0] = br;
                                colors[v0 + k][1] = bg;
                                colors[v0 + k][2] = bb;
                                colors[v0 + k][3] = ba;
                            }
                            elems[e0 + 0] = (unsigned short)(v0 + 0);
                            elems[e0 + 1] = (unsigned short)(v0 + 1);
                            elems[e0 + 2] = (unsigned short)(v0 + 2);
                            elems[e0 + 3] = (unsigned short)(v0 + 0);
                            elems[e0 + 4] = (unsigned short)(v0 + 2);
                            elems[e0 + 5] = (unsigned short)(v0 + 3);
                            ++q;
                            if (q == kMaxBatchQuads) {
                                flushBatch();
                            }
                        }
                    }
                    flushBatch();
                } else {
                    for (int y = start_y, row = first_row; y < vis_y1; y += cell, ++row) {
                        const int row_x0 = vx + ((row & 1) ? cell : 0);
                        const int col_off = (vis_x0 > row_x0) ? (((vis_x0 - row_x0) / (cell * 2)) * (cell * 2)) : 0;
                        for (int x = row_x0 + col_off; x < vis_x1; x += cell * 2) {
                            HudDrawRect(host, x, y, cell, cell, kColCheckerB);
                        }
                    }
                }
            }
            HudPopScissor(host);
        }
    } else {
        const float *bg = kColBackdropDark;
        if (ed->backdrop_mode == 1) bg = kColBackdropMid;
        else if (ed->backdrop_mode == 2) bg = kColBackdropLit;
        HudDrawRect(host, vx, vy, vw, vh, bg);
    }

    HudPopScissor(host);
}

void FormatWidgetDisplayName(const hud_widget_t &w, bool child_prefix, bool double_space,
                             bool include_lock, char *out, std::size_t cap)
{
    if (!out || cap == 0) return;
    const char *type_name = HudWidgetTypeToName(w.type);
    const bool same_name = (type_name && std::strcmp(w.id, type_name) == 0);
    const char *pfx = child_prefix ? "L " : "";
    const char *sfx = (include_lock && w.locked) ? " [LOCKED]" : "";
    if (same_name || !type_name || !type_name[0]) {
        std::snprintf(out, cap, "%s%s%s", pfx, w.id, sfx);
    } else {
        std::snprintf(out, cap, double_space ? "%s%s  (%s)%s" : "%s%s (%s)%s",
                      pfx, w.id, type_name, sfx);
    }
}

void DrawCanvasOverlays(hud_editor_t *ed)
{
    const hud_host_t *host = &ed->host;
    const float s = ed->ui.ui_scale;

    float v_x0 = 0.0f, v_y0 = 0.0f, v_x1 = 0.0f, v_y1 = 0.0f;
    HudEditor_CanvasToScreen(ed, 0.0f, 0.0f, &v_x0, &v_y0);
    HudEditor_CanvasToScreen(ed, (float)ed->last_vid_w, (float)ed->last_vid_h, &v_x1, &v_y1);
    const int ivx = (int)std::lroundf(v_x0);
    const int ivy = (int)std::lroundf(v_y0);
    const int ivw = (int)std::lroundf(v_x1) - ivx;
    const int ivh = (int)std::lroundf(v_y1) - ivy;

    // Optional grid lines (HUD-unit aligned to safe_x/safe_y, power-of-2 zoom-adaptive step, 4x major)
    if (ed->show_grid && ed->profile.editor_grid_size > 0.0f && ed->viewport.unit_px > 0.0f) {
        const float vis_hu = ComputeVisualGridStepHu(ed->profile.editor_grid_size,
                                                     ed->viewport.unit_px,
                                                     ed->preview_scale);
        const float step_px = vis_hu * ed->viewport.unit_px;
        if (step_px > 1e-3f) {
            static const float kColGridMinorLight[4] = { 0.10f, 0.08f, 0.14f, 0.08f };
            static const float kColGridMajorLight[4] = { 0.10f, 0.08f, 0.14f, 0.16f };
            const float *minor_col = (ed->backdrop_mode == 2) ? kColGridMinorLight : kColGridMinor;
            const float *major_col = (ed->backdrop_mode == 2) ? kColGridMajorLight : kColGridMajor;

            const float origin_x = ed->viewport.safe_x;
            const float origin_y = ed->viewport.safe_y;
            const int kx_min = (int)std::floor((0.0f - origin_x) / step_px) - 1;
            const int kx_max = (int)std::ceil(((float)ed->viewport.vid_w - origin_x) / step_px) + 1;
            for (int kx = kx_min; kx <= kx_max; ++kx) {
                const float gx = origin_x + (float)kx * step_px;
                if (gx < -0.5f || gx > (float)ed->viewport.vid_w + 0.5f) continue;
                const bool is_major = ((kx & 3) == 0);
                const float *col = is_major ? major_col : minor_col;
                float gs = 0.0f, gy_unused = 0.0f;
                HudEditor_CanvasToScreen(ed, gx, 0.0f, &gs, &gy_unused);
                HudDrawRect(host, (int)std::lroundf(gs), ivy, 1, ivh, col);
            }

            const int ky_min = (int)std::floor((0.0f - origin_y) / step_px) - 1;
            const int ky_max = (int)std::ceil(((float)ed->viewport.vid_h - origin_y) / step_px) + 1;
            for (int ky = ky_min; ky <= ky_max; ++ky) {
                const float gy = origin_y + (float)ky * step_px;
                if (gy < -0.5f || gy > (float)ed->viewport.vid_h + 0.5f) continue;
                const bool is_major = ((ky & 3) == 0);
                const float *col = is_major ? major_col : minor_col;
                float gx_unused = 0.0f, gs = 0.0f;
                HudEditor_CanvasToScreen(ed, 0.0f, gy, &gx_unused, &gs);
                HudDrawRect(host, ivx, (int)std::lroundf(gs), ivw, 1, col);
            }
        }
    }

    // Safe area frame & centerlines
    if (ed->show_safe_area) {
        float sx0 = 0.0f, sy0 = 0.0f, sx1 = 0.0f, sy1 = 0.0f;
        HudEditor_CanvasToScreen(ed, ed->viewport.safe_x, ed->viewport.safe_y, &sx0, &sy0);
        HudEditor_CanvasToScreen(ed, ed->viewport.safe_x + ed->viewport.safe_w,
                                 ed->viewport.safe_y + ed->viewport.safe_h, &sx1, &sy1);
        const int isx = (int)std::lroundf(sx0);
        const int isy = (int)std::lroundf(sy0);
        const int isw = (int)std::lroundf(sx1) - isx;
        const int ish = (int)std::lroundf(sy1) - isy;
        HudDrawBorder(host, isx, isy, isw, ish, 1, kColSafeArea);

        float mcx = 0.0f, mcy = 0.0f;
        HudEditor_CanvasToScreen(ed, (float)ed->last_vid_w * 0.5f, (float)ed->last_vid_h * 0.5f, &mcx, &mcy);
        const float center_col[4] = { 0.545f, 0.718f, 0.894f, 0.26f };
        HudDrawRect(host, (int)std::lroundf(mcx), isy, 1, ish, center_col);
        HudDrawRect(host, isx, (int)std::lroundf(mcy), isw, 1, center_col);
    }

    // Subtle amber accent border around preview-forced widgets (shown via All or Outliner eye override)
    for (int i = 0; i < ed->profile.num_widgets; ++i) {
        const hud_widget_t &w = ed->profile.widgets[i];
        if (!IsWidgetEditorVisible(ed, i) || IsWidgetActiveInPreset(w, &ed->telemetry)) continue;
        if (ed->selected[i]) continue;
        float rx0 = 0.0f, ry0 = 0.0f, rx1 = 0.0f, ry1 = 0.0f;
        HudEditor_CanvasToScreen(ed, (float)w.resolved_x, (float)w.resolved_y, &rx0, &ry0);
        HudEditor_CanvasToScreen(ed, (float)(w.resolved_x + w.resolved_w),
                                 (float)(w.resolved_y + w.resolved_h), &rx1, &ry1);
        const int x0 = (int)std::lroundf(rx0);
        const int y0 = (int)std::lroundf(ry0);
        HudDrawBorder(host, x0, y0, (int)std::lroundf(rx1) - x0, (int)std::lroundf(ry1) - y0, 1, kColHiddenOutline);
    }

    // Hover outline
    if (ed->hovered_widget >= 0 && ed->hovered_widget < ed->profile.num_widgets &&
        !ed->selected[ed->hovered_widget]) {
        const hud_widget_t &hw = ed->profile.widgets[ed->hovered_widget];
        float rx0 = 0.0f, ry0 = 0.0f, rx1 = 0.0f, ry1 = 0.0f;
        HudEditor_CanvasToScreen(ed, (float)hw.resolved_x, (float)hw.resolved_y, &rx0, &ry0);
        HudEditor_CanvasToScreen(ed, (float)(hw.resolved_x + hw.resolved_w),
                                 (float)(hw.resolved_y + hw.resolved_h), &rx1, &ry1);
        const int x0 = (int)std::lroundf(rx0);
        const int y0 = (int)std::lroundf(ry0);
        HudDrawBorder(host, x0, y0, (int)std::lroundf(rx1) - x0, (int)std::lroundf(ry1) - y0, 1, kColHoverOutline);
    }

    // Selection outlines
    const int handle_half = ClampI((int)std::lroundf(4.0f * s), 3, 6);
    for (int i = 0; i < ed->profile.num_widgets; ++i) {
        if (!ed->selected[i]) continue;
        const hud_widget_t &w = ed->profile.widgets[i];
        const bool is_primary = (i == ed->primary_sel);

        float rx0 = 0.0f, ry0 = 0.0f, rx1 = 0.0f, ry1 = 0.0f;
        HudEditor_CanvasToScreen(ed, (float)w.resolved_x, (float)w.resolved_y, &rx0, &ry0);
        HudEditor_CanvasToScreen(ed, (float)(w.resolved_x + w.resolved_w),
                                 (float)(w.resolved_y + w.resolved_h), &rx1, &ry1);
        const int sx0 = (int)std::lroundf(rx0);
        const int sy0 = (int)std::lroundf(ry0);
        const int sw = (int)std::lroundf(rx1) - sx0;
        const int sh = (int)std::lroundf(ry1) - sy0;

        HudDrawBorder(host, sx0 - 1, sy0 - 1, sw + 2, sh + 2,
                      is_primary ? 2 : 1, is_primary ? kColSelOutline : kColMultiOutline);

        if (is_primary) {
            if (!w.locked && IsWidgetEditorVisible(ed, i)) {
                for (int h = 0; h < 8; ++h) {
                    float hcx = 0.0f, hcy = 0.0f, hsx = 0.0f, hsy = 0.0f;
                    HandleCanvasCoords(w, h, &hcx, &hcy);
                    HudEditor_CanvasToScreen(ed, hcx, hcy, &hsx, &hsy);
                    const int hx = (int)std::lroundf(hsx) - handle_half;
                    const int hy = (int)std::lroundf(hsy) - handle_half;
                    const int hsz = handle_half * 2 + 1;
                    HudDrawRect(host, hx, hy, hsz, hsz, kColHandleFill);
                    HudDrawBorder(host, hx, hy, hsz, hsz, 1, kColHandleBorder);
                }
            }

            // Subtle dashed yellow/amber outline around enabled parent widget
            if (w.parent_index >= 0 && w.parent_index < ed->profile.num_widgets &&
                ed->profile.widgets[w.parent_index].enabled) {
                const hud_widget_t &pw_parent = ed->profile.widgets[w.parent_index];
                float px0 = 0.0f, py0 = 0.0f, px1 = 0.0f, py1 = 0.0f;
                HudEditor_CanvasToScreen(ed, (float)pw_parent.resolved_x, (float)pw_parent.resolved_y, &px0, &py0);
                HudEditor_CanvasToScreen(ed, (float)(pw_parent.resolved_x + pw_parent.resolved_w),
                                         (float)(pw_parent.resolved_y + pw_parent.resolved_h), &px1, &py1);
                const int ipx0 = (int)std::lroundf(px0);
                const int ipy0 = (int)std::lroundf(py0);
                const int ipx1 = (int)std::lroundf(px1);
                const int ipy1 = (int)std::lroundf(py1);
                const float pcol[4] = { 1.00f, 0.82f, 0.22f, 0.45f };
                const int dash = 5;
                const int pstep = 9;
                for (int dx = ipx0; dx < ipx1; dx += pstep) {
                    const int seg = (std::min)(dash, ipx1 - dx);
                    HudDrawRect(host, dx, ipy0, seg, 1, pcol);
                    HudDrawRect(host, dx, ipy1 - 1, seg, 1, pcol);
                }
                for (int dy = ipy0; dy < ipy1; dy += pstep) {
                    const int seg = (std::min)(dash, ipy1 - dy);
                    HudDrawRect(host, ipx0, dy, 1, seg, pcol);
                    HudDrawRect(host, ipx1 - 1, dy, 1, seg, pcol);
                }
            }

            // Font size live height guide while dragging font_size slider
            if (ed->font_drag_active && ed->font_drag_widget == i) {
                const int fpx = HudScaleFontPx(&ed->viewport, ed->font_drag_size);
                const float guide_h_screen = (float)fpx * ed->preview_scale;
                const int gy0 = sy0 + (sh - (int)std::lroundf(guide_h_screen)) / 2;
                const int gy1 = gy0 + (int)std::lroundf(guide_h_screen);
                const float guide_col[4] = { 1.0f, 0.85f, 0.25f, 0.90f };
                for (int dx = sx0 + 2; dx < sx0 + sw - 2; dx += 8) {
                    const int seg = (std::min)(4, sx0 + sw - 2 - dx);
                    HudDrawRect(host, dx, gy0, seg, 1, guide_col);
                    HudDrawRect(host, dx, gy1, seg, 1, guide_col);
                }
            }

            // Anchor & pivot indicator
            const hud_rect_t pr = WidgetParentRect(&ed->profile, &ed->viewport, &w);
            const hud_rect_t wr = { w.resolved_x, w.resolved_y, w.resolved_w, w.resolved_h };
            float acx = 0.0f, acy = 0.0f, pcx = 0.0f, pcy = 0.0f;
            AnchorCoord(pr, w.anchor_h, w.anchor_v, &acx, &acy);
            AnchorCoord(wr, w.pivot_h, w.pivot_v, &pcx, &pcy);
            float asx = 0.0f, asy = 0.0f, psx = 0.0f, psy = 0.0f;
            HudEditor_CanvasToScreen(ed, acx, acy, &asx, &asy);
            HudEditor_CanvasToScreen(ed, pcx, pcy, &psx, &psy);

            const float dist = std::hypot(asx - psx, asy - psy);
            if (dist >= 2.0f * s) {
                HudDrawLine(host, asx, asy, psx, psy, 1.2f, kColAnchorLine);
            }

            // Rotated diamond anchor marker via DrawPoly2D
            const float dr = 5.0f * s;
            if (host->DrawPoly2D && host->WhiteShader) {
                const float dverts[4][4] = {
                    { asx,      asy - dr, 0.0f, 1.0f },
                    { asx + dr, asy,      0.0f, 1.0f },
                    { asx,      asy + dr, 0.0f, 1.0f },
                    { asx - dr, asy,      0.0f, 1.0f }
                };
                const float dst[4][2] = { {0,0}, {1,0}, {1,1}, {0,1} };
                const std::uint8_t dcol[4][4] = {
                    {255, 209, 56, 245}, {255, 209, 56, 245}, {255, 209, 56, 245}, {255, 209, 56, 245}
                };
                const unsigned short delems[6] = { 0, 1, 2, 0, 2, 3 };
                host->DrawPoly2D(4, dverts, dst, dcol, 6, delems, host->WhiteShader());
                HudDrawLine(host, asx, asy - dr, asx + dr, asy, 1.2f, kColBackdropDark);
                HudDrawLine(host, asx + dr, asy, asx, asy + dr, 1.2f, kColBackdropDark);
                HudDrawLine(host, asx, asy + dr, asx - dr, asy, 1.2f, kColBackdropDark);
                HudDrawLine(host, asx - dr, asy, asx, asy - dr, 1.2f, kColBackdropDark);
            } else {
                const int iax = (int)std::lroundf(asx);
                const int iay = (int)std::lroundf(asy);
                HudDrawRect(host, iax - 4, iay - 4, 8, 8, kColAnchorFill);
            }

            // Pivot crosshair
            const int ipx = (int)std::lroundf(psx);
            const int ipy = (int)std::lroundf(psy);
            HudDrawRect(host, ipx - 5, ipy, 11, 1, kColSelOutline);
            HudDrawRect(host, ipx, ipy - 5, 1, 11, kColSelOutline);

            // Clamped dark rounded pill tag label
            if (ed->ui_font) {
                char tag[96];
                FormatWidgetDisplayName(w, false, false, true, tag, sizeof(tag));
                const int fh = (ed->ui.font_h > 0) ? ed->ui.font_h : 12;
                const int tw = (host->StrWidth) ? (int)host->StrWidth(tag, ed->ui_font, std::strlen(tag), 0) : 140;
                const int pill_w = tw + (int)std::lroundf(10.0f * s);
                const int pill_h = fh + (int)std::lroundf(4.0f * s);
                int lx = ClampI(sx0, ed->canvas_box.x + 2,
                                (std::max)(ed->canvas_box.x + 2, ed->canvas_box.x + ed->canvas_box.w - pill_w - 2));
                int ly = (sy0 - pill_h - 4 >= ed->canvas_box.y + 4) ? (sy0 - pill_h - 4) : (sy0 + sh + 4);
                ly = ClampI(ly, ed->canvas_box.y + 4,
                            (std::max)(ed->canvas_box.y + 4, ed->canvas_box.y + ed->canvas_box.h - pill_h - 2));
                HudUiDrawChromeBox(host, { lx, ly, pill_w, pill_h }, 3.0f * s, kColPillBg, kColSelOutline);
                HudDrawText(host, lx + pill_w / 2, ly + pill_h / 2, HUD_ALIGN_CENTER_MIDDLE,
                            tag, ed->ui_font, kColSelOutline, false);
            }
        }
    }

    // Active snap guides
    for (int i = 0; i < ed->num_snap_guides; ++i) {
        const hud_ed_snap_guide_t &g = ed->snap_guides[i];
        const float *col = g.is_center ? kColSnapCenter : kColSnapEdge;
        if (g.vertical) {
            float gsx = 0.0f, gy_unused = 0.0f;
            HudEditor_CanvasToScreen(ed, (float)g.pos_px, 0.0f, &gsx, &gy_unused);
            HudDrawRect(host, (int)std::lroundf(gsx), ivy, 1, ivh, col);
        } else {
            float gx_unused = 0.0f, gsy = 0.0f;
            HudEditor_CanvasToScreen(ed, 0.0f, (float)g.pos_px, &gx_unused, &gsy);
            HudDrawRect(host, ivx, (int)std::lroundf(gsy), ivw, 1, col);
        }
    }

    // Marquee selection box
    if (ed->marquee_active) {
        float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        HudEditor_CanvasToScreen(ed, (std::min)(ed->marquee_start_cx, ed->marquee_cur_cx),
                                 (std::min)(ed->marquee_start_cy, ed->marquee_cur_cy), &x0, &y0);
        HudEditor_CanvasToScreen(ed, (std::max)(ed->marquee_start_cx, ed->marquee_cur_cx),
                                 (std::max)(ed->marquee_start_cy, ed->marquee_cur_cy), &x1, &y1);
        const int mx0 = (int)std::lroundf(x0);
        const int my0 = (int)std::lroundf(y0);
        const int mw = (int)std::lroundf(x1) - mx0;
        const int mh = (int)std::lroundf(y1) - my0;
        const float mfill[4] = { 0.545f, 0.718f, 0.894f, 0.18f };
        HudDrawRect(host, mx0, my0, mw, mh, mfill);
        HudDrawBorder(host, mx0, my0, mw, mh, 1, kColSelOutline);
    }

    // Live drag readout pill near cursor
    if ((ed->drag_mode != DRAG_NONE) && ed->primary_sel >= 0 && ed->primary_sel < ed->profile.num_widgets && ed->ui_font) {
        const hud_widget_t &w = ed->profile.widgets[ed->primary_sel];
        auto unitStr = [](hud_unit_t u) -> const char * {
            if (u == HUD_UNIT_PCT) return "%";
            if (u == HUD_UNIT_PX) return "px";
            return "hu";
        };
        char info[128];
        std::snprintf(info, sizeof(info), "pos: %.1f%s, %.1f%s | %.1f%s x %.1f%s (%dx%dpx)",
                      (double)w.x.value, unitStr(w.x.unit),
                      (double)w.y.value, unitStr(w.y.unit),
                      (double)w.w.value, unitStr(w.w.unit),
                      (double)w.h.value, unitStr(w.h.unit),
                      w.resolved_w, w.resolved_h);
        const int fh = (ed->ui.font_h > 0) ? ed->ui.font_h : 12;
        const int tw = (host->StrWidth) ? (int)host->StrWidth(info, ed->ui_font, std::strlen(info), 0) : 220;
        const int pw = tw + (int)std::lroundf(12.0f * s);
        const int ph = fh + (int)std::lroundf(6.0f * s);
        int px = ed->ui.mouse_x + (int)std::lroundf(14.0f * s);
        int py = ed->ui.mouse_y + (int)std::lroundf(16.0f * s);
        px = ClampI(px, ed->canvas_box.x + 4, (std::max)(ed->canvas_box.x + 4, ed->canvas_box.x + ed->canvas_box.w - pw - 4));
        py = ClampI(py, ed->canvas_box.y + 4, (std::max)(ed->canvas_box.y + 4, ed->canvas_box.y + ed->canvas_box.h - ph - 4));
        HudUiDrawChromeBox(host, { px, py, pw, ph }, 3.0f * s, kColPillBg, kColPanelBorder);
        HudDrawText(host, px + pw / 2, py + ph / 2, HUD_ALIGN_CENTER_MIDDLE,
                    info, ed->ui_font, kColTextWhite, false);
    }

    // Viewport bezel outline
    if (ed->fit_mode || std::fabs(ed->canvas_zoom - 1.0f) > 1e-3f) {
        HudDrawBorder(host, ivx - 1, ivy - 1, ivw + 2, ivh + 2, 1, kColBezelBorder);
    }
}

void DrawTopToolbar(hud_editor_t *ed, const hud_rect_t &tb_r, unsigned int time_ms)
{
    hud_ui_ctx_t *ui = &ed->ui;
    const float s = ui->ui_scale;
    HudDrawRect(&ed->host, tb_r.x, tb_r.y, tb_r.w, tb_r.h, kColToolbarBg);
    const float bar_top[4] = { 0.247f, 0.235f, 0.286f, 0.95f };
    HudDrawRect(&ed->host, tb_r.x, tb_r.y, tb_r.w, 2, bar_top);
    HudDrawRect(&ed->host, tb_r.x, tb_r.y + tb_r.h - 1, tb_r.w, 1, kColPanelBorder);
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, tb_r)) {
        ui->pointer_over_ui = true;
    }

    const int pad = (int)std::lroundf(4.0f * s);
    const int bh = tb_r.h - pad * 2;
    int x = tb_r.x + pad;
    const int y = tb_r.y + pad;

    auto drawDivider = [&]() {
        HudDrawRect(&ed->host, x + 2, y + 2, 1, bh - 4, kColDivider);
        x += 6;
    };

    // 1. Profile Switcher dropdown + dirty '*' badge
    if (ed->profile_list_count <= 0) {
        RefreshProfileList(ed);
    }
    const char *prof_items[HUD_UI_MAX_DROPDOWN_ITEMS];
    for (int i = 0; i < ed->profile_list_count; ++i) {
        prof_items[i] = ed->profile_list[i];
    }
    const int sw_w = (tb_r.w < (int)std::lroundf(1100.0f * s))
                           ? (int)std::lroundf(110.0f * s)
                           : (int)std::lroundf(135.0f * s);
    const hud_rect_t prof_dd_r = { x, y, sw_w, bh };
    int prof_sel = ed->profile_list_sel;
    if (HudUiDropdown(ui, HudUiHashId("tb_prof_sw"), prof_dd_r, "", &prof_sel, prof_items, ed->profile_list_count)) {
        const char *chosen = ed->profile_list[prof_sel];
        if (!(ed->loaded_as_template && prof_sel == 0)) {
            if (ed->dirty) {
                ed->dirty_confirm_open = true;
                ed->dirty_action = DIRTY_ACT_SWITCH_PROFILE;
                CopyStr(ed->dirty_pending_profile, sizeof(ed->dirty_pending_profile), chosen);
            } else {
                SwitchToProfile(ed, chosen);
            }
        }
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, prof_dd_r)) {
        HudUiSetTooltip(ui, ed->is_spec_slot ? "Switch Spectator HUD profile" : "Switch Player HUD profile");
    }
    x += sw_w + 2;
    if (ed->dirty && ed->ui_font_bold) {
        HudDrawText(&ed->host, x, y + bh / 2, HUD_ALIGN_LEFT_MIDDLE, "*", ed->ui_font_bold, kColWarnBorder, false);
        x += (int)std::lroundf(10.0f * s);
    }
    drawDivider();

    // 2. File menu dropdown + Save + SaveAs
    static const char *const kFileItems[5] = { "Save", "Save As...", "Convert Legacy", "Revert", "Reset Default" };
    int file_act = -1;
    const int file_w = (int)std::lroundf(54.0f * s);
    const hud_rect_t file_r = { x, y, file_w, bh };
    if (HudUiDropdown(ui, HudUiHashId("tb_file_menu"), file_r, "", &file_act, kFileItems, 5, "File")) {
        if (file_act == 0) {
            HudEditor_FlushColorPicker(ed);
            char check_fn[80];
            if (ed->loaded_as_template || !HudValidateSaveName(ed->current_file_base, check_fn, sizeof(check_fn))) {
                OpenSaveAsModal(ed);
            } else {
                char err[128] = { 0 };
                if (HudEditor_Save(ed, err, sizeof(err))) {
                    char msg[128];
                    std::snprintf(msg, sizeof(msg), "Saved huds/%s.hud", ed->current_file_base);
                    SetToast(ed, msg, false, time_ms);
                } else {
                    SetToast(ed, err[0] ? err : "Save failed", true, time_ms);
                }
            }
        } else if (file_act == 1) {
            HudEditor_FlushColorPicker(ed);
            OpenSaveAsModal(ed);
        } else if (file_act == 2) {
            HudEditor_FlushColorPicker(ed);
            if (ed->legacy_source_name[0] != '\0') {
                char summary[256] = { 0 };
                const bool ok = HudEditor_ConvertCurrentLegacy(ed, summary, sizeof(summary));
                SetToast(ed, summary[0] ? summary : (ok ? "Converted legacy HUD" : "Legacy conversion failed"), !ok, time_ms);
            } else {
                SetToast(ed, "Select a legacy HUD from the profile dropdown first", false, time_ms);
            }
        } else if (file_act == 3) {
            HudEditor_FlushColorPicker(ed);
            if (ed->dirty) {
                HudEditor_Revert(ed);
                SetToast(ed, "Reverted unsaved changes", false, time_ms);
            }
        } else if (file_act == 4) {
            HudEditor_FlushColorPicker(ed);
            HudEditor_ResetDefault(ed);
            SetToast(ed, "Reset to default HUD profile", false, time_ms);
        }
    }
    x += file_w + 2;

    const int save_w = (int)std::lroundf(44.0f * s);
    const hud_rect_t save_r = { x, y, save_w, bh };
    if (HudUiButton(ui, HudUiHashId("tb_save"), save_r, "Save", ed->dirty, true)) {
        HudEditor_FlushColorPicker(ed);
        char check_fn[80];
        if (ed->loaded_as_template || !HudValidateSaveName(ed->current_file_base, check_fn, sizeof(check_fn))) {
            OpenSaveAsModal(ed);
        } else {
            char err[128] = { 0 };
            if (HudEditor_Save(ed, err, sizeof(err))) {
                char msg[128];
                std::snprintf(msg, sizeof(msg), "Saved huds/%s.hud", ed->current_file_base);
                SetToast(ed, msg, false, time_ms);
            } else {
                SetToast(ed, err[0] ? err : "Save failed", true, time_ms);
            }
        }
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, save_r)) {
        HudUiSetTooltip(ui, "Save profile (Ctrl+S)");
    }
    x += save_w + 2;

    const int saveas_w = (int)std::lroundf(52.0f * s);
    const hud_rect_t saveas_r = { x, y, saveas_w, bh };
    if (HudUiButton(ui, HudUiHashId("tb_saveas"), saveas_r, "SaveAs", false, true)) {
        OpenSaveAsModal(ed);
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, saveas_r)) {
        HudUiSetTooltip(ui, "Save as new .hud file");
    }
    x += saveas_w;
    drawDivider();

    // 3. Undo / Redo vector icons
    const int icon_w = bh;
    const hud_rect_t undo_r = { x, y, icon_w, bh };
    if (HudUiIconButton(ui, HudUiHashId("tb_undo"), undo_r, HUD_UI_ICON_UNDO, false, HudEditor_CanUndo(ed))) {
        HudEditor_Undo(ed);
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, undo_r)) {
        HudUiSetTooltip(ui, "Undo (Ctrl+Z)");
    }
    x += icon_w + 2;

    const hud_rect_t redo_r = { x, y, icon_w, bh };
    if (HudUiIconButton(ui, HudUiHashId("tb_redo"), redo_r, HUD_UI_ICON_REDO, false, HudEditor_CanRedo(ed))) {
        HudEditor_Redo(ed);
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, redo_r)) {
        HudUiSetTooltip(ui, "Redo (Ctrl+Y)");
    }
    x += icon_w;
    drawDivider();

    // 4. Gametype / mode preview presets (collapse into Preview dropdown when vid_w < 1100)
    struct preset_ui_item_t {
        hud_mock_preset_t preset;
        const char *label;
        float width;
        const char *tooltip;
    };
    static const preset_ui_item_t kPresetUi[HUD_MOCK_COUNT] = {
        { HUD_MOCK_CA,        "CA",    28.0f, "Clan Arena - full arsenal & alive counts, hides pickups/timers/powerups" },
        { HUD_MOCK_DUEL,      "Duel",  34.0f, "1v1 Duel - shows team scores & Spread, hides team info/powerups" },
        { HUD_MOCK_FFA,       "FFA",   32.0f, "Free-For-All - hides team widgets, shows Points score" },
        { HUD_MOCK_FREE_SPEC, "Free",  34.0f, "Free-Cam Spectator - hides all player POV widgets (health/ammo/crosshair)" },
        { HUD_MOCK_INSTAGIB,  "Insta", 36.0f, "Instagib - hides weapon bar/ammo warning/item timers, Instagun active" },
        { HUD_MOCK_LOW_HP,    "LowHP", 44.0f, "Low-HP Alert - triggers low health/armor/ammo color rules, stun & damage" },
        { HUD_MOCK_RACE,      "Race",  36.0f, "Race - hides combat/scores/team widgets, shows Race Timers & Strafe" },
        { HUD_MOCK_SPEC,      "Spec",  36.0f, "Chasing Spectator - hides strafe, shows Chasing label" },
        { HUD_MOCK_PLAYING,   "TDM",   34.0f, "Team gametype (TDM/CTF/Bomb) - team scores, info & status" },
        { HUD_MOCK_TUTORIAL,  "Tut",   28.0f, "Tutorial - hides clock/scores/timers/team/minimap, shows help & keys" }
    };
    static const char *kPresetDropLabels[HUD_MOCK_COUNT] = {
        "CA", "Duel", "FFA", "Free", "Insta", "LowHP", "Race", "Spec", "TDM", "Tut"
    };
    const int close_w = (int)std::lroundf(46.0f * s);
    const int panel_w = (int)std::lroundf(44.0f * s);
    const int dock_w  = (int)std::lroundf(42.0f * s);
    const int right_cluster_x = tb_r.x + tb_r.w - pad - close_w - (panel_w + 2) - (dock_w + 2) - pad;

    const int fit_w = (int)std::lroundf(44.0f * s);
    const int tw    = (int)std::lroundf(38.0f * s);
    const int all_w = (int)std::lroundf(32.0f * s);
    int expanded_presets_w = 0;
    for (int i = 0; i < HUD_MOCK_COUNT; ++i) {
        expanded_presets_w += (int)std::lroundf(kPresetUi[i].width * s);
        if (i + 1 < HUD_MOCK_COUNT) expanded_presets_w += 2;
    }
    const int view_toggles_w = 6 + fit_w + 2 + tw + 2 + tw + 2 + all_w + 2 + icon_w;
    const bool collapse_presets = (tb_r.w < (int)std::lroundf(1100.0f * s)) ||
                                  (x + expanded_presets_w + view_toggles_w > right_cluster_x);

    if (collapse_presets) {
        const int pdd_w = (int)std::lroundf(82.0f * s);
        int psel = 0;
        for (int i = 0; i < HUD_MOCK_COUNT; ++i) {
            if (kPresetUi[i].preset == ed->mock_preset) {
                psel = i;
                break;
            }
        }
        const hud_rect_t pr_r = { x, y, pdd_w, bh };
        if (HudUiDropdown(ui, HudUiHashId("tb_preset_dd"), pr_r, "", &psel, kPresetDropLabels, HUD_MOCK_COUNT)) {
            if (psel >= 0 && psel < HUD_MOCK_COUNT) {
                ed->mock_preset = kPresetUi[psel].preset;
                ClearPreviewVisOverrides(ed);
            }
        }
        if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, pr_r)) {
            HudUiSetTooltip(ui, kPresetUi[psel].tooltip);
        }
        x += pdd_w;
    } else {
        for (int i = 0; i < HUD_MOCK_COUNT; ++i) {
            const int pw = (int)std::lroundf(kPresetUi[i].width * s);
            const hud_rect_t br = { x, y, pw, bh };
            if (HudUiButton(ui, HudUiHashIdIdx("tb_preset", i), br, kPresetUi[i].label,
                            ed->mock_preset == kPresetUi[i].preset, true)) {
                ed->mock_preset = kPresetUi[i].preset;
                ClearPreviewVisOverrides(ed);
            }
            if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, br)) {
                HudUiSetTooltip(ui, kPresetUi[i].tooltip);
            }
            x += pw + 2;
        }
        x -= 2;
    }
    drawDivider();

    // 5. View toggles: Fit/100%, Grid, Safe, All, Clean Preview (F2)
    const hud_rect_t fit_r = { x, y, fit_w, bh };
    if (HudUiButton(ui, HudUiHashId("tb_fit"), fit_r, ed->fit_mode ? "Fit" : "100%", ed->fit_mode, true)) {
        HudEditor_SetFitMode(ed, !ed->fit_mode);
        ed->canvas_zoom = 1.0f;
        ed->canvas_pan_x = 0.0f;
        ed->canvas_pan_y = 0.0f;
        UpdatePreviewTransform(ed);
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, fit_r)) {
        HudUiSetTooltip(ui, "Toggle Fit to Workspace / 100% scale (Ctrl+0 resets zoom)");
    }
    x += fit_w + 2;

    const hud_rect_t grid_r = { x, y, tw, bh };
    if (HudUiButton(ui, HudUiHashId("tb_grid"), grid_r, "Grid", ed->show_grid, true)) {
        ed->show_grid = !ed->show_grid;
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, grid_r)) {
        HudUiSetTooltip(ui, "Toggle snap grid overlay");
    }
    x += tw + 2;
    const hud_rect_t safe_r = { x, y, tw, bh };
    if (HudUiButton(ui, HudUiHashId("tb_safe"), safe_r, "Safe", ed->show_safe_area, true)) {
        ed->show_safe_area = !ed->show_safe_area;
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, safe_r)) {
        HudUiSetTooltip(ui, "Toggle 16:9 safe-area guides");
    }
    x += tw + 2;
    const hud_rect_t all_r = { x, y, all_w, bh };
    if (HudUiButton(ui, HudUiHashId("tb_hid"), all_r, "All", ed->show_hidden_widgets, true)) {
        ed->show_hidden_widgets = !ed->show_hidden_widgets;
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, all_r)) {
        HudUiSetTooltip(ui, "Show full preview of all widgets (including hidden by gametype)");
    }
    x += all_w + 2;

    const hud_rect_t eye_r = { x, y, icon_w, bh };
    if (HudUiIconButton(ui, HudUiHashId("tb_clean"), eye_r,
                        ed->clean_preview ? HUD_UI_ICON_EYE_CLOSED : HUD_UI_ICON_EYE_OPEN,
                        ed->clean_preview, true)) {
        ed->clean_preview = !ed->clean_preview;
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, eye_r)) {
        HudUiSetTooltip(ui, "Clean preview (hides editor guides) [F2]");
    }

    // 6. Right-aligned Panel & Close controls
    int rx = tb_r.x + tb_r.w - pad;

    rx -= close_w;
    if (HudUiButton(ui, HudUiHashId("tb_close"), { rx, y, close_w, bh }, "Close", false, true)) {
        if (ed->dirty) {
            ed->dirty_confirm_open = true;
            ed->dirty_action = DIRTY_ACT_CLOSE;
        } else {
            ed->close_requested = true;
        }
    }
    rx -= (panel_w + 2);
    if (HudUiButton(ui, HudUiHashId("tb_panel"), { rx, y, panel_w, bh },
                    ed->panel_collapsed ? "Show" : "Hide", !ed->panel_collapsed, true)) {
        ed->panel_collapsed = !ed->panel_collapsed;
    }
    rx -= (dock_w + 2);
    if (HudUiButton(ui, HudUiHashId("tb_dock"), { rx, y, dock_w, bh },
                    ed->panel_dock_right ? "<Dock" : "Dock>", false, true)) {
        ed->panel_dock_right = !ed->panel_dock_right;
    }
}

void DrawBanners(hud_editor_t *ed, const hud_rect_t &banner_r)
{
    if (banner_r.h <= 0) return;
    if (HudUiPointInRect(ed->ui.mouse_x, ed->ui.mouse_y, banner_r)) {
        ed->ui.pointer_over_ui = true;
    }
    const char *tmpl_reason = ed->loaded_not_found
        ? "HUD file not found - editing default template"
        : "Legacy/non-native HUD - editing default template";
    if (ed->in_live_match) {
        HudDrawRect(&ed->host, banner_r.x, banner_r.y, banner_r.w, banner_r.h, kColWarnBannerBg);
        HudDrawRect(&ed->host, banner_r.x, banner_r.y + banner_r.h - 1, banner_r.w, 1, kColWarnBorder);
        if (ed->ui_font_bold) {
            char msg[160];
            if (ed->loaded_as_template) {
                std::snprintf(msg, sizeof(msg), "LIVE MATCH ACTIVE | %s (Save prompts Save As)", tmpl_reason);
            } else {
                CopyStr(msg, sizeof(msg), "LIVE MATCH ACTIVE - Gameplay HUD is hidden while editing (Press ESC to return)");
            }
            HudDrawText(&ed->host, banner_r.w / 2, banner_r.y + banner_r.h / 2, HUD_ALIGN_CENTER_MIDDLE,
                        msg, ed->ui_font_bold, kColTextWhite, false);
        }
    } else if (ed->loaded_as_template) {
        HudDrawRect(&ed->host, banner_r.x, banner_r.y, banner_r.w, banner_r.h, kColInfoBannerBg);
        HudDrawRect(&ed->host, banner_r.x, banner_r.y + banner_r.h - 1, banner_r.w, 1, kColInfoBorder);
        const bool can_convert = (!ed->loaded_not_found && ed->legacy_source_name[0] != '\0');
        const float s = ed->ui.ui_scale;
        const int btn_w = can_convert ? (int)std::lroundf(108.0f * s) : 0;
        if (ed->ui_font) {
            char msg[160];
            std::snprintf(msg, sizeof(msg), "%s (Save will prompt Save As)", tmpl_reason);
            HudDrawText(&ed->host, (banner_r.w - btn_w) / 2, banner_r.y + banner_r.h / 2, HUD_ALIGN_CENTER_MIDDLE,
                        msg, ed->ui_font, kColTextWhite, false);
        }
        if (can_convert) {
            const hud_rect_t cbtn_r = { banner_r.x + banner_r.w - btn_w - 6, banner_r.y + 2, btn_w, banner_r.h - 4 };
            if (HudUiButton(&ed->ui, HudUiHashId("bn_conv_leg"), cbtn_r, "Convert Legacy", false, true)) {
                char summary[256] = { 0 };
                const unsigned int now_ms = ed->host.Milliseconds ? ed->host.Milliseconds() : ed->ui.time_ms;
                const bool ok = HudEditor_ConvertCurrentLegacy(ed, summary, sizeof(summary));
                SetToast(ed, summary[0] ? summary : (ok ? "Converted legacy HUD" : "Legacy conversion failed"), !ok, now_ms);
            }
        }
    }
}

void DrawAnchorDotMatrix3x3(hud_editor_t *ed, const char *prefix, const hud_rect_t &r,
                            const hud_rect_t &clip_r, const float active_col[4],
                            hud_anchor_h_t *ah, hud_anchor_v_t *av, bool *out_changed)
{
    hud_ui_ctx_t *ui = &ed->ui;
    const float s = ui->ui_scale;
    const hud_host_t *host = &ed->host;

    HudUiDrawChromeBox(host, r, 3.0f * s, kColWorkspaceBg, kColPanelBorder);

    const int cell_w = (r.w - 4) / 3;
    const int cell_h = (r.h - 4) / 3;
    const int cx0 = r.x + 2 + cell_w / 2;
    const int cy0 = r.y + 2 + cell_h / 2;
    const int cx2 = r.x + 2 + 2 * cell_w + cell_w / 2;
    const int cy2 = r.y + 2 + 2 * cell_h + cell_h / 2;
    const int cx1 = r.x + 2 + cell_w + cell_w / 2;
    const int cy1 = r.y + 2 + cell_h + cell_h / 2;
    const float guide_col[4] = { 0.28f, 0.25f, 0.36f, 0.58f };
    HudDrawLine(host, (float)cx0, (float)cy0, (float)cx2, (float)cy0, 1.0f, guide_col);
    HudDrawLine(host, (float)cx0, (float)cy1, (float)cx2, (float)cy1, 1.0f, guide_col);
    HudDrawLine(host, (float)cx0, (float)cy2, (float)cx2, (float)cy2, 1.0f, guide_col);
    HudDrawLine(host, (float)cx0, (float)cy0, (float)cx0, (float)cy2, 1.0f, guide_col);
    HudDrawLine(host, (float)cx1, (float)cy0, (float)cx1, (float)cy2, 1.0f, guide_col);
    HudDrawLine(host, (float)cx2, (float)cy0, (float)cx2, (float)cy2, 1.0f, guide_col);

    for (int gy = 0; gy < 3; ++gy) {
        for (int gx = 0; gx < 3; ++gx) {
            const int idx = gy * 3 + gx;
            const std::uint32_t dot_id = HudUiHashIdIdx(prefix, idx);
            const hud_rect_t cr = { r.x + 2 + gx * cell_w, r.y + 2 + gy * cell_h, cell_w, cell_h };
            const bool active = ((int)(*ah) == gx && (int)(*av) == gy);
            const bool hovered = !HudUiHasOpenPopup(ui) && !ed->add_menu_open &&
                                 HudUiPointInRect(ui->mouse_x, ui->mouse_y, clip_r) &&
                                 HudUiPointInRect(ui->mouse_x, ui->mouse_y, cr);
            if (hovered) {
                ui->pointer_over_ui = true;
                ui->hot_id = dot_id;
                if (ui->mouse_pressed) {
                    ui->active_id = dot_id;
                    ui->any_control_interacted = true;
                }
            }
            if (ui->active_id == dot_id && ui->mouse_released) {
                if (hovered) {
                    if (gx != (int)(*ah) || gy != (int)(*av)) {
                        *ah = (hud_anchor_h_t)gx;
                        *av = (hud_anchor_v_t)gy;
                        if (out_changed) *out_changed = true;
                    }
                }
                ui->active_id = 0;
                ui->any_control_interacted = true;
            }

            const int px = cr.x + cr.w / 2;
            const int py = cr.y + cr.h / 2;
            const int dot = active ? ClampI((int)std::lroundf(4.0f * s), 3, 6)
                                   : (hovered ? ClampI((int)std::lroundf(3.0f * s), 2, 5) : 2);
            const float *dcol = active ? active_col : (hovered ? kColTextWhite : kColTextDim);
            HudDrawRoundedRect(host, px - dot, py - dot, dot * 2 + 1, dot * 2 + 1, (float)dot, dcol);
            if (active) {
                HudDrawBorder(host, cr.x + 1, cr.y + 1, cr.w - 2, cr.h - 2, 1, active_col);
            }
        }
    }
}

void DrawShaderPresetField(hud_ui_ctx_t *ui, std::uint32_t id_base, const hud_rect_t &r,
                           const char *label, char *buf, std::size_t cap, bool *out_commit)
{
    static const char *const kShaders[16] = {
        "Custom...",
        "gfx/2d/progressbar",
        "gfx/hud/select",
        "gfx/hud/adem/weapbox",
        "gfx/hud/default/top_bar",
        "gfx/hud/x_timerpanel",
        "gfx/hud/default/ammo_bar",
        "gfx/2d/chat1",
        "gfx/hud/zoom",
        "gfx/hud/sbnums",
        "gfx/hud/icons/armor/ra",
        "gfx/hud/icons/armor/ya",
        "gfx/hud/icons/weapon/rocket",
        "gfx/hud/icons/weapon/electro",
        "gfx/ui/white",
        "(none)"
    };
    int sel = 0;
    if (buf[0] == '\0') {
        sel = 15;
    } else {
        for (int i = 1; i < 15; ++i) {
            if (StrIEq(buf, kShaders[i])) {
                sel = i;
                break;
            }
        }
    }
    const int dd_w = (int)((float)r.w * 0.44f);
    const hud_rect_t ddr = { r.x, r.y, r.w - dd_w - 3, r.h };
    const hud_rect_t txr = { ddr.x + ddr.w + 3, r.y, dd_w, r.h };
    if (HudUiDropdown(ui, id_base, ddr, label, &sel, kShaders, 16)) {
        if (sel == 15) {
            buf[0] = '\0';
            if (out_commit) *out_commit = true;
        } else if (sel > 0) {
            CopyStr(buf, cap, kShaders[sel]);
            if (out_commit) *out_commit = true;
        }
    }
    bool sub = false;
    HudUiTextInput(ui, id_base ^ 0x13579BDFu, txr, "", buf, cap, &sub);
    if (sub && out_commit) *out_commit = true;
}

void DrawWidgetSpecificInspector(hud_editor_t *ed, hud_widget_t *w, int x, int &y, int cw, int row_h, int gap,
                                 const hud_rect_t &scroll_r, bool *out_commit)
{
    hud_ui_ctx_t *ui = &ed->ui;
    bool fin = false;
    bool sub = false;

    auto tip = [&](const hud_rect_t &rr, const char *txt) {
        if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, scroll_r) && HudUiPointInRect(ui->mouse_x, ui->mouse_y, rr)) {
            HudUiSetTooltip(ui, txt);
        }
    };

    switch (w->type) {
    case HUD_W_HEALTH:
    case HUD_W_ARMOR:
    case HUD_W_EFFECTIVE_HEALTH: {
        int side = (w->param_int[0] & 1) ? 1 : 0;
        static const char *const kSides[2] = { "left", "right" };
        hud_rect_t r1 = { x, y, cw, row_h };
        if (HudUiDropdown(ui, HudUiHashId("sp_side"), r1, "Icon Side", &side, kSides, 2)) {
            if (side) w->param_int[0] |= 1; else w->param_int[0] &= ~1;
            *out_commit = true;
        }
        tip(r1, ".hud keyword: icon_side");
        y += row_h + gap;

        bool val_white = (w->param_int[0] & 2) != 0;
        bool bar_solid = (w->param_int[0] & 4) != 0;
        hud_rect_t r2a = { x, y, cw / 2, row_h };
        hud_rect_t r2b = { x + cw / 2, y, cw / 2, row_h };
        if (HudUiCheckbox(ui, HudUiHashId("sp_vw"), r2a, "White Value", &val_white)) {
            if (val_white) w->param_int[0] |= 2; else w->param_int[0] &= ~2;
            *out_commit = true;
        }
        tip(r2a, ".hud keyword: value_white");
        if (HudUiCheckbox(ui, HudUiHashId("sp_bs"), r2b, "Solid Bar", &bar_solid)) {
            if (bar_solid) w->param_int[0] |= 4; else w->param_int[0] &= ~4;
            *out_commit = true;
        }
        tip(r2b, ".hud keyword: bar_solid");
        y += row_h + gap;

        hud_rect_t r3a = { x, y, (cw - 4) / 2, row_h };
        hud_rect_t r3b = { x + (cw - 4) / 2 + 4, y, cw - (cw - 4) / 2 - 4, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_maxv"), r3a, "Max", &w->param_float[0], 1.0f, 0.0f, 1000.0f, "%.0f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r3a, ".hud keyword: max_value");
        HudUiDragFloat(ui, HudUiHashId("sp_dig"), r3b, "Digits", &w->param_float[1], 0.25f, 0.0f, 64.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r3b, ".hud keyword: digit_size");
        y += row_h + gap;

        hud_rect_t r4a = { x, y, (cw - 4) / 2, row_h };
        hud_rect_t r4b = { x + (cw - 4) / 2 + 4, y, cw - (cw - 4) / 2 - 4, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_bh"), r4a, "Bar H", &w->param_float[2], 0.25f, 0.0f, 64.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r4a, ".hud keyword: bar_height");
        float disp_ba = (w->param_float[3] > 0.0f && w->param_float[3] <= 1.0f) ? w->param_float[3] : 1.0f;
        if (HudUiSliderFloat(ui, HudUiHashId("sp_ba"), r4b, "Alpha", &disp_ba, 0.05f, 1.0f, 0.02f, "%.2f", nullptr, &fin) || fin) {
            w->param_float[3] = disp_ba;
        }
        if (fin) *out_commit = true;
        tip(r4b, ".hud keyword: bar_alpha");
        y += row_h + gap;

        hud_rect_t r5 = { x, y, cw, row_h };
        DrawShaderPresetField(ui, HudUiHashId("sp_bt"), r5, "Bar Tex", w->param_str, sizeof(w->param_str), out_commit);
        tip(r5, ".hud keyword: bar_texture");
        y += row_h + gap;
        break;
    }

    case HUD_W_AMMO: {
        bool ov = (w->param_int[0] == 1);
        hud_rect_t r1 = { x, y, cw, row_h };
        if (HudUiCheckbox(ui, HudUiHashId("sp_ov"), r1, "Overlay Mode", &ov)) {
            if (ov) {
                w->param_int[0] = 1;
            } else {
                w->param_int[0] = 0;
                w->param_float[2] = 0.0f;
                w->param_float[3] = 0.0f;
            }
            *out_commit = true;
        }
        tip(r1, ".hud keyword: overlay");
        y += row_h + gap;

        if (w->param_int[0] == 1) {
            hud_rect_t r2 = { x, y, cw, row_h };
            HudUiDragFloat(ui, HudUiHashId("sp_adig"), r2, "Digits", &w->param_float[1], 0.25f, 0.0f, 64.0f, "%.1f", nullptr, &fin);
            if (fin) *out_commit = true;
            tip(r2, ".hud keyword: digit_size");
            y += row_h + gap;

            hud_rect_t r3a = { x, y, (cw - 4) / 2, row_h };
            hud_rect_t r3b = { x + (cw - 4) / 2 + 4, y, cw - (cw - 4) / 2 - 4, row_h };
            HudUiDragFloat(ui, HudUiHashId("sp_vox"), r3a, "Val Off X", &w->param_float[3], 0.25f, -120.0f, 120.0f, "%.1f", nullptr, &fin);
            if (fin) *out_commit = true;
            tip(r3a, ".hud keyword: value_offset_x");
            HudUiDragFloat(ui, HudUiHashId("sp_voy"), r3b, "Val Off Y", &w->param_float[2], 0.25f, -120.0f, 120.0f, "%.1f", nullptr, &fin);
            if (fin) *out_commit = true;
            tip(r3b, ".hud keyword: value_offset_y");
            y += row_h + gap;
        } else {
            hud_rect_t r2a = { x, y, (cw - 4) / 2, row_h };
            hud_rect_t r2b = { x + (cw - 4) / 2 + 4, y, cw - (cw - 4) / 2 - 4, row_h };
            HudUiDragFloat(ui, HudUiHashId("sp_amax"), r2a, "Max", &w->param_float[0], 1.0f, 0.0f, 999.0f, "%.0f", nullptr, &fin);
            if (fin) *out_commit = true;
            tip(r2a, ".hud keyword: max_value");
            HudUiDragFloat(ui, HudUiHashId("sp_adig"), r2b, "Digits", &w->param_float[1], 0.25f, 0.0f, 64.0f, "%.1f", nullptr, &fin);
            if (fin) *out_commit = true;
            tip(r2b, ".hud keyword: digit_size");
            y += row_h + gap;
        }
        break;
    }

    case HUD_W_WEAPON_BAR: {
        hud_rect_t r1 = { x, y, cw, row_h };
        DrawShaderPresetField(ui, HudUiHashId("sp_selic"), r1, "Select Icon", w->param_str, sizeof(w->param_str), out_commit);
        tip(r1, ".hud keyword: select_icon");
        y += row_h + gap;

        hud_rect_t r2a = { x, y, (cw - 4) / 2, row_h };
        hud_rect_t r2b = { x + (cw - 4) / 2 + 4, y, cw - (cw - 4) / 2 - 4, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_aox"), r2a, "Ammo X", &w->param_float[0], 0.25f, -64.0f, 64.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r2a, ".hud keyword: ammo_offset (X)");
        HudUiDragFloat(ui, HudUiHashId("sp_aoy"), r2b, "Ammo Y", &w->param_float[1], 0.25f, -64.0f, 64.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r2b, ".hud keyword: ammo_offset (Y)");
        y += row_h + gap;

        hud_rect_t r3 = { x, y, cw, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_asz"), r3, "Ammo Size", &w->param_float[2], 0.25f, 0.0f, 32.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r3, ".hud keyword: ammo_size");
        y += row_h + gap;
        break;
    }

    case HUD_W_CLOCK: {
        hud_rect_t r1a = { x, y, (cw - 4) / 2, row_h };
        hud_rect_t r1b = { x + (cw - 4) / 2 + 4, y, cw - (cw - 4) / 2 - 4, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_slsz"), r1a, "Sub Size", &w->param_float[0], 0.25f, 0.0f, 32.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r1a, ".hud keyword: sublabel_size");
        HudUiDragFloat(ui, HudUiHashId("sp_slof"), r1b, "Sub Off", &w->param_float[1], 0.25f, -64.0f, 64.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r1b, ".hud keyword: sublabel_offset");
        y += row_h + gap;
        break;
    }

    case HUD_W_SCORES_TEAM: {
        int sm = ClampI(w->param_int[0], 0, 2);
        static const char *const kModes[3] = { "own_enemy", "spec", "alpha_beta" };
        hud_rect_t r1 = { x, y, cw, row_h };
        if (HudUiDropdown(ui, HudUiHashId("sp_sm"), r1, "Score Mode", &sm, kModes, 3)) {
            w->param_int[0] = sm;
            *out_commit = true;
        }
        tip(r1, ".hud keyword: score_mode");
        y += row_h + gap;

        hud_rect_t r2 = { x, y, cw, row_h };
        float disp_ea = (w->param_float[0] > 0.0f && w->param_float[0] <= 1.0f) ? w->param_float[0] : 1.0f;
        if (HudUiSliderFloat(ui, HudUiHashId("sp_ea"), r2, "Enemy Alpha", &disp_ea, 0.05f, 1.0f, 0.02f, "%.2f", nullptr, &fin) || fin) {
            w->param_float[0] = disp_ea;
        }
        if (fin) *out_commit = true;
        tip(r2, ".hud keyword: enemy_alpha");
        y += row_h + gap;
        break;
    }

    case HUD_W_SCORES_INDIVIDUAL: {
        bool cm = (w->param_int[0] == 1);
        hud_rect_t r1 = { x, y, cw, row_h };
        if (HudUiCheckbox(ui, HudUiHashId("sp_cm"), r1, "Classic Mode", &cm)) {
            w->param_int[0] = cm ? 1 : 0;
            *out_commit = true;
        }
        tip(r1, ".hud keyword: classic_mode");
        y += row_h + gap;

        hud_rect_t r2 = { x, y, cw, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_idig"), r2, "Digit Size", &w->param_float[1], 0.25f, 0.0f, 64.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r2, ".hud keyword: digit_size");
        y += row_h + gap;
        break;
    }

    case HUD_W_TEAM_STATUS: {
        int slot = ClampI(w->param_int[0], 0, 3);
        static const char *const kSlots[4] = { "combined", "alpha", "beta", "center" };
        hud_rect_t r1 = { x, y, cw, row_h };
        if (HudUiDropdown(ui, HudUiHashId("sp_ts"), r1, "Status Slot", &slot, kSlots, 4)) {
            w->param_int[0] = slot;
            *out_commit = true;
        }
        tip(r1, ".hud keyword: status_slot");
        y += row_h + gap;
        break;
    }

    case HUD_W_STRAFE: {
        bool fs = (w->param_int[0] == 1);
        hud_rect_t r1 = { x, y, cw, row_h };
        if (HudUiCheckbox(ui, HudUiHashId("sp_sfs"), r1, "Fullscreen", &fs)) {
            w->param_int[0] = fs ? 1 : 0;
            *out_commit = true;
        }
        tip(r1, ".hud keyword: fullscreen");
        y += row_h + gap;
        break;
    }

    case HUD_W_MINIMAP: {
        bool sp = (w->param_int[0] != 0);
        bool si = (w->param_int[1] != 0);
        hud_rect_t r1a = { x, y, cw / 2, row_h };
        hud_rect_t r1b = { x + cw / 2, y, cw / 2, row_h };
        if (HudUiCheckbox(ui, HudUiHashId("sp_mp"), r1a, "Players", &sp)) {
            w->param_int[0] = sp ? 1 : 0;
            *out_commit = true;
        }
        tip(r1a, ".hud keyword: show_players");
        if (HudUiCheckbox(ui, HudUiHashId("sp_mi"), r1b, "Items", &si)) {
            w->param_int[1] = si ? 1 : 0;
            *out_commit = true;
        }
        tip(r1b, ".hud keyword: show_items");
        y += row_h + gap;
        break;
    }

    case HUD_W_SPEED: {
        hud_rect_t r1 = { x, y, cw, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_spmax"), r1, "Max Speed", &w->param_float[0], 5.0f, 0.0f, 5000.0f, "%.0f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r1, ".hud keyword: max_value");
        y += row_h + gap;
        break;
    }

    case HUD_W_CHAT: {
        hud_rect_t r1 = { x, y, cw, row_h };
        DrawShaderPresetField(ui, HudUiHashId("sp_cbg"), r1, "Chat BG", w->param_str, sizeof(w->param_str), out_commit);
        tip(r1, ".hud keyword: bg_texture");
        y += row_h + gap;
        break;
    }

    case HUD_W_ZOOM: {
        hud_rect_t r1 = { x, y, cw, row_h };
        DrawShaderPresetField(ui, HudUiHashId("sp_ztex"), r1, "Zoom Tex", w->param_str, sizeof(w->param_str), out_commit);
        tip(r1, ".hud keyword: texture");
        y += row_h + gap;
        break;
    }

    case HUD_W_CUSTOM_ICON: {
        hud_rect_t r1 = { x, y, cw, row_h };
        DrawShaderPresetField(ui, HudUiHashId("sp_citex"), r1, "Icon Tex", w->param_str, sizeof(w->param_str), out_commit);
        tip(r1, ".hud keyword: texture");
        y += row_h + gap;
        hud_rect_t r2 = { x, y, cw, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_cirot"), r2, "Rotation", &w->param_float[0], 1.0f, -360.0f, 360.0f, "%.1f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r2, ".hud keyword: rotation");
        y += row_h + gap;
        break;
    }

    case HUD_W_CROSSHAIR: {
        if (ed->ui_font) {
            HudDrawText(&ed->host, x + 2, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        "Crosshair uses cg_crosshair* cvars", ed->ui_font, kColTextDim, false);
        }
        y += row_h + gap;
        break;
    }

    case HUD_W_CUSTOM_BOX: {
        hud_rect_t r1 = { x, y, cw, row_h };
        HudUiTextInput(ui, HudUiHashId("sp_cbtxt"), r1, "Text", w->param_str, sizeof(w->param_str), &sub);
        if (sub) *out_commit = true;
        tip(r1, ".hud keyword: text");
        y += row_h + gap;
        if (ed->ui_font) {
            const int hint_h = (int)std::lroundf(14.0f * ui->ui_scale);
            HudDrawText(&ed->host, x + 2, y + hint_h / 2 - 2, HUD_ALIGN_LEFT_MIDDLE,
                        "Requires Elements -> Show Label", ed->ui_font, kColTextDim, false);
            y += hint_h + 4;
        }
        break;
    }

    case HUD_W_CUSTOM_TEXT: {
        static const char *const kStats[HUD_STAT_COUNT] = {
            "none", "health", "armor", "ammo", "ammo_low", "pickup_item", "speed", "score", "effective_health"
        };
        int st = ClampI(w->param_int[0], 0, HUD_STAT_COUNT - 1);
        hud_rect_t r1 = { x, y, cw, row_h };
        if (HudUiDropdown(ui, HudUiHashId("sp_ctst"), r1, "Stat Source", &st, kStats, HUD_STAT_COUNT)) {
            w->param_int[0] = st;
            *out_commit = true;
        }
        tip(r1, ".hud keyword: stat");
        y += row_h + gap;
        hud_rect_t r2 = { x, y, cw, row_h };
        HudUiTextInput(ui, HudUiHashId("sp_cttxt"), r2, "Text", w->param_str, sizeof(w->param_str), &sub);
        if (sub) *out_commit = true;
        tip(r2, ".hud keyword: text (tokens: {val}, {health}, {armor}, {ammo}, {speed}, {fps}, {score}, {alpha}, {beta}, {hp_ap}, {clock})");
        y += row_h + gap;
        break;
    }

    case HUD_W_CUSTOM_BAR: {
        static const char *const kStats[HUD_STAT_COUNT] = {
            "none", "health", "armor", "ammo", "ammo_low", "pickup_item", "speed", "score", "effective_health"
        };
        int st = ClampI(w->param_int[0], 0, HUD_STAT_COUNT - 1);
        hud_rect_t r1 = { x, y, cw, row_h };
        if (HudUiDropdown(ui, HudUiHashId("sp_cbst"), r1, "Stat Source", &st, kStats, HUD_STAT_COUNT)) {
            w->param_int[0] = st;
            *out_commit = true;
        }
        tip(r1, ".hud keyword: stat");
        y += row_h + gap;
        hud_rect_t r2a = { x, y, (cw - 4) / 2, row_h };
        hud_rect_t r2b = { x + (cw - 4) / 2 + 4, y, cw - (cw - 4) / 2 - 4, row_h };
        HudUiDragFloat(ui, HudUiHashId("sp_cbmax"), r2a, "Max", &w->param_float[0], 1.0f, 0.0f, 5000.0f, "%.0f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r2a, ".hud keyword: max_value");
        HudUiDragFloat(ui, HudUiHashId("sp_cbval"), r2b, "Static", &w->param_float[1], 1.0f, 0.0f, 5000.0f, "%.0f", nullptr, &fin);
        if (fin) *out_commit = true;
        tip(r2b, ".hud keyword: static_value");
        y += row_h + gap;
        break;
    }

    default:
        if (ed->ui_font) {
            HudDrawText(&ed->host, x + 2, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        "(No extra widget-specific options)", ed->ui_font, kColTextDim, false);
        }
        y += row_h + gap;
        break;
    }
}

struct dim_convert_ctx_t {
    const hud_editor_t *ed;
    int widget_idx;
    bool is_x_axis;
};

float InspectorConvertDimUnitCb(float value, hud_unit_t from_unit, hud_unit_t to_unit, void *user)
{
    const dim_convert_ctx_t *ctx = static_cast<const dim_convert_ctx_t *>(user);
    if (!ctx || !ctx->ed || ctx->widget_idx < 0 || ctx->widget_idx >= ctx->ed->profile.num_widgets) {
        return value;
    }
    const hud_widget_t &w = ctx->ed->profile.widgets[ctx->widget_idx];
    const float axis_px = GetDimConvertAxisPx(&ctx->ed->profile, &ctx->ed->viewport, w, ctx->is_x_axis);
    const float px = DimValueToPx(value, from_unit, ctx->ed->viewport.unit_px, axis_px);
    return PixelsToDimDelta(px, to_unit, ctx->ed->viewport.unit_px, axis_px);
}

struct chrome_dim_convert_ctx_t {
    const hud_editor_t *ed;
    int widget_idx; // -1 for Theme tab
};

float ChromeDimConvertCb(float value, hud_unit_t from_unit, hud_unit_t to_unit, void *user)
{
    const chrome_dim_convert_ctx_t *ctx = static_cast<const chrome_dim_convert_ctx_t *>(user);
    if (!ctx || !ctx->ed) {
        return value;
    }
    float axis_px = (std::max)(1.0f, ctx->ed->viewport.safe_h);
    if (ctx->widget_idx >= 0 && ctx->widget_idx < ctx->ed->profile.num_widgets) {
        const hud_widget_t &w = ctx->ed->profile.widgets[ctx->widget_idx];
        axis_px = (float)(std::max)(1, (std::min)(w.resolved_w, w.resolved_h));
    }
    const float px = DimValueToPx(value, from_unit, ctx->ed->viewport.unit_px, axis_px);
    return PixelsToDimDelta(px, to_unit, ctx->ed->viewport.unit_px, axis_px);
}

int NormalizeEditorKeypadKey(int key)
{
    switch (key) {
    case HUD_ED_KEY_KP_HOME:       return HUD_ED_KEY_HOME;
    case HUD_ED_KEY_KP_UPARROW:    return HUD_ED_KEY_UPARROW;
    case HUD_ED_KEY_KP_PGUP:       return HUD_ED_KEY_PGUP;
    case HUD_ED_KEY_KP_LEFTARROW:  return HUD_ED_KEY_LEFTARROW;
    case HUD_ED_KEY_KP_RIGHTARROW: return HUD_ED_KEY_RIGHTARROW;
    case HUD_ED_KEY_KP_END:        return HUD_ED_KEY_END;
    case HUD_ED_KEY_KP_DOWNARROW:  return HUD_ED_KEY_DOWNARROW;
    case HUD_ED_KEY_KP_PGDN:       return HUD_ED_KEY_PGDN;
    case HUD_ED_KEY_KP_DEL:        return HUD_ED_KEY_DEL;
    case HUD_ED_KEY_KP_ENTER:      return HUD_ED_KEY_ENTER;
    default:                       return key;
    }
}

bool HasEditorKeyInFrame(const hud_ui_ctx_t *ctx, int target_key)
{
    if (!ctx) return false;
    if (ctx->num_key_events > 0) {
        const int n = (ctx->num_key_events <= HUD_UI_MAX_KEY_EVENTS) ? ctx->num_key_events : HUD_UI_MAX_KEY_EVENTS;
        for (int i = 0; i < n; ++i) {
            if (NormalizeEditorKeypadKey(ctx->key_events[i].key) == target_key) {
                return true;
            }
        }
        return false;
    }
    return NormalizeEditorKeypadKey(ctx->last_key) == target_key;
}

void ApplyMultiSelectAlign(hud_editor_t *ed, int mode)
{
    // mode: 0=L, 1=C, 2=R, 3=T, 4=M, 5=B, 6=DistH, 7=DistV, 8=MatchW, 9=MatchH
    int indices[HUD_MAX_WIDGETS];
    int n = 0;
    for (int i = 0; i < ed->profile.num_widgets; ++i) {
        if (ed->selected[i]) indices[n++] = i;
    }
    if (n < 2) return;

    const int ref_idx = (ed->primary_sel >= 0 && ed->selected[ed->primary_sel]) ? ed->primary_sel : indices[0];
    const hud_widget_t &ref = ed->profile.widgets[ref_idx];
    const float ref_l = (float)ref.resolved_x;
    const float ref_r = (float)(ref.resolved_x + ref.resolved_w);
    const float ref_cx = ref_l + (float)ref.resolved_w * 0.5f;
    const float ref_t = (float)ref.resolved_y;
    const float ref_b = (float)(ref.resolved_y + ref.resolved_h);
    const float ref_cy = ref_t + (float)ref.resolved_h * 0.5f;

    bool changed = false;
    if (mode <= 5 || mode >= 8) {
        for (int k = 0; k < n; ++k) {
            const int idx = indices[k];
            if (idx == ref_idx) continue;
            hud_widget_t &w = ed->profile.widgets[idx];
            if (w.locked) continue;
            const hud_rect_t pr = WidgetParentRect(&ed->profile, &ed->viewport, &w);
            float dx_px = 0.0f, dy_px = 0.0f;
            if (mode == 0) dx_px = ref_l - (float)w.resolved_x;
            else if (mode == 1) dx_px = ref_cx - ((float)w.resolved_x + (float)w.resolved_w * 0.5f);
            else if (mode == 2) dx_px = ref_r - (float)(w.resolved_x + w.resolved_w);
            else if (mode == 3) dy_px = ref_t - (float)w.resolved_y;
            else if (mode == 4) dy_px = ref_cy - ((float)w.resolved_y + (float)w.resolved_h * 0.5f);
            else if (mode == 5) dy_px = ref_b - (float)(w.resolved_y + w.resolved_h);
            else if (mode == 8) {
                w.w.value = PixelsToDimDelta((float)ref.resolved_w, w.w.unit, ed->viewport.unit_px, (float)pr.w);
                changed = true;
                continue;
            } else if (mode == 9) {
                w.h.value = PixelsToDimDelta((float)ref.resolved_h, w.h.unit, ed->viewport.unit_px, (float)pr.h);
                changed = true;
                continue;
            }
            if (std::fabs(dx_px) > 1e-3f) {
                w.x.value += PixelsToDimDelta(dx_px, w.x.unit, ed->viewport.unit_px, (float)pr.w);
                changed = true;
            }
            if (std::fabs(dy_px) > 1e-3f) {
                w.y.value += PixelsToDimDelta(dy_px, w.y.unit, ed->viewport.unit_px, (float)pr.h);
                changed = true;
            }
        }
    } else if ((mode == 6 || mode == 7) && n >= 3) {
        const bool horiz = (mode == 6);
        std::sort(indices, indices + n, [&](int a, int b) {
            const hud_widget_t &wa = ed->profile.widgets[a];
            const hud_widget_t &wb = ed->profile.widgets[b];
            return horiz ? (wa.resolved_x < wb.resolved_x) : (wa.resolved_y < wb.resolved_y);
        });
        const hud_widget_t &first = ed->profile.widgets[indices[0]];
        const hud_widget_t &last = ed->profile.widgets[indices[n - 1]];
        const float span_start = horiz ? (float)first.resolved_x : (float)first.resolved_y;
        const float span_end = horiz ? (float)(last.resolved_x + last.resolved_w)
                                     : (float)(last.resolved_y + last.resolved_h);
        float sum_sizes = 0.0f;
        for (int k = 0; k < n; ++k) {
            sum_sizes += horiz ? (float)ed->profile.widgets[indices[k]].resolved_w
                               : (float)ed->profile.widgets[indices[k]].resolved_h;
        }
        const float gap_px = ((span_end - span_start) - sum_sizes) / (float)(n - 1);
        float cursor = span_start + (horiz ? (float)first.resolved_w : (float)first.resolved_h) + gap_px;
        for (int k = 1; k < n - 1; ++k) {
            hud_widget_t &w = ed->profile.widgets[indices[k]];
            const hud_rect_t pr = WidgetParentRect(&ed->profile, &ed->viewport, &w);
            if (!w.locked) {
                if (horiz) {
                    const float dx_px = cursor - (float)w.resolved_x;
                    w.x.value += PixelsToDimDelta(dx_px, w.x.unit, ed->viewport.unit_px, (float)pr.w);
                } else {
                    const float dy_px = cursor - (float)w.resolved_y;
                    w.y.value += PixelsToDimDelta(dy_px, w.y.unit, ed->viewport.unit_px, (float)pr.h);
                }
                changed = true;
            }
            cursor += (horiz ? (float)w.resolved_w : (float)w.resolved_h) + gap_px;
        }
    }

    if (changed) {
        HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);
        HudEditor_PushUndoSnapshot(ed);
    }
}

int BuildOutlinerTree(const hud_profile_t *prof, const char *filter,
                      int out_indices[HUD_MAX_WIDGETS], int out_depth[HUD_MAX_WIDGETS])
{
    const bool has_filter = (filter && filter[0] != '\0');
    if (has_filter) {
        int cnt = 0;
        for (int i = 0; i < prof->num_widgets; ++i) {
            const hud_widget_t &w = prof->widgets[i];
            if (StrContainsI(w.id, filter) || StrContainsI(HudWidgetTypeToName(w.type), filter)) {
                out_indices[cnt] = i;
                out_depth[cnt] = (w.parent_index >= 0) ? 1 : 0;
                ++cnt;
            }
        }
        return cnt;
    }

    bool emitted[HUD_MAX_WIDGETS] = {};
    int cnt = 0;
    struct stack_item_t { int idx; int depth; };
    stack_item_t stack[HUD_MAX_WIDGETS];

    for (int root = 0; root < prof->num_widgets; ++root) {
        if (emitted[root]) continue;
        if (prof->widgets[root].parent_index >= 0 && prof->widgets[root].parent_index < prof->num_widgets) {
            continue;
        }
        int sp = 0;
        stack[sp++] = { root, 0 };
        while (sp > 0 && cnt < HUD_MAX_WIDGETS) {
            const stack_item_t cur = stack[--sp];
            if (emitted[cur.idx]) continue;
            emitted[cur.idx] = true;
            out_indices[cnt] = cur.idx;
            out_depth[cnt] = cur.depth;
            ++cnt;
            // Push children in reverse order so they pop in natural order
            for (int c = prof->num_widgets - 1; c >= 0; --c) {
                if (!emitted[c] && prof->widgets[c].parent_index == cur.idx) {
                    if (sp < HUD_MAX_WIDGETS) {
                        stack[sp++] = { c, cur.depth + 1 };
                    }
                }
            }
        }
    }
    // Emit any remaining (e.g. broken cycles)
    for (int i = 0; i < prof->num_widgets && cnt < HUD_MAX_WIDGETS; ++i) {
        if (!emitted[i]) {
            out_indices[cnt] = i;
            out_depth[cnt] = 0;
            ++cnt;
        }
    }
    return cnt;
}

void DrawAddWidgetPopup(hud_editor_t *ed, const hud_rect_t &anchor_r)
{
    if (!ed->add_menu_open) return;

    struct add_cat_t {
        const char *name;
        int count;
        hud_widget_type_t types[12];
    };
    static const add_cat_t kCats[6] = {
        { "Combat", 12, { HUD_W_HEALTH, HUD_W_ARMOR, HUD_W_EFFECTIVE_HEALTH, HUD_W_AMMO,
                          HUD_W_AMMO_WARNING, HUD_W_WEAPON_BAR, HUD_W_WEAPON_CROSS, HUD_W_CROSSHAIR,
                          HUD_W_DAMAGE_INDICATOR, HUD_W_DAMAGE_NUMBERS, HUD_W_STUNNED, HUD_W_ZOOM } },
        { "Match & Scores", 9, { HUD_W_CLOCK, HUD_W_SCORES_TEAM, HUD_W_SCORES_INDIVIDUAL,
                                 HUD_W_ITEM_TIMERS, HUD_W_POWERUPS, HUD_W_TEAM_INFO,
                                 HUD_W_TEAM_STATUS, HUD_W_TEAMMATES, HUD_W_MINIMAP } },
        { "Feeds & Chat", 7, { HUD_W_OBITUARIES, HUD_W_VOICES, HUD_W_CHAT, HUD_W_AWARDS,
                               HUD_W_PICKUP, HUD_W_POINTED_PLAYER, HUD_W_HELP_MESSAGE } },
        { "Movement", 4, { HUD_W_SPEED, HUD_W_STRAFE, HUD_W_KEYSTATE, HUD_W_RACE_TIMERS } },
        { "Overlays", 4, { HUD_W_FPS, HUD_W_NET_ICON, HUD_W_CHASING, HUD_W_DOWNLOAD } },
        { "Custom", 4, { HUD_W_CUSTOM_BOX, HUD_W_CUSTOM_BAR, HUD_W_CUSTOM_TEXT, HUD_W_CUSTOM_ICON } }
    };

    hud_ui_ctx_t *ui = &ed->ui;
    const float s = ui->ui_scale;
    const int row_h = (int)std::lroundf(22.0f * s);
    const int cat_w = (int)std::lroundf(114.0f * s);
    const int item_w = (int)std::lroundf(142.0f * s);
    const int pad = (int)std::lroundf(6.0f * s);
    const int pop_w = cat_w + item_w + pad * 3;
    const int pop_h = 12 * row_h + pad * 2;

    int px = anchor_r.x;
    int py = anchor_r.y + anchor_r.h + 2;
    if (px + pop_w > ed->last_vid_w - 4) px = ed->last_vid_w - pop_w - 4;
    if (px < 4) px = 4;
    if (py + pop_h > ed->last_vid_h - 4) py = (std::max)(4, anchor_r.y - pop_h - 2);

    const hud_rect_t pop_r = { px, py, pop_w, pop_h };
    const bool over_pop = HudUiPointInRect(ui->mouse_x, ui->mouse_y, pop_r);
    if (over_pop) {
        ui->pointer_over_ui = true;
    }

    HudUiDrawChromeBox(&ed->host, pop_r, 4.0f * s, kColPanelBg, kColChromeFocus);

    // Categories column
    for (int c = 0; c < 6; ++c) {
        const hud_rect_t cr = { px + pad, py + pad + c * row_h, cat_w, row_h - 1 };
        const bool active = (ed->add_cat_idx == c);
        const bool hov = HudUiPointInRect(ui->mouse_x, ui->mouse_y, cr);
        if (hov) {
            ed->add_cat_idx = c;
        }
        const float bg[4] = { active ? 0.247f : 0.125f, active ? 0.235f : 0.114f, active ? 0.286f : 0.161f, 0.98f };
        HudUiDrawChromeBox(&ed->host, cr, 3.0f * s, bg, active ? kColChromeFocus : kColPanelBorder);
        if (ed->ui_font) {
            HudDrawText(&ed->host, cr.x + 6, cr.y + cr.h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        kCats[c].name, ed->ui_font, (active || hov) ? kColTextWhite : kColButtonText, false);
        }
    }

    // Divider
    HudDrawRect(&ed->host, px + pad + cat_w + pad / 2, py + pad, 1, pop_h - pad * 2, kColDivider);

    // Items in active category
    const add_cat_t &cat = kCats[ClampI(ed->add_cat_idx, 0, 5)];
    for (int i = 0; i < cat.count; ++i) {
        const hud_rect_t ir = { px + pad * 2 + cat_w, py + pad + i * row_h, item_w, row_h - 1 };
        const bool hov = HudUiPointInRect(ui->mouse_x, ui->mouse_y, ir);
        const float bg[4] = { hov ? 0.247f : 0.141f, hov ? 0.235f : 0.133f, hov ? 0.286f : 0.173f, 0.98f };
        HudUiDrawChromeBox(&ed->host, ir, 3.0f * s, bg, hov ? kColChromeFocus : kColPanelBorder);
        if (ed->ui_font) {
            HudDrawText(&ed->host, ir.x + 6, ir.y + ir.h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        HudWidgetTypeToName(cat.types[i]), ed->ui_font, kColTextWhite, false);
        }
        if (hov && ui->mouse_pressed) {
            ui->any_control_interacted = true;
            if (ed->profile.num_widgets < HUD_MAX_WIDGETS) {
                const hud_widget_type_t wt = cat.types[i];
                hud_widget_t &nw = ed->profile.widgets[ed->profile.num_widgets];
                HudWidgetInitDefault(&nw, wt);
                if (wt == HUD_W_EFFECTIVE_HEALTH) {
                    nw.anchor_h = HUD_ANCHOR_CENTER;
                    nw.anchor_v = HUD_ANCHOR_MIDDLE;
                    nw.pivot_h = HUD_ANCHOR_CENTER;
                    nw.pivot_v = HUD_ANCHOR_MIDDLE;
                    nw.x = HudDimHu(0.0f);
                    nw.y = HudDimHu(0.0f);
                    nw.w = HudDimHu(64.0f);
                    nw.h = HudDimHu(20.0f);
                    nw.vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
                    nw.vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_POSTMATCH;
                    CopyStr(nw.style.font_family, sizeof(nw.style.font_family), "con_fontSystem");
                    nw.style.font_size = 14.0f;
                    nw.style.font_style = HUD_FONT_BOLD;
                    nw.style.text_shadow = true;
                    nw.style.shadow_offset = HudDimHu(0.6f);
                    nw.style.text_align = 1;
                    nw.style.show_icon = false;
                    nw.style.show_bar = false;
                    nw.style.show_value = true;
                    nw.param_float[0] = 200.0f;
                    nw.style.num_rules = 3;
                    nw.style.rules[0].stat_id = HUD_STAT_EFFECTIVE_HEALTH;
                    nw.style.rules[0].op = RULE_LT;
                    nw.style.rules[0].threshold = 150.0f;
                    nw.style.rules[0].override_fg = true;
                    nw.style.rules[0].fg_color[0] = 1.0f; nw.style.rules[0].fg_color[1] = 0.90f; nw.style.rules[0].fg_color[2] = 0.20f; nw.style.rules[0].fg_color[3] = 1.0f;
                    nw.style.rules[1].stat_id = HUD_STAT_EFFECTIVE_HEALTH;
                    nw.style.rules[1].op = RULE_LT;
                    nw.style.rules[1].threshold = 75.0f;
                    nw.style.rules[1].override_fg = true;
                    nw.style.rules[1].fg_color[0] = 1.0f; nw.style.rules[1].fg_color[1] = 0.22f; nw.style.rules[1].fg_color[2] = 0.22f; nw.style.rules[1].fg_color[3] = 1.0f;
                    nw.style.rules[1].pulse = true;
                    nw.style.rules[2].stat_id = HUD_STAT_EFFECTIVE_HEALTH;
                    nw.style.rules[2].op = RULE_GE;
                    nw.style.rules[2].threshold = 200.0f;
                    nw.style.rules[2].override_fg = true;
                    nw.style.rules[2].fg_color[0] = 0.60f; nw.style.rules[2].fg_color[1] = 0.80f; nw.style.rules[2].fg_color[2] = 1.00f; nw.style.rules[2].fg_color[3] = 1.0f;
                }
                MakeUniqueWidgetId(&ed->profile, HudWidgetTypeToName(wt), nw.id, sizeof(nw.id));
                const int new_idx = ed->profile.num_widgets++;
                ed->preview_vis_override[new_idx] = 0;
                SelectSingle(ed, new_idx);
                ed->outliner_scroll_to_idx = new_idx;
                ed->inspector_tab = 0;
                HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
                HudEditor_PushUndoSnapshot(ed);
            }
            ed->add_menu_open = false;
            return;
        }
    }

    if (ui->mouse_pressed && !over_pop && !HudUiPointInRect(ui->mouse_x, ui->mouse_y, anchor_r)) {
        ed->add_menu_open = false;
        ui->any_control_interacted = true;
        ui->pointer_over_ui = true;
    }
}

void DrawSidePanel(hud_editor_t *ed, const hud_rect_t &panel_r)
{
    if (ed->panel_collapsed) return;

    hud_ui_ctx_t *ui = &ed->ui;
    const float s = ui->ui_scale;
    HudDrawRect(&ed->host, panel_r.x, panel_r.y, panel_r.w, panel_r.h, kColPanelBg);
    HudDrawBorder(&ed->host, panel_r.x, panel_r.y, panel_r.w, panel_r.h, 1, kColPanelBorder);
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, panel_r)) {
        ui->pointer_over_ui = true;
    }

    const int pad = (int)std::lroundf(6.0f * s);
    const int row_h = (int)std::lroundf(22.0f * s);
    const int gap = (int)std::lroundf(4.0f * s);
    const int cw = panel_r.w - pad * 2 - 8;

    // -----------------------------------------------------------------------
    // A. Pinned Top Outliner Pane (~34% of panel height)
    // -----------------------------------------------------------------------
    const int min_out_h = (panel_r.h < 360) ? (int)((float)panel_r.h * 0.34f) : (int)std::lroundf(165.0f * s);
    const int max_out_h = (std::max)(min_out_h, (int)std::lroundf(300.0f * s));
    const int outliner_h = ClampI((int)std::lroundf((float)panel_r.h * 0.34f), min_out_h, max_out_h);
    const hud_rect_t out_r = { panel_r.x + 1, panel_r.y + 1, panel_r.w - 2, outliner_h };

    int oy = out_r.y + pad;
    const int ox = out_r.x + pad;
    const int ocw = out_r.w - pad * 2;

    // Outliner header + [+ Add] + [Dup] + [Del]
    const int icon_sz = row_h;
    const int add_w = (int)std::lroundf(54.0f * s);
    const bool has_sel = (ed->primary_sel >= 0 && ed->primary_sel < ed->profile.num_widgets);
    if (ed->ui_font_bold) {
        char ohdr[48];
        std::snprintf(ohdr, sizeof(ohdr), "Outliner (%d/%d)", ed->profile.num_widgets, HUD_MAX_WIDGETS);
        HudDrawText(&ed->host, ox + 2, oy + row_h / 2, HUD_ALIGN_LEFT_MIDDLE, ohdr, ed->ui_font_bold, kColTextWhite, false);
    }

    const hud_rect_t del_r = { ox + ocw - icon_sz, oy, icon_sz, row_h };
    const hud_rect_t dup_r = { del_r.x - icon_sz - 2, oy, icon_sz, row_h };
    const hud_rect_t add_r = { dup_r.x - add_w - 4, oy, add_w, row_h };

    const bool was_add_open = ed->add_menu_open;
    if (HudUiButton(ui, HudUiHashId("wl_add_open"), add_r, "+ Add", ed->add_menu_open,
                    ed->profile.num_widgets < HUD_MAX_WIDGETS)) {
        ed->add_menu_open = !ed->add_menu_open;
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, add_r)) {
        HudUiSetTooltip(ui, "Add new widget from categories");
    }

    // Mask pointer behind the open + Add Widget popup so clicks/scrolls do not bleed through
    // into Dup/Del, wl_filter, Outliner rows/scroll, Inspector tabs, or insp_scroll.
    const bool masked_for_add = ed->add_menu_open || was_add_open;
    hud_ui_saved_pointer_t saved_add_ptr = {};
    if (masked_for_add) {
        saved_add_ptr = MaskUiPointer(ui);
    }

    if (HudUiIconButton(ui, HudUiHashId("wl_dup"), dup_r, HUD_UI_ICON_DUPLICATE, false,
                        has_sel && ed->profile.num_widgets < HUD_MAX_WIDGETS)) {
        DuplicateSelected(ed);
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, dup_r)) {
        HudUiSetTooltip(ui, "Duplicate selected widget");
    }
    if (HudUiIconButton(ui, HudUiHashId("wl_del"), del_r, HUD_UI_ICON_TRASH, false, has_sel)) {
        DeleteSelected(ed);
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, del_r)) {
        HudUiSetTooltip(ui, "Delete selected widget (Del)");
    }
    oy += row_h + gap;

    // Outliner search/filter input
    HudUiTextInput(ui, HudUiHashId("wl_filter"), { ox, oy, ocw, row_h }, "Filter",
                   ed->outliner_filter, sizeof(ed->outliner_filter));
    oy += row_h + gap;

    // Outliner scroll list (sibling to insp_scroll - zero nested scroll)
    const int list_h = (std::max)(28, out_r.y + out_r.h - oy - pad);
    const hud_rect_t list_r = { ox, oy, ocw, list_h };
    HudDrawRect(&ed->host, list_r.x, list_r.y, list_r.w, list_r.h, kColWorkspaceBg);
    HudDrawBorder(&ed->host, list_r.x, list_r.y, list_r.w, list_r.h, 1, kColPanelBorder);

    int tree_indices[HUD_MAX_WIDGETS];
    int tree_depth[HUD_MAX_WIDGETS];
    const int tree_count = BuildOutlinerTree(&ed->profile, ed->outliner_filter, tree_indices, tree_depth);
    const int item_h = (int)std::lroundf(22.0f * s);
    ed->outliner_content_h = (float)(tree_count * item_h + 4);

    const hud_rect_t list_inner = { list_r.x + 1, list_r.y + 1, list_r.w - 2, list_r.h - 2 };

    // Handle auto-scroll to selected / newly added widget
    if (ed->outliner_scroll_to_idx >= 0) {
        for (int row = 0; row < tree_count; ++row) {
            if (tree_indices[row] == ed->outliner_scroll_to_idx) {
                const float row_top = (float)(row * item_h);
                const float row_bot = row_top + (float)item_h;
                if (row_top < ed->outliner_scroll) {
                    ed->outliner_scroll = row_top;
                } else if (row_bot > ed->outliner_scroll + (float)(list_inner.h - 4)) {
                    ed->outliner_scroll = row_bot - (float)(list_inner.h - 4);
                }
                break;
            }
        }
        ed->outliner_scroll_to_idx = -1;
    }

    bool outliner_commit = false;
    if (HudUiBeginScrollArea(ui, HudUiHashId("wl_scroll"), list_inner,
                             &ed->outliner_scroll, ed->outliner_content_h)) {
        int ly = list_inner.y + 2 - (int)std::lroundf(ed->outliner_scroll);
        const int tog_w = (int)std::lroundf(20.0f * s);
        for (int row = 0; row < tree_count; ++row) {
            if (ly + item_h >= list_inner.y && ly <= list_inner.y + list_inner.h) {
                const int idx = tree_indices[row];
                const int depth = tree_depth[row];
                hud_widget_t &w = ed->profile.widgets[idx];

                const int sb_pad = (ed->outliner_content_h > (float)list_inner.h) ? 9 : 2;
                const int row_w = list_inner.w - sb_pad - 2;
                const int eye_x = list_inner.x + row_w - tog_w * 2 - 2;
                const int lk_x = eye_x + tog_w + 2;
                const hud_rect_t nr = { list_inner.x + 2, ly, (std::max)(20, eye_x - list_inner.x - 4), item_h - 1 };
                const hud_rect_t er = { eye_x, ly, tog_w, item_h - 1 };
                const hud_rect_t lr = { lk_x, ly, tog_w, item_h - 1 };

                const bool is_sel = ed->selected[idx];
                const bool naturally_vis = IsWidgetActiveInPreset(w, &ed->telemetry);
                const bool editor_vis = IsWidgetEditorVisible(ed, idx);
                const bool is_fs = IsFullScreenOverlay(w, ed->last_vid_w, ed->last_vid_h);
                const bool hov_row = !HudUiHasOpenPopup(ui) && !ed->add_menu_open &&
                                     HudUiPointInRect(ui->mouse_x, ui->mouse_y, list_inner) &&
                                     HudUiPointInRect(ui->mouse_x, ui->mouse_y, nr);
                if (hov_row) {
                    ui->pointer_over_ui = true;
                    ui->hot_id = HudUiHashIdIdx("wli_sel", idx);
                    if (!w.enabled) {
                        HudUiSetTooltip(ui, "Disabled in .hud (enable in Inspector)");
                    } else if (is_fs) {
                        HudUiSetTooltip(ui, "Fullscreen overlay - select here in Outliner (ignored by canvas clicks)");
                    } else if (!naturally_vis && editor_vis) {
                        HudUiSetTooltip(ui, "Previewing widget hidden in current gametype");
                    } else if (!naturally_vis) {
                        HudUiSetTooltip(ui, "Hidden in current gametype (click eye to preview)");
                    }
                    if (ui->mouse_pressed) {
                        ui->any_control_interacted = true;
                        const bool would_change_sel = ui->shift_down || (ed->primary_sel != idx) || !ed->selected[idx];
                        if (ui->focus_text_id != 0 && would_change_sel) {
                            // Defer selection switch until after Inspector renders so focused
                            // TextInput/DragFloat/SliderFloat blur-commits to the prior widget first.
                            ed->pending_outliner_click_idx = idx;
                            ed->pending_outliner_shift = ui->shift_down;
                        } else if (ui->shift_down) {
                            ed->selected[idx] = !ed->selected[idx];
                            if (ed->selected[idx]) {
                                if (ed->primary_sel != idx) {
                                    HudEditor_FlushColorPicker(ed);
                                }
                                ed->primary_sel = idx;
                            } else {
                                ClampSelection(ed);
                            }
                        } else {
                            SelectSingle(ed, idx);
                        }
                    }
                }

                const float rbg[4] = {
                    is_sel ? 0.247f : (hov_row ? 0.196f : 0.110f),
                    is_sel ? 0.235f : (hov_row ? 0.184f : 0.100f),
                    is_sel ? 0.286f : (hov_row ? 0.239f : 0.140f),
                    0.98f
                };
                HudUiDrawChromeBox(&ed->host, nr, 2.0f * s, rbg, is_sel ? kColChromeFocus : kColPanelBorder);

                // Status dot: green=active in gametype, sky-blue=preview-forced ON, amber=hidden by gametype, grey=disabled
                const float col_green[4] = { 0.30f, 0.88f, 0.48f, 1.0f };
                const float col_amber[4] = { 0.94f, 0.65f, 0.22f, 1.0f };
                const float col_grey[4]  = { 0.44f, 0.41f, 0.50f, 1.0f };
                const float *dot_col = !w.enabled ? col_grey
                                     : (naturally_vis ? col_green
                                     : (editor_vis ? kColSelOutline : col_amber));
                const int indent_px = ClampI(depth * (int)std::lroundf(10.0f * s), 0, 28);
                const int dot_sz = ClampI((int)std::lroundf(5.0f * s), 4, 7);
                HudDrawRoundedRect(&ed->host, nr.x + 4 + indent_px, nr.y + (nr.h - dot_sz) / 2,
                                   dot_sz, dot_sz, (float)dot_sz * 0.5f, dot_col);

                const int fs_badge_w = is_fs ? (int)std::lroundf(18.0f * s) : 0;
                const int tx = nr.x + 8 + indent_px + dot_sz;
                const int tw = nr.x + nr.w - tx - 3 - fs_badge_w;
                if (ed->ui_font && tw > 8) {
                    char lbl[96];
                    FormatWidgetDisplayName(w, depth > 0, true, false, lbl, sizeof(lbl));
                    const float *lbl_col = editor_vis ? kColTextWhite : kColTextDim;
                    if (ed->host.DrawClampString) {
                        float tcol[4] = { lbl_col[0], lbl_col[1], lbl_col[2], lbl_col[3] };
                        const int ty = nr.y + (nr.h - ui->font_h) / 2;
                        ed->host.DrawClampString(tx, ty, lbl, tx, nr.y, tx + tw, nr.y + nr.h, ed->ui_font, tcol, 0);
                    } else {
                        HudDrawText(&ed->host, tx, nr.y + nr.h / 2, HUD_ALIGN_LEFT_MIDDLE,
                                    lbl, ed->ui_font, lbl_col, false);
                    }
                }
                if (is_fs && ed->ui_font && fs_badge_w > 0) {
                    HudDrawText(&ed->host, nr.x + nr.w - 3, nr.y + nr.h / 2, HUD_ALIGN_RIGHT_MIDDLE,
                                "FS", ed->ui_font, kColTextDim, false);
                }

                if (HudUiIconButton(ui, HudUiHashIdIdx("wli_en", idx), er,
                                    editor_vis ? HUD_UI_ICON_EYE_OPEN : HUD_UI_ICON_EYE_CLOSED, editor_vis, true)) {
                    if (editor_vis) {
                        ed->preview_vis_override[idx] = (naturally_vis || (ed->show_hidden_widgets && w.enabled)) ? -1 : 0;
                    } else {
                        ed->preview_vis_override[idx] = (!naturally_vis) ? 1 : 0;
                    }
                }
                if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, list_inner) &&
                    HudUiPointInRect(ui->mouse_x, ui->mouse_y, er)) {
                    HudUiSetTooltip(ui, editor_vis
                                            ? "Hide in editor preview (saved Enabled is in Inspector)"
                                            : "Show in editor preview (does not modify saved .hud)");
                }
                if (HudUiIconButton(ui, HudUiHashIdIdx("wli_lk", idx), lr,
                                    w.locked ? HUD_UI_ICON_LOCK_CLOSED : HUD_UI_ICON_LOCK_OPEN, w.locked, true)) {
                    w.locked = !w.locked;
                    outliner_commit = true;
                }
            }
            ly += item_h;
        }
        HudUiEndScrollArea(ui, list_inner, &ed->outliner_scroll, ed->outliner_content_h);
    }

    // Splitter line between Outliner and Inspector
    const int split_y = panel_r.y + 1 + outliner_h;
    HudDrawRect(&ed->host, panel_r.x + 1, split_y, panel_r.w - 2, 2, kColPanelBorder);

    // -----------------------------------------------------------------------
    // B. Bottom Tabbed Inspector Pane (Widget | Theme | Profile)
    // -----------------------------------------------------------------------
    const int tab_h = (int)std::lroundf(26.0f * s);
    const int tab_y = split_y + 4;
    const int tab_w = (panel_r.w - pad * 2 - 8) / 3;
    const int tab_w_last = panel_r.w - pad * 2 - tab_w * 2 - 8;
    if (HudUiButton(ui, HudUiHashId("tab_widget"), { panel_r.x + pad, tab_y, tab_w, tab_h },
                    "Widget", ed->inspector_tab == 0, true)) {
        if (ed->inspector_tab != 0) {
            HudEditor_FlushColorPicker(ed);
            ed->inspector_tab = 0;
        }
    }
    if (HudUiButton(ui, HudUiHashId("tab_theme"), { panel_r.x + pad + tab_w + 4, tab_y, tab_w, tab_h },
                    "Theme", ed->inspector_tab == 1, true)) {
        if (ed->inspector_tab != 1) {
            HudEditor_FlushColorPicker(ed);
            ed->inspector_tab = 1;
        }
    }
    if (HudUiButton(ui, HudUiHashId("tab_profile"), { panel_r.x + pad + (tab_w + 4) * 2, tab_y, tab_w_last, tab_h },
                    "Profile", ed->inspector_tab == 2, true)) {
        if (ed->inspector_tab != 2) {
            HudEditor_FlushColorPicker(ed);
            ed->inspector_tab = 2;
        }
    }

    const int tab_idx = ClampI(ed->inspector_tab, 0, 2);
    const int insp_top = tab_y + tab_h + 4;
    const hud_rect_t scroll_r = {
        panel_r.x + 1,
        insp_top,
        panel_r.w - 2,
        (std::max)(20, panel_r.y + panel_r.h - 1 - insp_top)
    };
    if (!HudUiBeginScrollArea(ui, HudUiHashId("insp_scroll"), scroll_r,
                              &ed->inspector_scroll[tab_idx], ed->inspector_content_h[tab_idx])) {
        if (masked_for_add) {
            RestoreUiPointer(ui, saved_add_ptr);
        }
        if (ed->pending_outliner_click_idx >= 0 && ed->pending_outliner_click_idx < ed->profile.num_widgets) {
            const int pidx = ed->pending_outliner_click_idx;
            if (ed->pending_outliner_shift) {
                ed->selected[pidx] = !ed->selected[pidx];
                if (ed->selected[pidx]) {
                    if (ed->primary_sel != pidx) {
                        HudEditor_FlushColorPicker(ed);
                    }
                    ed->primary_sel = pidx;
                } else {
                    ClampSelection(ed);
                }
            } else {
                SelectSingle(ed, pidx);
            }
        }
        ed->pending_outliner_click_idx = -1;
        ed->pending_outliner_shift = false;
        if (outliner_commit) HudEditor_PushUndoSnapshot(ed);
        DrawAddWidgetPopup(ed, add_r);
        return;
    }

    const int x = panel_r.x + pad;
    const int start_y = insp_top + pad - (int)std::lroundf(ed->inspector_scroll[tab_idx]);
    int y = start_y;
    bool need_commit = outliner_commit;
    bool need_resolve = false;

    auto tip = [&](const hud_rect_t &rr, const char *txt) {
        if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, scroll_r) && HudUiPointInRect(ui->mouse_x, ui->mouse_y, rr)) {
            HudUiSetTooltip(ui, txt);
        }
    };

    if (ed->inspector_tab == 1) {
        // ==================== THEME TAB (GLOBAL BATCH TOOLS) ====================
        bool fin = false;
        const int half_w = (cw - 4) / 2;

        if (ed->ui_font_bold) {
            HudDrawText(&ed->host, x, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        "Global Typography", ed->ui_font_bold, kColTextWhite, false);
        }
        y += row_h + gap;

        static const char *const kThemeFonts[6] = {
            "con_fontSystem", "default", "Virtue", "Droid Sans", "Hemi Head", "con_fontSystemMono"
        };
        const int apply_w = (int)std::lroundf(62.0f * s);
        const int dd_w = (std::max)(60, cw - apply_w - 4);
        hud_rect_t rtf = { x, y, dd_w, row_h };
        HudUiDropdown(ui, HudUiHashId("th_font"), rtf, "Font", &ed->theme_font_idx, kThemeFonts, 6);
        tip(rtf, "Font family to apply across all text widgets");
        if (HudUiButton(ui, HudUiHashId("th_font_apply"), { x + dd_w + 4, y, apply_w, row_h }, "Apply", false, true)) {
            const char *fname = kThemeFonts[ClampI(ed->theme_font_idx, 0, 5)];
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                hud_widget_t &tw = ed->profile.widgets[i];
                if (WidgetUsesText(tw.type)) {
                    CopyStr(tw.style.font_family, sizeof(tw.style.font_family), fname);
                    tw.cached_font = nullptr;
                    tw.cached_font_px = 0;
                }
            }
            need_commit = true;
            SetToast(ed, "Applied global font to all text widgets", false, ui->time_ms);
        }
        y += row_h + gap;

        static const char *const kThemeFStyles[4] = { "normal", "italic", "bold", "bold-italic" };
        hud_rect_t rts = { x, y, dd_w, row_h };
        HudUiDropdown(ui, HudUiHashId("th_fstyle"), rts, "Style", &ed->theme_font_style, kThemeFStyles, 4);
        if (HudUiButton(ui, HudUiHashId("th_fstyle_apply"), { x + dd_w + 4, y, apply_w, row_h }, "Apply", false, true)) {
            const std::uint8_t fst = (std::uint8_t)ClampI(ed->theme_font_style, 0, 3);
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                hud_widget_t &tw = ed->profile.widgets[i];
                if (WidgetUsesText(tw.type)) {
                    tw.style.font_style = fst;
                    tw.cached_font = nullptr;
                    tw.cached_font_px = 0;
                }
            }
            need_commit = true;
            SetToast(ed, "Applied global font style to all text widgets", false, ui->time_ms);
        }
        y += row_h + gap;

        if (HudUiButton(ui, HudUiHashId("th_fsize_dn"), { x, y, half_w, row_h }, "Font Size -10%", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                hud_widget_t &tw = ed->profile.widgets[i];
                if (WidgetUsesText(tw.type)) {
                    tw.style.font_size = ClampF(tw.style.font_size * 0.9f, 3.0f, 48.0f);
                    tw.cached_font = nullptr;
                    tw.cached_font_px = 0;
                }
            }
            need_commit = true;
            SetToast(ed, "Scaled all font sizes -10%", false, ui->time_ms);
        }
        if (HudUiButton(ui, HudUiHashId("th_fsize_up"), { x + half_w + 4, y, cw - half_w - 4, row_h }, "Font Size +10%", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                hud_widget_t &tw = ed->profile.widgets[i];
                if (WidgetUsesText(tw.type)) {
                    tw.style.font_size = ClampF(tw.style.font_size * 1.1f, 3.0f, 48.0f);
                    tw.cached_font = nullptr;
                    tw.cached_font_px = 0;
                }
            }
            need_commit = true;
            SetToast(ed, "Scaled all font sizes +10%", false, ui->time_ms);
        }
        y += row_h + gap * 2;

        // Digits & Bars
        if (ed->ui_font_bold) {
            HudDrawText(&ed->host, x, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        "Global Digits & Bars", ed->ui_font_bold, kColTextWhite, false);
        }
        y += row_h + gap;

        if (HudUiButton(ui, HudUiHashId("th_dig_spr"), { x, y, half_w, row_h }, "Sprite Digits", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                if (WidgetSupportsNumericSprites(ed->profile.widgets[i].type)) {
                    ed->profile.widgets[i].style.numeric_sprites = true;
                }
            }
            need_commit = true;
            SetToast(ed, "Switched numeric widgets to sprite digits", false, ui->time_ms);
        }
        if (HudUiButton(ui, HudUiHashId("th_dig_ttf"), { x + half_w + 4, y, cw - half_w - 4, row_h }, "TTF Digits", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                if (WidgetSupportsNumericSprites(ed->profile.widgets[i].type)) {
                    ed->profile.widgets[i].style.numeric_sprites = false;
                }
            }
            need_commit = true;
            SetToast(ed, "Switched numeric widgets to TTF font", false, ui->time_ms);
        }
        y += row_h + gap;

        if (HudUiButton(ui, HudUiHashId("th_bar_tex"), { x, y, half_w, row_h }, "Textured Bars", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                hud_widget_t &tw = ed->profile.widgets[i];
                if (tw.type == HUD_W_HEALTH || tw.type == HUD_W_ARMOR || tw.type == HUD_W_EFFECTIVE_HEALTH || tw.type == HUD_W_AMMO) {
                    CopyStr(tw.param_str, sizeof(tw.param_str), "gfx/2d/progressbar");
                    tw.style.show_bar = true;
                    if (tw.style.bar_mode == HUD_BAR_NONE) tw.style.bar_mode = HUD_BAR_HORIZONTAL;
                }
            }
            need_commit = true;
            SetToast(ed, "Applied textured progress bars", false, ui->time_ms);
        }
        if (HudUiButton(ui, HudUiHashId("th_bar_vec"), { x + half_w + 4, y, cw - half_w - 4, row_h }, "Vector Bars", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                hud_widget_t &tw = ed->profile.widgets[i];
                if (tw.type == HUD_W_HEALTH || tw.type == HUD_W_ARMOR || tw.type == HUD_W_EFFECTIVE_HEALTH || tw.type == HUD_W_AMMO) {
                    tw.param_str[0] = '\0';
                    tw.style.show_bar = true;
                    if (tw.style.bar_mode == HUD_BAR_NONE) tw.style.bar_mode = HUD_BAR_HORIZONTAL;
                    if (tw.style.border_width.value <= 0.0f) tw.style.border_width = HudDimPx(1.0f);
                }
            }
            need_commit = true;
            SetToast(ed, "Switched to flat vector bars", false, ui->time_ms);
        }
        y += row_h + gap * 2;

        // Global Drop Shadow
        if (ed->ui_font_bold) {
            HudDrawText(&ed->host, x, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        "Global Drop Shadow", ed->ui_font_bold, kColTextWhite, false);
        }
        y += row_h + gap;

        if (HudUiButton(ui, HudUiHashId("th_shd_on"), { x, y, half_w, row_h }, "Shadow On", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                if (WidgetUsesText(ed->profile.widgets[i].type)) ed->profile.widgets[i].style.text_shadow = true;
            }
            need_commit = true;
            SetToast(ed, "Enabled drop shadow on all text widgets", false, ui->time_ms);
        }
        if (HudUiButton(ui, HudUiHashId("th_shd_off"), { x + half_w + 4, y, cw - half_w - 4, row_h }, "Shadow Off", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                if (WidgetUsesText(ed->profile.widgets[i].type)) ed->profile.widgets[i].style.text_shadow = false;
            }
            need_commit = true;
            SetToast(ed, "Disabled drop shadow on all text widgets", false, ui->time_ms);
        }
        y += row_h + gap;

        chrome_dim_convert_ctx_t theme_chrome_ctx = { ed, -1 };
        HudUiDimField(ui, HudUiHashId("th_shdo"), { x, y, cw, row_h }, "Shd Off", &ed->theme_shadow_offset, 0.0f, 16.0f,
                      nullptr, &fin, ChromeDimConvertCb, &theme_chrome_ctx);
        y += row_h + gap;
        HudUiColorSwatch(ui, HudUiHashId("th_shdc"), { x, y, cw, row_h }, "Shd Col", ed->theme_shadow_color, &fin);
        y += row_h + gap;
        if (HudUiButton(ui, HudUiHashId("th_shd_apply"), { x, y, cw, row_h }, "Apply Shadow Style to All", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                hud_widget_t &tw = ed->profile.widgets[i];
                if (WidgetUsesText(tw.type)) {
                    tw.style.text_shadow = true;
                    tw.style.shadow_offset = ed->theme_shadow_offset;
                    for (int c = 0; c < 4; ++c) tw.style.shadow_color[c] = ed->theme_shadow_color[c];
                }
            }
            need_commit = true;
            SetToast(ed, "Applied shadow style to all text widgets", false, ui->time_ms);
        }
        y += row_h + gap * 2;

        // Global Panel Chrome
        if (ed->ui_font_bold) {
            HudDrawText(&ed->host, x, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        "Global Panel Chrome", ed->ui_font_bold, kColTextWhite, false);
        }
        y += row_h + gap;

        HudUiColorSwatch(ui, HudUiHashId("th_bg"), { x, y, cw, row_h }, "Panel BG", ed->theme_bg_color, &fin);
        y += row_h + gap;
        HudUiColorSwatch(ui, HudUiHashId("th_bc"), { x, y, cw, row_h }, "Border Col", ed->theme_border_color, &fin);
        y += row_h + gap;
        HudUiDimField(ui, HudUiHashId("th_bw"), { x, y, half_w, row_h }, "Border", &ed->theme_border_w, 0.0f, 16.0f,
                      nullptr, &fin, ChromeDimConvertCb, &theme_chrome_ctx);
        HudUiDimField(ui, HudUiHashId("th_cr"), { x + half_w + 4, y, cw - half_w - 4, row_h }, "Radius", &ed->theme_corner_r, 0.0f, 32.0f,
                      nullptr, &fin, ChromeDimConvertCb, &theme_chrome_ctx);
        y += row_h + gap;
        if (HudUiButton(ui, HudUiHashId("th_chr_apply"), { x, y, cw, row_h }, "Apply Chrome to Panel Widgets", false, true)) {
            for (int i = 0; i < ed->profile.num_widgets; ++i) {
                hud_widget_t &tw = ed->profile.widgets[i];
                if (IsFullScreenOverlay(tw, ed->last_vid_w, ed->last_vid_h)) continue;
                if (tw.type == HUD_W_CROSSHAIR || tw.type == HUD_W_ZOOM || tw.type == HUD_W_CUSTOM_ICON) continue;
                if (tw.style.bg_color[3] > 0.0f || tw.style.border_width.value > 0.0f ||
                    tw.type == HUD_W_HEALTH || tw.type == HUD_W_ARMOR || tw.type == HUD_W_EFFECTIVE_HEALTH ||
                    tw.type == HUD_W_AMMO || tw.type == HUD_W_SCORES_TEAM || tw.type == HUD_W_SCORES_INDIVIDUAL ||
                    tw.type == HUD_W_CHAT) {
                    for (int c = 0; c < 4; ++c) {
                        tw.style.bg_color[c] = ed->theme_bg_color[c];
                        tw.style.border_color[c] = ed->theme_border_color[c];
                    }
                    tw.style.border_width = ed->theme_border_w;
                    tw.style.corner_radius = ed->theme_corner_r;
                }
            }
            need_commit = true;
            SetToast(ed, "Applied global panel chrome", false, ui->time_ms);
        }
        y += row_h + gap;
    } else if (ed->inspector_tab == 2) {
        // ==================== PROFILE TAB ====================
        bool sub = false;
        bool fin = false;

        hud_rect_t r1 = { x, y, cw, row_h };
        HudUiTextInput(ui, HudUiHashId("p_name"), r1, "Profile Name", ed->profile.name, sizeof(ed->profile.name), &sub);
        if (sub) need_commit = true;
        tip(r1, ".hud keyword: hud \"<name>\"");
        y += row_h + gap;

        hud_rect_t r2 = { x, y, cw, row_h };
        HudUiTextInput(ui, HudUiHashId("p_auth"), r2, "Author", ed->profile.author, sizeof(ed->profile.author), &sub);
        if (sub) need_commit = true;
        tip(r2, ".hud keyword: author");
        y += row_h + gap;

        hud_rect_t r3 = { x, y, cw, row_h };
        HudUiSliderFloat(ui, HudUiHashId("p_scale"), r3, "Global Scale", &ed->profile.scale, 0.5f, 2.0f, 0.05f, "%.2f", nullptr, &fin);
        if (fin) need_commit = true;
        tip(r3, ".hud keyword: scale");
        y += row_h + gap;

        static const char *const kAspects[5] = { "16:9", "21:9", "16:10", "4:3", "Full (0)" };
        static const float kAspectVals[5] = { 16.0f / 9.0f, 21.0f / 9.0f, 16.0f / 10.0f, 4.0f / 3.0f, 0.0f };
        int aspect_idx = 0;
        for (int i = 0; i < 5; ++i) {
            if (std::fabs(ed->profile.safe_aspect_max - kAspectVals[i]) < 0.02f) {
                aspect_idx = i;
                break;
            }
        }
        hud_rect_t r4 = { x, y, cw, row_h };
        if (HudUiDropdown(ui, HudUiHashId("p_asp"), r4, "Safe Aspect", &aspect_idx, kAspects, 5)) {
            ed->profile.safe_aspect_max = kAspectVals[aspect_idx];
            need_commit = true;
        }
        tip(r4, ".hud keyword: safe_aspect");
        y += row_h + gap;

        hud_rect_t r5a = { x, y, (cw - 4) / 2, row_h };
        hud_rect_t r5b = { x + (cw - 4) / 2 + 4, y, cw - (cw - 4) / 2 - 4, row_h };
        HudUiDragFloat(ui, HudUiHashId("p_smarg"), r5a, "Margin", &ed->profile.safe_margin, 0.25f, 0.0f, 60.0f, "%.1f", nullptr, &fin);
        if (fin) need_commit = true;
        tip(r5a, ".hud keyword: safe_margin");
        int grid_idx = NearestPow2GridIndex(ed->profile.editor_grid_size);
        if (HudUiDropdown(ui, HudUiHashId("p_grid"), r5b, "Grid", &grid_idx, kGridPow2Labels, kGridPow2Count)) {
            ed->profile.editor_grid_size = kGridPow2Steps[grid_idx];
            need_commit = true;
        }
        tip(r5b, ".hud keyword: grid (pow2 hu; [ / ] keys)");
        y += row_h + gap * 2;

        // Backdrop Tester
        if (ed->ui_font_bold) {
            HudDrawText(&ed->host, x, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        "Backdrop Tester", ed->ui_font_bold, kColTextWhite, false);
        }
        y += row_h + gap;

        static const char *const kBgLabels[4] = { "Dark", "Mid", "Light", "Checker" };
        const int bg_bw = (cw - 6) / 4;
        for (int b = 0; b < 4; ++b) {
            const hud_rect_t br = { x + b * (bg_bw + 2), y, bg_bw, row_h };
            if (HudUiButton(ui, HudUiHashIdIdx("p_bgmode", b), br, kBgLabels[b], ed->backdrop_mode == b, true)) {
                ed->backdrop_mode = b;
            }
        }
        y += row_h + gap;

        hud_rect_t rdim = { x, y, cw, row_h };
        HudUiSliderFloat(ui, HudUiHashId("p_indim"), rdim, "In-Game Dim", &ed->ingame_dim, 0.0f, 0.75f, 0.02f, "%.2f");
        tip(rdim, "Dims 3D world behind HUD while in-game");
        y += row_h + gap * 2;

        // Profile Actions
        const int half_w = (cw - 4) / 2;
        if (HudUiButton(ui, HudUiHashId("p_rev"), { x, y, half_w, row_h }, "Revert", false, ed->dirty)) {
            HudEditor_FlushColorPicker(ed);
            HudEditor_Revert(ed);
            SetToast(ed, "Reverted unsaved changes", false, ui->time_ms);
        }
        if (HudUiButton(ui, HudUiHashId("p_rst"), { x + half_w + 4, y, half_w, row_h }, "Reset Default", false, true)) {
            HudEditor_FlushColorPicker(ed);
            HudEditor_ResetDefault(ed);
            SetToast(ed, "Reset to default HUD profile", false, ui->time_ms);
        }
        y += row_h + gap;

        hud_rect_t req = { x, y, cw, row_h };
        if (HudUiButton(ui, HudUiHashId("p_equip"), req, "Equip", false, true)) {
            HudEditor_FlushColorPicker(ed);
            char check_fn[80];
            const bool is_valid_custom = !ed->loaded_as_template &&
                                         HudValidateSaveName(ed->current_file_base, check_fn, sizeof(check_fn));
            if (ed->dirty && !is_valid_custom) {
                OpenSaveAsModal(ed);
                ed->save_as_equip = true;
                SetToast(ed, "Save a copy to equip edits", false, ui->time_ms);
            } else if (ed->dirty && is_valid_custom) {
                char err[128] = { 0 };
                if (HudEditor_Save(ed, err, sizeof(err))) {
                    if (ed->on_save) {
                        ed->on_save(ed->current_file_base, true, ed->on_save_user);
                    }
                    char msg[128];
                    std::snprintf(msg, sizeof(msg), "Saved & equipped %s", ed->current_file_base);
                    SetToast(ed, msg, false, ui->time_ms);
                } else {
                    SetToast(ed, err[0] ? err : "Save failed", true, ui->time_ms);
                }
            } else if (!ed->loaded_as_template && ed->current_file_base[0] != '\0') {
                if (ed->on_save) {
                    ed->on_save(ed->current_file_base, true, ed->on_save_user);
                }
                char msg[128];
                std::snprintf(msg, sizeof(msg), "Equipped %s", ed->current_file_base);
                SetToast(ed, msg, false, ui->time_ms);
            } else {
                OpenSaveAsModal(ed);
                ed->save_as_equip = true;
                SetToast(ed, "Save a copy to equip edits", false, ui->time_ms);
            }
        }
        tip(req, ed->is_spec_slot ? "Equip this HUD as Spectator HUD" : "Equip this HUD as Player HUD");
        y += row_h + gap;
    } else {
        // ==================== WIDGET TAB ====================
        const int sel_count = CountSelected(ed);
        if (sel_count >= 2) {
            HudUiDrawChromeBox(&ed->host, { x, y, cw, row_h * 3 + gap * 2 + 6 }, 3.0f * s, kColSectionBg, kColMultiOutline);
            if (ed->ui_font_bold) {
                char mhdr[48];
                std::snprintf(mhdr, sizeof(mhdr), "%d widgets selected", sel_count);
                HudDrawText(&ed->host, x + 6, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                            mhdr, ed->ui_font_bold, kColMultiOutline, false);
            }
            y += row_h + 2;

            // Align L/C/R/T/M/B
            static const char *const kAlignLbl[6] = { "L", "C", "R", "T", "M", "B" };
            const int aw = (cw - 12 - 10) / 6;
            for (int a = 0; a < 6; ++a) {
                const hud_rect_t ar = { x + 6 + a * (aw + 2), y, aw, row_h - 2 };
                if (HudUiButton(ui, HudUiHashIdIdx("ms_al", a), ar, kAlignLbl[a], false, true)) {
                    ApplyMultiSelectAlign(ed, a);
                }
            }
            y += row_h + 2;

            // Distribute H/V & Match W/H
            const int qw = (cw - 12 - 6) / 4;
            if (HudUiButton(ui, HudUiHashId("ms_dh"), { x + 6, y, qw, row_h - 2 }, "Dist H", false, sel_count >= 3)) {
                ApplyMultiSelectAlign(ed, 6);
            }
            if (HudUiButton(ui, HudUiHashId("ms_dv"), { x + 6 + qw + 2, y, qw, row_h - 2 }, "Dist V", false, sel_count >= 3)) {
                ApplyMultiSelectAlign(ed, 7);
            }
            if (HudUiButton(ui, HudUiHashId("ms_mw"), { x + 6 + (qw + 2) * 2, y, qw, row_h - 2 }, "Match W", false, true)) {
                ApplyMultiSelectAlign(ed, 8);
            }
            if (HudUiButton(ui, HudUiHashId("ms_mh"), { x + 6 + (qw + 2) * 3, y, qw, row_h - 2 }, "Match H", false, true)) {
                ApplyMultiSelectAlign(ed, 9);
            }
            y += row_h + gap + 4;
        }

        if (ed->primary_sel >= 0 && ed->primary_sel < ed->profile.num_widgets) {
            const int sel_idx = ed->primary_sel;
            hud_widget_t *w = &ed->profile.widgets[sel_idx];

            // 1. Identity & Hierarchy
            HudUiSectionHeader(ui, HudUiHashId("sec_id"), { x, y, cw, row_h }, "Identity & Hierarchy", &ed->sec_identity);
            y += row_h + gap;
            if (ed->sec_identity) {
                bool sub = false;
                bool fin = false;
                hud_rect_t rid = { x, y, cw, row_h };
                HudUiTextInput(ui, HudUiHashId("w_id"), rid, "Name ID", w->id, sizeof(w->id), &sub);
                if (sub) { need_resolve = true; need_commit = true; }
                tip(rid, ".hud keyword: widget <id>");
                y += row_h + gap;

                const char *type_names[HUD_W_COUNT];
                for (int t = 0; t < HUD_W_COUNT; ++t) type_names[t] = HudWidgetTypeToName((hud_widget_type_t)t);
                int cur_type = (int)w->type;
                hud_rect_t rtp = { x, y, cw, row_h };
                if (HudUiDropdown(ui, HudUiHashId("w_type"), rtp, "Widget Type", &cur_type, type_names, HUD_W_COUNT)) {
                    w->type = (hud_widget_type_t)cur_type;
                    w->cached_font = nullptr;
                    w->cached_font_px = 0;
                    need_commit = true;
                }
                tip(rtp, ".hud keyword: type");
                y += row_h + gap;

                // Parent dropdown excluding self and descendants; preserves screen pos unless Alt held
                const char *parent_items[HUD_MAX_WIDGETS + 1];
                int parent_indices[HUD_MAX_WIDGETS + 1];
                int parent_count = 0;
                int parent_sel = 0;
                parent_items[parent_count] = "(none)";
                parent_indices[parent_count] = -1;
                ++parent_count;
                for (int i = 0; i < ed->profile.num_widgets; ++i) {
                    if (i == sel_idx || IsDescendantOf(&ed->profile, i, sel_idx)) continue;
                    if (i == w->parent_index) parent_sel = parent_count;
                    parent_items[parent_count] = ed->profile.widgets[i].id;
                    parent_indices[parent_count] = i;
                    ++parent_count;
                }
                hud_rect_t rpar = { x, y, cw, row_h };
                if (HudUiDropdown(ui, HudUiHashId("w_parent"), rpar, "Parent",
                                  &parent_sel, parent_items, parent_count)) {
                    const int pidx = parent_indices[parent_sel];
                    const char *pid_str = (pidx < 0) ? "" : ed->profile.widgets[pidx].id;
                    HudEditor_SetWidgetParent(ed, sel_idx, pid_str, !ui->alt_down);
                }
                tip(rpar, ".hud keyword: parent (hold Alt to skip position preservation)");
                y += row_h + gap;

                hud_rect_t ren = { x, y, cw / 2, row_h };
                hud_rect_t rlk = { x + cw / 2, y, cw / 2, row_h };
                if (HudUiCheckbox(ui, HudUiHashId("w_en"), ren, "Enabled", &w->enabled)) {
                    ed->preview_vis_override[ed->primary_sel] = 0;
                    need_commit = true;
                }
                tip(ren, ".hud keyword: enabled");
                if (HudUiCheckbox(ui, HudUiHashId("w_lk"), rlk, "Locked", &w->locked)) need_commit = true;
                tip(rlk, ".hud keyword: locked");
                y += row_h + gap;

                hud_rect_t rsa = { x, y, cw / 2, row_h };
                hud_rect_t rpv = { x + cw / 2, y, cw / 2, row_h };
                bool sa_val = w->use_safe_area;
                if (HudUiCheckbox(ui, HudUiHashId("w_sa"), rsa, "Safe Area", &sa_val)) {
                    HudEditor_SetWidgetAnchorPivotSafeArea(ed, sel_idx, w->anchor_h, w->anchor_v,
                                                           w->pivot_h, w->pivot_v, sa_val, !ui->alt_down);
                }
                tip(rsa, ".hud keyword: safe_area (hold Alt to skip position preservation)");
                if (HudUiCheckbox(ui, HudUiHashId("w_pv"), rpv, "Inherit Vis", &w->inherit_vis)) need_commit = true;
                tip(rpv, ".hud keyword: parent_vis");
                y += row_h + gap;

                float zf = (float)w->z_order;
                hud_rect_t rz = { x, y, cw, row_h };
                if (HudUiDragFloat(ui, HudUiHashId("w_z"), rz, "Draw Order", &zf, 0.25f, -100.0f, 100.0f, "%.0f", nullptr, &fin)) {
                    w->z_order = (std::int16_t)std::lroundf(zf);
                    need_resolve = true;
                }
                if (fin) { need_resolve = true; need_commit = true; }
                tip(rz, ".hud keyword: z_order");
                y += row_h + gap;
            }

            // 2. Layout (Visual 3x3 Anchor/Pivot dot matrix + paired 2-col Pos/Size with unit conversion)
            HudUiSectionHeader(ui, HudUiHashId("sec_lay"), { x, y, cw, row_h }, "Layout & Geometry", &ed->sec_layout);
            y += row_h + gap;
            if (ed->sec_layout) {
                const int grid_w = (cw - 8) / 2;
                const int grid_h = (int)std::lroundf(62.0f * s);
                if (ed->ui_font) {
                    HudDrawText(&ed->host, x, y, HUD_ALIGN_LEFT_TOP, "Anchor (Parent)", ed->ui_font, kColTextDim, false);
                    HudDrawText(&ed->host, x + grid_w + 8, y, HUD_ALIGN_LEFT_TOP, "Pivot (Self)", ed->ui_font, kColTextDim, false);
                }
                y += (int)std::lroundf(16.0f * s);
                hud_anchor_h_t new_ah = w->anchor_h;
                hud_anchor_v_t new_av = w->anchor_v;
                hud_anchor_h_t new_ph = w->pivot_h;
                hud_anchor_v_t new_pv = w->pivot_v;
                bool anc_chg = false;
                const hud_rect_t ar = { x, y, grid_w, grid_h };
                const hud_rect_t pr = { x + grid_w + 8, y, grid_w, grid_h };
                DrawAnchorDotMatrix3x3(ed, "w_anc", ar, scroll_r, kColAnchorFill, &new_ah, &new_av, &anc_chg);
                DrawAnchorDotMatrix3x3(ed, "w_piv", pr, scroll_r, kColSelOutline, &new_ph, &new_pv, &anc_chg);
                tip(ar, ".hud keyword: anchor (hold Alt to skip position preservation)");
                tip(pr, ".hud keyword: pivot (hold Alt to skip position preservation)");
                if (anc_chg) {
                    HudEditor_SetWidgetAnchorPivotSafeArea(ed, sel_idx, new_ah, new_av, new_ph, new_pv,
                                                           w->use_safe_area, !ui->alt_down);
                }
                y += grid_h + gap;

                dim_convert_ctx_t conv_x = { ed, sel_idx, true };
                dim_convert_ctx_t conv_y = { ed, sel_idx, false };
                bool fin = false;
                const int half_w = (cw - 4) / 2;

                hud_rect_t rpx = { x, y, half_w, row_h };
                hud_rect_t rpy = { x + half_w + 4, y, cw - half_w - 4, row_h };
                HudUiDimField(ui, HudUiHashId("w_px"), rpx, "Pos X", &w->x, -16384.0f, 16384.0f,
                              nullptr, &fin, InspectorConvertDimUnitCb, &conv_x);
                if (fin) need_commit = true;
                tip(rpx, ".hud keyword: pos (X) — click unit to convert hu/%/px");

                HudUiDimField(ui, HudUiHashId("w_py"), rpy, "Pos Y", &w->y, -16384.0f, 16384.0f,
                              nullptr, &fin, InspectorConvertDimUnitCb, &conv_y);
                if (fin) need_commit = true;
                tip(rpy, ".hud keyword: pos (Y) — click unit to convert hu/%/px");
                y += row_h + gap;

                hud_rect_t rsw = { x, y, half_w, row_h };
                hud_rect_t rsh = { x + half_w + 4, y, cw - half_w - 4, row_h };
                HudUiDimField(ui, HudUiHashId("w_sw"), rsw, "Width", &w->w, 0.0f, 16384.0f,
                              nullptr, &fin, InspectorConvertDimUnitCb, &conv_x);
                if (fin) need_commit = true;
                tip(rsw, ".hud keyword: size (W) — click unit to convert hu/%/px");

                HudUiDimField(ui, HudUiHashId("w_sh"), rsh, "Height", &w->h, 0.0f, 16384.0f,
                              nullptr, &fin, InspectorConvertDimUnitCb, &conv_y);
                if (fin) need_commit = true;
                tip(rsh, ".hud keyword: size (H) — click unit to convert hu/%/px");
                y += row_h + gap;
            }

            // 3. Typography & Colors
            HudUiSectionHeader(ui, HudUiHashId("sec_typo"), { x, y, cw, row_h }, "Appearance & Colors", &ed->sec_typo);
            y += row_h + gap;
            if (ed->sec_typo) {
                bool sub = false;
                bool fin = false;
                bool drag = false;

                if (WidgetUsesText(w->type)) {
                    static const char *const kFontPresets[5] = {
                        "default", "Virtue", "con_fontSystem", "con_fontSystemMono", "Custom..."
                    };
                    int fp_sel = 4;
                    for (int i = 0; i < 4; ++i) {
                        if (StrIEq(w->style.font_family, kFontPresets[i])) { fp_sel = i; break; }
                    }
                    hud_rect_t rff = { x, y, cw, row_h };
                    if (HudUiDropdown(ui, HudUiHashId("w_ff_pre"), rff, "Font Family", &fp_sel, kFontPresets, 5)) {
                        if (fp_sel < 4) {
                            CopyStr(w->style.font_family, sizeof(w->style.font_family), kFontPresets[fp_sel]);
                            w->cached_font = nullptr;
                            w->cached_font_px = 0;
                            need_commit = true;
                        }
                    }
                    tip(rff, ".hud keyword: font");
                    y += row_h + gap;

                    if (fp_sel == 4) {
                        hud_rect_t rffc = { x, y, cw, row_h };
                        HudUiTextInput(ui, HudUiHashId("w_ffam"), rffc, "Custom Font", w->style.font_family, sizeof(w->style.font_family), &sub);
                        if (sub) { w->cached_font = nullptr; w->cached_font_px = 0; need_commit = true; }
                        tip(rffc, ".hud keyword: font");
                        y += row_h + gap;
                    }

                    float displayed_fs = (ed->font_drag_active && ed->font_drag_widget == sel_idx)
                                             ? ed->font_drag_size
                                             : w->style.font_size;
                    const int live_px = HudScaleFontPx(&ed->viewport, displayed_fs);
                    char fs_fmt[32];
                    std::snprintf(fs_fmt, sizeof(fs_fmt), "%%.1f hu · %dpx", live_px);
                    hud_rect_t rfs = { x, y, cw, row_h };
                    const float prev_fs = displayed_fs;
                    HudUiSliderFloat(ui, HudUiHashId("w_fsize"), rfs, "Font Size",
                                     &displayed_fs, 3.0f, 48.0f, 0.5f, fs_fmt, &drag, &fin);
                    tip(rfs, ".hud keyword: font_size (Ctrl+Click or double-click to type)");
                    if (drag) {
                        ed->font_drag_active = true;
                        ed->font_drag_widget = sel_idx;
                        ed->font_drag_size = displayed_fs;
                        if (std::fabs(displayed_fs - prev_fs) > 1e-3f) {
                            ed->font_debounce_at_ms = ui->time_ms;
                            ed->font_pending_apply = true;
                        }
                    }
                    if (fin) {
                        w->style.font_size = displayed_fs;
                        w->cached_font = nullptr;
                        w->cached_font_px = 0;
                        ed->font_drag_active = false;
                        ed->font_drag_widget = -1;
                        ed->font_pending_apply = false;
                        need_commit = true;
                    }
                    y += row_h + gap;

                    static const char *const kFStyles[4] = { "normal", "italic", "bold", "bold-italic" };
                    int fst = ClampI((int)w->style.font_style, 0, 3);
                    const int half_w = (cw - 4) / 2;
                    hud_rect_t rfst = { x, y, half_w, row_h };
                    if (HudUiDropdown(ui, HudUiHashId("w_fsty"), rfst, "Style", &fst, kFStyles, 4)) {
                        w->style.font_style = (std::uint8_t)fst;
                        w->cached_font = nullptr;
                        w->cached_font_px = 0;
                        need_commit = true;
                    }
                    tip(rfst, ".hud keyword: font_style");

                    static const char *const kAligns[3] = { "left", "center", "right" };
                    int ta = ClampI((int)w->style.text_align, 0, 2);
                    hud_rect_t rta = { x + half_w + 4, y, cw - half_w - 4, row_h };
                    if (HudUiDropdown(ui, HudUiHashId("w_ta"), rta, "Align", &ta, kAligns, 3)) {
                        w->style.text_align = (std::uint8_t)ta;
                        need_commit = true;
                    }
                    tip(rta, ".hud keyword: text_align");
                    y += row_h + gap;

                    if (w->type == HUD_W_HEALTH || w->type == HUD_W_ARMOR ||
                        w->type == HUD_W_EFFECTIVE_HEALTH || w->type == HUD_W_AMMO) {
                        static const char *const kValigns[3] = { "top", "middle", "bottom" };
                        int tv_ui = (w->style.text_valign == 1) ? 0 : ((w->style.text_valign == 2) ? 2 : 1);
                        hud_rect_t rtv = { x, y, cw, row_h };
                        if (HudUiDropdown(ui, HudUiHashId("w_tva"), rtv, "V-Align", &tv_ui, kValigns, 3)) {
                            w->style.text_valign = (tv_ui == 0) ? 1 : ((tv_ui == 2) ? 2 : 0);
                            need_commit = true;
                        }
                        tip(rtv, ".hud keyword: text_valign (vertical alignment of value)");
                        y += row_h + gap;
                    }

                    hud_rect_t rshd = { x, y, cw / 2, row_h };
                    hud_rect_t rtc  = { x + cw / 2, y, cw / 2, row_h };
                    if (HudUiCheckbox(ui, HudUiHashId("w_shd"), rshd, "Drop Shadow", &w->style.text_shadow)) need_commit = true;
                    tip(rshd, (w->type == HUD_W_CHAT)
                                  ? ".hud keyword: text_shadow (live in-game chat uses native renderer without shadow)"
                                  : ".hud keyword: text_shadow");
                    if (HudUiCheckbox(ui, HudUiHashId("w_tc"), rtc, "Team Color", &w->style.use_team_color)) need_commit = true;
                    tip(rtc, ".hud keyword: team_color");
                    y += row_h + gap;

                    chrome_dim_convert_ctx_t w_chrome_ctx = { ed, sel_idx };
                    if (w->style.text_shadow) {
                        hud_rect_t rso = { x, y, cw, row_h };
                        HudUiDimField(ui, HudUiHashId("w_shdo"), rso, "Shd Off", &w->style.shadow_offset, 0.0f, 16.0f,
                                      nullptr, &fin, ChromeDimConvertCb, &w_chrome_ctx);
                        if (fin) need_commit = true;
                        tip(rso, ".hud keyword: shadow_offset");
                        y += row_h + gap;

                        hud_rect_t rsc = { x, y, cw, row_h };
                        HudUiColorSwatch(ui, HudUiHashIdIdx("w_shdc", sel_idx), rsc, "Shd Col", w->style.shadow_color, &fin);
                        if (fin) need_commit = true;
                        tip(rsc, ".hud keyword: shadow_color");
                        y += row_h + gap;
                    }
                } else {
                    hud_rect_t rtc = { x, y, cw, row_h };
                    if (HudUiCheckbox(ui, HudUiHashId("w_tc"), rtc, "Use Team Color", &w->style.use_team_color)) need_commit = true;
                    tip(rtc, ".hud keyword: team_color");
                    y += row_h + gap;
                }

                int fg_rule_idx = 0;
                int bg_rule_idx = 0;
                EvalActiveRuleOverrides(w, &ed->telemetry, &fg_rule_idx, &bg_rule_idx);
                const bool has_bar_tex = WidgetUsesBar(w->type) && w->style.show_bar &&
                                         w->style.bar_mode != HUD_BAR_NONE && w->param_str[0] != '\0';
                const int hint_h = (int)std::lroundf(14.0f * s);

                hud_rect_t rfg = { x, y, cw, row_h };
                HudUiColorSwatch(ui, HudUiHashIdIdx("w_fg", sel_idx), rfg, "Foreground", w->style.fg_color, &fin);
                if (fin) need_commit = true;
                if (fg_rule_idx > 0) {
                    char fgtip[96];
                    std::snprintf(fgtip, sizeof(fgtip), ".hud keyword: fg (Overridden by Color Rule #%d)", fg_rule_idx);
                    tip(rfg, fgtip);
                } else {
                    tip(rfg, ".hud keyword: fg");
                }
                y += row_h + gap;
                if (fg_rule_idx > 0 && ed->ui_font) {
                    char fghint[72];
                    std::snprintf(fghint, sizeof(fghint), "Overridden by Color Rule #%d (see Color Rules)", fg_rule_idx);
                    HudDrawText(&ed->host, x + 2, y + hint_h / 2 - 2, HUD_ALIGN_LEFT_MIDDLE,
                                fghint, ed->ui_font, kColWarnBorder, false);
                    y += hint_h + 4;
                }

                const bool is_bar_widget = WidgetUsesBar(w->type);
                hud_rect_t racc = { x, y, cw, row_h };
                HudUiColorSwatch(ui, HudUiHashIdIdx("w_acc", sel_idx), racc,
                                 is_bar_widget ? "Overflow Bar" : "Accent", w->style.accent_color, &fin);
                if (fin) need_commit = true;
                tip(racc, is_bar_widget
                              ? ".hud keyword: accent (overflow bar fill color when value > max; 0% alpha hides)"
                              : ".hud keyword: accent");
                y += row_h + gap;

                hud_rect_t rbg = { x, y, cw, row_h };
                HudUiColorSwatch(ui, HudUiHashIdIdx("w_bg", sel_idx), rbg, "Background", w->style.bg_color, &fin);
                if (fin) need_commit = true;
                if (bg_rule_idx > 0) {
                    char bgtip[96];
                    std::snprintf(bgtip, sizeof(bgtip), ".hud keyword: bg (Overridden by Color Rule #%d)", bg_rule_idx);
                    tip(rbg, bgtip);
                } else {
                    tip(rbg, ".hud keyword: bg");
                }
                y += row_h + gap;
                if (bg_rule_idx > 0 && ed->ui_font) {
                    char bghint[72];
                    std::snprintf(bghint, sizeof(bghint), "Overridden by Color Rule #%d (see Color Rules)", bg_rule_idx);
                    HudDrawText(&ed->host, x + 2, y + hint_h / 2 - 2, HUD_ALIGN_LEFT_MIDDLE,
                                bghint, ed->ui_font, kColWarnBorder, false);
                    y += hint_h + 4;
                }

                hud_rect_t rbc = { x, y, cw, row_h };
                HudUiColorSwatch(ui, HudUiHashIdIdx("w_bc", sel_idx), rbc, "Border Color", w->style.border_color, &fin);
                if (fin) need_commit = true;
                tip(rbc, has_bar_tex
                             ? ".hud keyword: border_color (inactive while Bar Texture is set)"
                             : (w->style.border_width.value <= 0.0f
                                    ? ".hud keyword: border_color (set Border > 0 to show)"
                                    : ".hud keyword: border_color"));
                y += row_h + gap;
                if (has_bar_tex && ed->ui_font) {
                    HudDrawText(&ed->host, x + 2, y + hint_h / 2 - 2, HUD_ALIGN_LEFT_MIDDLE,
                                "Inactive with Bar Texture (clear Bar Texture to use)",
                                ed->ui_font, kColTextDim, false);
                    y += hint_h + 4;
                }

                chrome_dim_convert_ctx_t w_chrome_ctx2 = { ed, sel_idx };
                const int half_w = (cw - 4) / 2;
                hud_rect_t rbw = { x, y, half_w, row_h };
                hud_rect_t rcr = { x + half_w + 4, y, cw - half_w - 4, row_h };
                HudUiDimField(ui, HudUiHashId("w_bw"), rbw, "Border", &w->style.border_width, 0.0f, 32.0f,
                              nullptr, &fin, ChromeDimConvertCb, &w_chrome_ctx2);
                if (fin) need_commit = true;
                tip(rbw, ".hud keyword: border");
                HudUiDimField(ui, HudUiHashId("w_cr"), rcr, "Radius", &w->style.corner_radius, 0.0f, 32.0f,
                              nullptr, &fin, ChromeDimConvertCb, &w_chrome_ctx2);
                if (fin) need_commit = true;
                tip(rcr, ".hud keyword: corner_rad");
                y += row_h + gap;

                hud_rect_t rpx = { x, y, half_w, row_h };
                hud_rect_t rpy = { x + half_w + 4, y, cw - half_w - 4, row_h };
                HudUiDragFloat(ui, HudUiHashId("w_padx"), rpx, "Pad X", &w->style.padding_x, 0.25f, 0.0f, 64.0f, "%.1f", nullptr, &fin);
                if (fin) need_commit = true;
                tip(rpx, ".hud keyword: padding (X)");
                HudUiDragFloat(ui, HudUiHashId("w_pady"), rpy, "Pad Y", &w->style.padding_y, 0.25f, 0.0f, 64.0f, "%.1f", nullptr, &fin);
                if (fin) need_commit = true;
                tip(rpy, ".hud keyword: padding (Y)");
                y += row_h + gap;
            }

            // 4. Display Options (inapplicable controls hidden per widget type)
            HudUiSectionHeader(ui, HudUiHashId("sec_disp"), { x, y, cw, row_h }, "Elements & Layout", &ed->sec_display);
            y += row_h + gap;
            if (ed->sec_display) {
                bool fin = false;
                if (WidgetUsesBar(w->type)) {
                    static const char *const kBarModes[4] = { "none", "horizontal", "vertical", "segmented" };
                    int bm = ClampI((int)w->style.bar_mode, 0, 3);
                    hud_rect_t rbm = { x, y, cw, row_h };
                    if (HudUiDropdown(ui, HudUiHashId("w_bm"), rbm, "Bar Style", &bm, kBarModes, 4)) {
                        w->style.bar_mode = (std::uint8_t)bm;
                        need_commit = true;
                    }
                    tip(rbm, ".hud keyword: bar_mode");
                    y += row_h + gap;

                    if (w->style.bar_mode == HUD_BAR_SEGMENTED) {
                        float seg_f = (float)((w->style.bar_segments == 0) ? 10 : ClampI((int)w->style.bar_segments, 2, 50));
                        char seg_fmt[40];
                        float known_max = 0.0f;
                        if (w->type == HUD_W_HEALTH || w->type == HUD_W_ARMOR || w->type == HUD_W_CUSTOM_BAR) {
                            known_max = (w->param_float[0] > 0.0f) ? w->param_float[0] : 100.0f;
                        } else if (w->type == HUD_W_EFFECTIVE_HEALTH) {
                            known_max = (w->param_float[0] > 0.0f) ? w->param_float[0] : 200.0f;
                        } else if (w->type == HUD_W_SPEED) {
                            known_max = (w->param_float[0] > 0.0f) ? w->param_float[0] : 1000.0f;
                        } else if (w->type == HUD_W_DOWNLOAD) {
                            known_max = 100.0f;
                        }
                        if (known_max > 0.0f && seg_f >= 2.0f) {
                            const float per_seg = known_max / seg_f;
                            if (std::fabs(per_seg - std::roundf(per_seg)) < 0.01f) {
                                std::snprintf(seg_fmt, sizeof(seg_fmt), "%%.0f (%.0f/seg)", per_seg);
                            } else {
                                std::snprintf(seg_fmt, sizeof(seg_fmt), "%%.0f (%.1f/seg)", per_seg);
                            }
                        } else {
                            std::snprintf(seg_fmt, sizeof(seg_fmt), "%%.0f segs");
                        }
                        hud_rect_t rbs = { x, y, cw, row_h };
                        if (HudUiSliderFloat(ui, HudUiHashId("w_bseg"), rbs, "Segments",
                                             &seg_f, 2.0f, 50.0f, 1.0f, seg_fmt, nullptr, &fin)) {
                            w->style.bar_segments = (std::uint8_t)ClampI((int)std::lroundf(seg_f), 2, 50);
                        }
                        if (fin) {
                            w->style.bar_segments = (std::uint8_t)ClampI((int)std::lroundf(seg_f), 2, 50);
                            need_commit = true;
                        }
                        tip(rbs, ".hud keyword: bar_segments (fewer = larger segments; Ctrl+Click or double-click to type)");
                        y += row_h + gap;

                        hud_rect_t rbgap = { x, y, cw, row_h };
                        HudUiSliderFloat(ui, HudUiHashId("w_bsgap"), rbgap, "Seg Gap",
                                         &w->style.bar_segment_gap, 0.0f, 4.0f, 0.25f, "%.2f hu", nullptr, &fin);
                        if (fin) need_commit = true;
                        tip(rbgap, ".hud keyword: bar_segment_gap (gap between segments in hu; 0 = touching)");
                        y += row_h + gap;
                    }
                }

                if (WidgetUsesListLayout(w->type)) {
                    static const char *const kLayouts[2] = { "horizontal", "vertical" };
                    int ld = ClampI((int)w->style.layout_dir, 0, 1);
                    hud_rect_t rld = { x, y, cw, row_h };
                    if (HudUiDropdown(ui, HudUiHashId("w_ld"), rld, "Direction", &ld, kLayouts, 2)) {
                        w->style.layout_dir = (std::uint8_t)ld;
                        need_commit = true;
                    }
                    tip(rld, ".hud keyword: layout");
                    y += row_h + gap;

                    const int half_w = (cw - 4) / 2;
                    hud_rect_t ric = { x, y, half_w, row_h };
                    hud_rect_t rsp = { x + half_w + 4, y, cw - half_w - 4, row_h };
                    HudUiDragFloat(ui, HudUiHashId("w_icsz"), ric, "Icon Sz", &w->style.icon_size, 0.25f, 1.0f, 128.0f, "%.1f", nullptr, &fin);
                    if (fin) need_commit = true;
                    tip(ric, ".hud keyword: icon_size");
                    HudUiDragFloat(ui, HudUiHashId("w_sp"), rsp, "Spacing", &w->style.item_spacing, 0.25f, -32.0f, 128.0f, "%.1f", nullptr, &fin);
                    if (fin) need_commit = true;
                    tip(rsp, ".hud keyword: spacing");
                    y += row_h + gap;
                } else {
                    hud_rect_t ric = { x, y, cw, row_h };
                    HudUiDragFloat(ui, HudUiHashId("w_icsz"), ric, "Icon Size", &w->style.icon_size, 0.25f, 1.0f, 128.0f, "%.1f", nullptr, &fin);
                    if (fin) need_commit = true;
                    tip(ric, ".hud keyword: icon_size");
                    y += row_h + gap;
                }

                hud_rect_t rs1 = { x, y, cw / 2, row_h };
                hud_rect_t rs2 = { x + cw / 2, y, cw / 2, row_h };
                if (HudUiCheckbox(ui, HudUiHashId("w_sic"), rs1, "Show Icon", &w->style.show_icon)) need_commit = true;
                tip(rs1, ".hud keyword: show_icon");
                if (HudUiCheckbox(ui, HudUiHashId("w_sval"), rs2, "Show Value", &w->style.show_value)) need_commit = true;
                tip(rs2, ".hud keyword: show_value");
                y += row_h + gap;

                hud_rect_t rs3 = { x, y, cw / 2, row_h };
                hud_rect_t rs4 = { x + cw / 2, y, cw / 2, row_h };
                if (WidgetUsesBar(w->type)) {
                    if (HudUiCheckbox(ui, HudUiHashId("w_sbar"), rs3, "Show Bar", &w->style.show_bar)) need_commit = true;
                    tip(rs3, ".hud keyword: show_bar");
                }
                if (WidgetUsesText(w->type)) {
                    if (HudUiCheckbox(ui, HudUiHashId("w_slbl"), rs4, "Show Label", &w->style.show_label)) need_commit = true;
                    tip(rs4, ".hud keyword: show_label");
                }
                if (WidgetUsesBar(w->type) || WidgetUsesText(w->type)) {
                    y += row_h + gap;
                }

                if (WidgetSupportsNumericSprites(w->type)) {
                    hud_rect_t rns = { x, y, cw, row_h };
                    if (HudUiCheckbox(ui, HudUiHashId("w_nums"), rns, "Classic Sprite Digits", &w->style.numeric_sprites)) need_commit = true;
                    tip(rns, ".hud keyword: numeric_sprites");
                    y += row_h + gap;
                }
            }

            // 5. Widget-Specific Options
            HudUiSectionHeader(ui, HudUiHashId("sec_spec"), { x, y, cw, row_h }, "Widget Options", &ed->sec_specific);
            y += row_h + gap;
            if (ed->sec_specific) {
                DrawWidgetSpecificInspector(ed, w, x, y, cw, row_h, gap, scroll_r, &need_commit);
            }

            // 6. Semantic Color-Coded Visibility (vis) Chips + Legend
            HudUiSectionHeader(ui, HudUiHashId("sec_vis"), { x, y, cw, row_h }, "Visibility Rules (vis)", &ed->sec_vis);
            y += row_h + gap;
            if (ed->sec_vis) {
                if (ed->ui_font) {
                    HudDrawText(&ed->host, x + 2, y + (int)std::lroundf(7.0f * s), HUD_ALIGN_LEFT_MIDDLE,
                                "Click: Any (neutral) -> +Require (teal) -> !Forbid (red)",
                                ed->ui_font, kColTextDim, false);
                }
                y += (int)std::lroundf(16.0f * s);

                struct vis_def_t { const char *name; std::uint32_t bit; };
                struct vis_cat_t { const char *title; int count; vis_def_t items[5]; };
                static const vis_cat_t kVisCats[3] = {
                    { "Viewer (any)", 3, {
                        { "playing", HUD_VIS_PLAYING }, { "spectating", HUD_VIS_SPECTATING }, { "chasing", HUD_VIS_CHASING }
                    } },
                    { "Mode (any)", 5, {
                        { "team", HUD_VIS_TEAM_MODE }, { "ffa", HUD_VIS_FFA_MODE }, { "race", HUD_VIS_RACE_MODE },
                        { "instagib", HUD_VIS_INSTAGIB }, { "tutorial", HUD_VIS_TUTORIAL }
                    } },
                    { "State (all)", 4, {
                        { "warmup", HUD_VIS_WARMUP }, { "postmatch", HUD_VIS_POSTMATCH },
                        { "scoreboard", HUD_VIS_SCOREBOARD }, { "demo", HUD_VIS_DEMO }
                    } }
                };

                const int cat_lbl_h = (int)std::lroundf(15.0f * s);
                const int chip_w = (cw - 6) / 3;
                int chip_seq = 0;
                for (int c = 0; c < 3; ++c) {
                    if (ed->ui_font) {
                        HudDrawText(&ed->host, x + 2, y + cat_lbl_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                                    kVisCats[c].title, ed->ui_font, kColTextDim, false);
                    }
                    y += cat_lbl_h + 2;

                    const int n_items = kVisCats[c].count;
                    for (int k = 0; k < n_items; ++k) {
                        const int col = k % 3;
                        const int row = k / 3;
                        const hud_rect_t cr = { x + col * (chip_w + 3), y + row * (row_h + 2), chip_w, row_h };
                        const vis_def_t &vd = kVisCats[c].items[k];
                        std::uint32_t *pos_mask = (c == 0) ? &w->vis_viewer_any :
                                                  ((c == 1) ? &w->vis_gametype_any : &w->vis_state_all);
                        const bool is_pos = ((*pos_mask) & vd.bit) != 0u;
                        const bool is_neg = (w->vis_forbid & vd.bit) != 0u;
                        const std::uint32_t chip_id = HudUiHashIdIdx("w_vis", chip_seq++);

                        const bool hov = !HudUiHasOpenPopup(ui) && !ed->add_menu_open &&
                                         HudUiPointInRect(ui->mouse_x, ui->mouse_y, scroll_r) &&
                                         HudUiPointInRect(ui->mouse_x, ui->mouse_y, cr);
                        if (hov) {
                            ui->pointer_over_ui = true;
                            ui->hot_id = chip_id;
                            HudUiSetTooltip(ui, ".hud keyword: vis (+require / !forbid)");
                            if (ui->mouse_pressed) {
                                ui->active_id = chip_id;
                                ui->any_control_interacted = true;
                            }
                        }
                        if (ui->active_id == chip_id && ui->mouse_released) {
                            if (hov) {
                                if (!is_pos && !is_neg) {
                                    *pos_mask |= vd.bit;
                                } else if (is_pos) {
                                    *pos_mask &= ~vd.bit;
                                    w->vis_forbid |= vd.bit;
                                } else {
                                    w->vis_forbid &= ~vd.bit;
                                }
                                need_commit = true;
                            }
                            ui->active_id = 0;
                            ui->any_control_interacted = true;
                        }

                        const float bg_any[4]    = { hov ? 0.243f : 0.141f, hov ? 0.220f : 0.133f, hov ? 0.306f : 0.173f, 0.96f };
                        const float bg_pos[4]    = { hov ? 0.13f : 0.09f, hov ? 0.44f : 0.35f, hov ? 0.36f : 0.29f, 0.98f };
                        const float bg_neg[4]    = { hov ? 0.54f : 0.43f, hov ? 0.16f : 0.12f, hov ? 0.21f : 0.16f, 0.98f };
                        const float br_pos[4]    = { 0.38f, 0.90f, 0.68f, 1.0f };
                        const float br_neg[4]    = { 0.98f, 0.45f, 0.46f, 1.0f };
                        const float *cbg = is_neg ? bg_neg : (is_pos ? bg_pos : bg_any);
                        const float *cbr = is_neg ? br_neg : (is_pos ? br_pos : kColPanelBorder);

                        HudUiDrawChromeBox(&ed->host, cr, 3.0f * s, cbg, cbr);
                        char clbl[32];
                        std::snprintf(clbl, sizeof(clbl), "%s%s", is_neg ? "!" : (is_pos ? "+" : ""), vd.name);
                        if (ed->ui_font) {
                            const float *ctext = (is_pos || is_neg || hov) ? kColTextWhite : kColButtonText;
                            HudDrawText(&ed->host, cr.x + cr.w / 2, cr.y + cr.h / 2, HUD_ALIGN_CENTER_MIDDLE,
                                        clbl, ed->ui_font, ctext, false);
                        }
                    }
                    const int rows_in_cat = (n_items + 2) / 3;
                    y += rows_in_cat * (row_h + 2) + 2;
                }
                y += gap;
            }

            // 7. Color Rules (with reorder Up/Down, override_bg + bg_color, and active-match indicator)
            char rhdr[48];
            std::snprintf(rhdr, sizeof(rhdr), "Color Rules (%u/%d)", (unsigned)w->style.num_rules, HUD_MAX_RULES);
            HudUiSectionHeader(ui, HudUiHashId("sec_rules"), { x, y, cw, row_h }, rhdr, &ed->sec_rules);
            y += row_h + gap;
            if (ed->sec_rules) {
                static const char *const kStats[HUD_STAT_COUNT] = {
                    "none", "health", "armor", "ammo", "ammo_low", "pickup_item", "speed", "score", "effective_health"
                };
                static const char *const kOps[6] = { "<", "<=", ">", ">=", "==", "!=" };
                static const char *const kItemNames[8] = {
                    "red_armor", "yellow_armor", "green_armor", "mega_health",
                    "ultra_health", "quad", "warshell", "regen"
                };
                static const int kItemTags[8] = {
                    HUD_ITEM_ARMOR_RA, HUD_ITEM_ARMOR_YA, HUD_ITEM_ARMOR_GA, HUD_ITEM_HEALTH_MEGA,
                    HUD_ITEM_HEALTH_ULTRA, HUD_ITEM_POWERUP_QUAD, HUD_ITEM_POWERUP_SHELL, HUD_ITEM_POWERUP_REGEN
                };

                int remove_rule = -1;
                int swap_up = -1;
                int swap_dn = -1;
                for (int r = 0; r < (int)w->style.num_rules; ++r) {
                    hud_color_rule_t &rule = w->style.rules[r];
                    const bool matched_now = EvalSingleColorRuleMatch(rule, &ed->telemetry);

                    // Active match dot + condition row
                    const int dot_sz = ClampI((int)std::lroundf(6.0f * s), 4, 8);
                    const float dot_on[4]  = { 0.30f, 0.92f, 0.50f, 1.0f };
                    const float dot_off[4] = { 0.34f, 0.31f, 0.42f, 0.85f };
                    HudDrawRoundedRect(&ed->host, x + 1, y + (row_h - dot_sz) / 2, dot_sz, dot_sz,
                                       (float)dot_sz * 0.5f, matched_now ? dot_on : dot_off);

                    const int rx0 = x + dot_sz + 4;
                    const int rcw = cw - dot_sz - 4;
                    const int btn_sq = row_h - 2;
                    const int w_btns = btn_sq * 3 + 4;
                    const int w_cond = rcw - w_btns - 4;
                    const int w_stat = (int)((float)w_cond * 0.44f);
                    const int w_op   = (int)((float)w_cond * 0.24f);
                    const int w_thr  = w_cond - w_stat - w_op - 4;

                    int st = ClampI((int)rule.stat_id, 0, HUD_STAT_COUNT - 1);
                    int op = ClampI((int)rule.op, 0, 5);
                    if (HudUiDropdown(ui, HudUiHashIdIdx("rl_st", r), { rx0, y, w_stat, row_h }, "", &st, kStats, HUD_STAT_COUNT)) {
                        rule.stat_id = (hud_rule_stat_t)st;
                        need_commit = true;
                    }
                    if (HudUiDropdown(ui, HudUiHashIdIdx("rl_op", r), { rx0 + w_stat + 2, y, w_op, row_h }, "", &op, kOps, 6)) {
                        rule.op = (hud_rule_op_t)op;
                        need_commit = true;
                    }
                    if (rule.stat_id == HUD_STAT_PICKUP_ITEM) {
                        int it_sel = 0;
                        for (int k = 0; k < 8; ++k) {
                            if ((int)std::lroundf(rule.threshold) == kItemTags[k]) { it_sel = k; break; }
                        }
                        if (HudUiDropdown(ui, HudUiHashIdIdx("rl_it", r), { rx0 + w_stat + w_op + 4, y, w_thr, row_h },
                                          "", &it_sel, kItemNames, 8)) {
                            rule.threshold = (float)kItemTags[it_sel];
                            need_commit = true;
                        }
                    } else {
                        bool fin = false;
                        HudUiDragFloat(ui, HudUiHashIdIdx("rl_th", r), { rx0 + w_stat + w_op + 4, y, w_thr, row_h },
                                       "", &rule.threshold, 1.0f, -9999.0f, 9999.0f, "%.0f", nullptr, &fin);
                        if (fin) need_commit = true;
                    }

                    const int bx0 = rx0 + w_cond + 4;
                    if (HudUiIconButton(ui, HudUiHashIdIdx("rl_up", r), { bx0, y + 1, btn_sq, btn_sq },
                                        HUD_UI_ICON_UP, false, r > 0)) {
                        swap_up = r;
                    }
                    if (HudUiIconButton(ui, HudUiHashIdIdx("rl_dn", r), { bx0 + btn_sq + 2, y + 1, btn_sq, btn_sq },
                                        HUD_UI_ICON_DOWN, false, r + 1 < (int)w->style.num_rules)) {
                        swap_dn = r;
                    }
                    if (HudUiIconButton(ui, HudUiHashIdIdx("rl_del", r), { bx0 + (btn_sq + 2) * 2, y + 1, btn_sq, btn_sq },
                                        HUD_UI_ICON_TRASH, false, true)) {
                        remove_rule = r;
                    }
                    y += row_h + 2;

                    // Row 2: fg override + pulse
                    bool fin = false;
                    if (rule.stat_id == HUD_STAT_AMMO_LOW && ed->ui_font) {
                        const int hint_h = (int)std::lroundf(14.0f * s);
                        HudDrawText(&ed->host, rx0, y + hint_h / 2 - 1, HUD_ALIGN_LEFT_MIDDLE,
                                    "bool (0/1)", ed->ui_font, kColTextDim, false);
                        y += hint_h + 2;
                    }
                    if (HudUiCheckbox(ui, HudUiHashIdIdx("rl_ofg", r), { rx0, y, (int)(rcw * 0.28f), row_h }, "FG", &rule.override_fg)) need_commit = true;
                    HudUiColorSwatch(ui, HudUiHashIdIdx("rl_fgc", sel_idx * HUD_MAX_RULES + r),
                                     { rx0 + (int)(rcw * 0.28f), y, (int)(rcw * 0.44f), row_h }, "", rule.fg_color, &fin);
                    if (fin) { rule.override_fg = true; need_commit = true; }
                    if (HudUiCheckbox(ui, HudUiHashIdIdx("rl_pls", r), { rx0 + (int)(rcw * 0.74f), y, rcw - (int)(rcw * 0.74f), row_h }, "Pulse", &rule.pulse)) need_commit = true;
                    y += row_h + 2;

                    // Row 3: bg override + bg_color
                    if (HudUiCheckbox(ui, HudUiHashIdIdx("rl_obg", r), { rx0, y, (int)(rcw * 0.28f), row_h }, "BG", &rule.override_bg)) need_commit = true;
                    HudUiColorSwatch(ui, HudUiHashIdIdx("rl_bgc", sel_idx * HUD_MAX_RULES + r),
                                     { rx0 + (int)(rcw * 0.28f), y, rcw - (int)(rcw * 0.28f), row_h }, "", rule.bg_color, &fin);
                    if (fin) { rule.override_bg = true; need_commit = true; }
                    y += row_h + gap;
                }

                if (swap_up > 0 && swap_up < (int)w->style.num_rules) {
                    const hud_color_rule_t tmp = w->style.rules[swap_up];
                    w->style.rules[swap_up] = w->style.rules[swap_up - 1];
                    w->style.rules[swap_up - 1] = tmp;
                    need_commit = true;
                } else if (swap_dn >= 0 && swap_dn + 1 < (int)w->style.num_rules) {
                    const hud_color_rule_t tmp = w->style.rules[swap_dn];
                    w->style.rules[swap_dn] = w->style.rules[swap_dn + 1];
                    w->style.rules[swap_dn + 1] = tmp;
                    need_commit = true;
                } else if (remove_rule >= 0) {
                    for (int r = remove_rule; r + 1 < (int)w->style.num_rules; ++r) {
                        w->style.rules[r] = w->style.rules[r + 1];
                    }
                    --w->style.num_rules;
                    need_commit = true;
                }

                if (HudUiButton(ui, HudUiHashId("rl_add"), { x, y, cw, row_h }, "+ Add Color Rule",
                                false, w->style.num_rules < HUD_MAX_RULES)) {
                    hud_color_rule_t &nr = w->style.rules[w->style.num_rules++];
                    std::memset(&nr, 0, sizeof(nr));
                    nr.stat_id = HUD_STAT_HEALTH;
                    nr.op = RULE_LE;
                    nr.threshold = 25.0f;
                    nr.override_fg = true;
                    nr.fg_color[0] = 1.0f; nr.fg_color[1] = 0.25f; nr.fg_color[2] = 0.25f; nr.fg_color[3] = 1.0f;
                    nr.bg_color[3] = 0.8f;
                    need_commit = true;
                }
                y += row_h + gap;
            }
        } else if (ed->ui_font) {
            HudDrawText(&ed->host, x + 2, y + row_h / 2, HUD_ALIGN_LEFT_MIDDLE,
                        "Select a widget on canvas or in Outliner", ed->ui_font, kColTextDim, false);
            y += row_h + gap;
        }
    }

    ed->inspector_content_h[tab_idx] = (float)(y - start_y + pad);
    HudUiEndScrollArea(ui, scroll_r, &ed->inspector_scroll[tab_idx], ed->inspector_content_h[tab_idx]);

    if (need_resolve) {
        HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
    }
    if (need_commit) {
        HudEditor_PushUndoSnapshot(ed);
    }

    if (ed->pending_outliner_click_idx >= 0 && ed->pending_outliner_click_idx < ed->profile.num_widgets) {
        const int pidx = ed->pending_outliner_click_idx;
        if (ed->pending_outliner_shift) {
            ed->selected[pidx] = !ed->selected[pidx];
            if (ed->selected[pidx]) {
                if (ed->primary_sel != pidx) {
                    HudEditor_FlushColorPicker(ed);
                }
                ed->primary_sel = pidx;
            } else {
                ClampSelection(ed);
            }
        } else {
            SelectSingle(ed, pidx);
        }
    }
    ed->pending_outliner_click_idx = -1;
    ed->pending_outliner_shift = false;

    if (masked_for_add) {
        RestoreUiPointer(ui, saved_add_ptr);
    }
    DrawAddWidgetPopup(ed, add_r);
}

void DrawStatusBar(hud_editor_t *ed, const hud_rect_t &status_r)
{
    hud_ui_ctx_t *ui = &ed->ui;
    const float s = ui->ui_scale;
    HudDrawRect(&ed->host, status_r.x, status_r.y, status_r.w, status_r.h, kColStatusBg);
    HudDrawRect(&ed->host, status_r.x, status_r.y, status_r.w, 1, kColPanelBorder);
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, status_r)) {
        ui->pointer_over_ui = true;
    }

    const int pad = (int)std::lroundf(6.0f * s);
    const int btn_sz = status_r.h - 4;
    const hud_rect_t help_r = { status_r.x + status_r.w - pad - btn_sz, status_r.y + 2, btn_sz, btn_sz };
    if (HudUiIconButton(ui, HudUiHashId("sb_help"), help_r, HUD_UI_ICON_HELP, ed->help_modal_open, true)) {
        ed->help_modal_open = !ed->help_modal_open;
    }
    if (HudUiPointInRect(ui->mouse_x, ui->mouse_y, help_r)) {
        HudUiSetTooltip(ui, "Keyboard & Mouse Shortcuts (F1)");
    }

    if (ed->ui_font) {
        char left_info[192];
        char snap_str[24];
        char vis_str[24];
        const float snap_hu = ed->profile.editor_grid_size;
        const float vis_hu = ComputeVisualGridStepHu(snap_hu, ed->viewport.unit_px, ed->preview_scale);
        FormatGridHu(snap_hu, snap_str, sizeof(snap_str));
        FormatGridHu(vis_hu, vis_str, sizeof(vis_str));
        char grid_str[48];
        if (std::fabs(vis_hu - snap_hu) > 0.05f) {
            std::snprintf(grid_str, sizeof(grid_str), "%s (%s view)", snap_str, vis_str);
        } else {
            CopyStr(grid_str, sizeof(grid_str), snap_str);
        }
        const int zoom_pct = (int)std::lroundf(ed->canvas_zoom * 100.0f);
        std::snprintf(left_info, sizeof(left_info),
                      "%dx%d  |  1hu = %.1fpx  |  Grid: %s  |  Sel: %d  |  %s %d%%",
                      ed->last_vid_w, ed->last_vid_h,
                      (double)ed->viewport.unit_px,
                      grid_str,
                      CountSelected(ed),
                      ed->fit_mode ? "Fit" : "Zoom",
                      zoom_pct);
        HudDrawText(&ed->host, status_r.x + pad, status_r.y + status_r.h / 2,
                    HUD_ALIGN_LEFT_MIDDLE, left_info, ed->ui_font, kColTextWhite, false);

        if (status_r.w >= (int)std::lroundf(1060.0f * s)) {
            const char *hints = "Arrows: Nudge  |  Alt: Free/1px  |  Space+Drag / MMB: Pan  |  Wheel: Zoom  |  F2: Preview  |  F1: Help";
            HudDrawText(&ed->host, help_r.x - pad, status_r.y + status_r.h / 2,
                        HUD_ALIGN_RIGHT_MIDDLE, hints, ed->ui_font, kColTextDim, false);
        }
    }
}

void DrawDirtyConfirmModal(hud_editor_t *ed, unsigned int time_ms)
{
    if (!ed->dirty_confirm_open) return;
    hud_ui_ctx_t *ui = &ed->ui;
    ui->pointer_over_ui = true;

    HudDrawRect(&ed->host, 0, 0, ed->last_vid_w, ed->last_vid_h, kColModalShade);

    const float s = ui->ui_scale;
    const int mw = (int)std::lroundf(390.0f * s);
    const int mh = (int)std::lroundf(138.0f * s);
    const int mx = (ed->last_vid_w - mw) / 2;
    const int my = (ed->last_vid_h - mh) / 2;
    const int pad = (int)std::lroundf(12.0f * s);
    const int row_h = (int)std::lroundf(26.0f * s);

    HudUiDrawChromeBox(&ed->host, { mx, my, mw, mh }, 4.0f * s, kColPanelBg, kColWarnBorder);

    int y = my + pad;
    if (ed->ui_font_bold) {
        HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP, "Unsaved Changes", ed->ui_font_bold, kColWarnBorder, false);
    }
    y += (int)std::lroundf(24.0f * s);

    if (ed->ui_font) {
        char msg[160];
        const char *name = ed->current_file_base[0] ? ed->current_file_base : "template";
        std::snprintf(msg, sizeof(msg), "Save changes to '%s' before continuing?", name);
        HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP, msg, ed->ui_font, kColTextWhite, false);
    }
    y = my + mh - pad - row_h;

    const int bw_save = (int)std::lroundf(126.0f * s);
    const int bw_sm   = (int)std::lroundf(82.0f * s);
    const char *save_lbl = (ed->dirty_action == DIRTY_ACT_CLOSE) ? "Save & Close" : "Save & Continue";

    const bool enter_confirm = HasEditorKeyInFrame(ui, HUD_ED_KEY_ENTER);
    if (HudUiButton(ui, HudUiHashId("dc_save"), { mx + pad, y, bw_save, row_h }, save_lbl, true, true) || enter_confirm) {
        char check_fn[80];
        if (ed->loaded_as_template || !HudValidateSaveName(ed->current_file_base, check_fn, sizeof(check_fn))) {
            ed->dirty_confirm_open = false;
            OpenSaveAsModal(ed);
        } else {
            char err[128] = { 0 };
            if (HudEditor_Save(ed, err, sizeof(err))) {
                ed->dirty_confirm_open = false;
                ExecutePendingDirtyAction(ed);
            } else {
                SetToast(ed, err[0] ? err : "Save failed", true, time_ms);
            }
        }
    }
    if (HudUiButton(ui, HudUiHashId("dc_discard"), { mx + mw - pad - bw_sm * 2 - 6, y, bw_sm, row_h }, "Discard", false, true)) {
        ed->dirty_confirm_open = false;
        ExecutePendingDirtyAction(ed);
    }
    if (HudUiButton(ui, HudUiHashId("dc_cancel"), { mx + mw - pad - bw_sm, y, bw_sm, row_h }, "Cancel", false, true)) {
        ed->dirty_confirm_open = false;
        ed->dirty_action = DIRTY_ACT_NONE;
        ed->dirty_pending_profile[0] = '\0';
    }
}

void DrawSaveAsModal(hud_editor_t *ed, unsigned int time_ms)
{
    if (!ed->save_as_open) return;
    hud_ui_ctx_t *ui = &ed->ui;
    ui->pointer_over_ui = true;

    HudDrawRect(&ed->host, 0, 0, ed->last_vid_w, ed->last_vid_h, kColModalShade);

    const float s = ui->ui_scale;
    const int mw = (int)std::lroundf(380.0f * s);
    const int mh = (int)std::lroundf(184.0f * s);
    const int mx = (ed->last_vid_w - mw) / 2;
    const int my = (ed->last_vid_h - mh) / 2;
    const int pad = (int)std::lroundf(12.0f * s);
    const int row_h = (int)std::lroundf(26.0f * s);

    HudUiDrawChromeBox(&ed->host, { mx, my, mw, mh }, 4.0f * s, kColPanelBg, kColChromeFocus);

    int y = my + pad;
    if (ed->ui_font_bold) {
        HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP, "Save HUD Profile As", ed->ui_font_bold, kColTextWhite, false);
    }
    y += (int)std::lroundf(24.0f * s);

    const std::uint32_t input_id = HudUiHashId("modal_saveas_in");
    bool committed = false;
    bool enter_pressed = false;
    if (HudUiTextInput(ui, input_id, { mx + pad, y, mw - pad * 2, row_h },
                       "Name", ed->save_as_buf, sizeof(ed->save_as_buf), &committed, &enter_pressed)) {
        ed->save_as_err[0] = '\0';
    }
    (void)committed; // Blur never submits modal
    y += row_h + (int)std::lroundf(6.0f * s);

    const char *equip_lbl = ed->is_spec_slot ? "Equip as Spectator HUD" : "Equip as Player HUD";
    HudUiCheckbox(ui, HudUiHashId("modal_saveas_equip"), { mx + pad, y, mw - pad * 2, row_h },
                  equip_lbl, &ed->save_as_equip);
    y += row_h + (int)std::lroundf(4.0f * s);

    const char *live_name = (ui->focus_text_id == input_id) ? ui->edit_buf : ed->save_as_buf;
    char valid_fn[80] = { 0 };
    char live_err[128] = { 0 };
    auto captureErr = [](const char *m, void *u) {
        CopyStr(static_cast<char *>(u), 128, m);
    };
    const bool valid = HudValidateSaveName(live_name, valid_fn, sizeof(valid_fn), captureErr, live_err);
    if (ed->ui_font) {
        char status_line[160];
        const float *status_col = kColOkText;
        if (!valid) {
            std::snprintf(status_line, sizeof(status_line), "%s", live_err[0] ? live_err : "Invalid HUD name");
            status_col = kColErrorText;
        } else if (ed->save_as_err[0] != '\0') {
            std::snprintf(status_line, sizeof(status_line), "%s", ed->save_as_err);
            status_col = kColErrorText;
        } else {
            std::snprintf(status_line, sizeof(status_line), "Will save to: huds/%s", valid_fn);
        }
        HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP, status_line,
                    ed->ui_font, status_col, false);
    }
    y = my + mh - pad - row_h;

    const int bw = (int)std::lroundf(96.0f * s);
    const bool btn_save = HudUiButton(ui, HudUiHashId("modal_ok"),
                                      { mx + mw - pad - bw * 2 - 8, y, bw, row_h },
                                      "Save", true, valid);
    const bool do_cancel = HudUiButton(ui, HudUiHashId("modal_cancel"),
                                       { mx + mw - pad - bw, y, bw, row_h },
                                       "Cancel", false, true);

    if ((enter_pressed || btn_save) && valid) {
        char name_copy[64];
        CopyStr(name_copy, sizeof(name_copy), ed->save_as_buf);
        char err[128] = { 0 };
        if (HudEditor_SaveAs(ed, name_copy, err, sizeof(err), ed->save_as_equip)) {
            char msg[128];
            std::snprintf(msg, sizeof(msg), "Saved huds/%s.hud", ed->current_file_base);
            SetToast(ed, msg, false, time_ms);
            ed->save_as_open = false;
            ExecutePendingDirtyAction(ed);
        } else {
            CopyStr(ed->save_as_err, sizeof(ed->save_as_err), err);
            SetToast(ed, err[0] ? err : "Save As failed", true, time_ms);
        }
    } else if (do_cancel) {
        ed->save_as_open = false;
        ed->dirty_action = DIRTY_ACT_NONE;
        ed->dirty_pending_profile[0] = '\0';
    }
}

void DrawHelpModal(hud_editor_t *ed)
{
    if (!ed->help_modal_open) return;
    hud_ui_ctx_t *ui = &ed->ui;
    ui->pointer_over_ui = true;

    HudDrawRect(&ed->host, 0, 0, ed->last_vid_w, ed->last_vid_h, kColModalShade);

    const float s = ui->ui_scale;
    const int mw = (int)std::lroundf(500.0f * s);
    const int mh = (int)std::lroundf(378.0f * s);
    const int mx = (ed->last_vid_w - mw) / 2;
    const int my = (ed->last_vid_h - mh) / 2;
    const int pad = (int)std::lroundf(14.0f * s);
    const int line_h = (int)std::lroundf(20.0f * s);
    const int col1_w = (int)std::lroundf(188.0f * s);

    HudUiDrawChromeBox(&ed->host, { mx, my, mw, mh }, 4.0f * s, kColPanelBg, kColChromeFocus);

    int y = my + pad;
    if (ed->ui_font_bold) {
        HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP, "HUD Editor Shortcuts", ed->ui_font_bold, kColTextWhite, false);
    }
    y += (int)std::lroundf(26.0f * s);

    struct help_row_t { const char *key; const char *desc; };
    static const help_row_t kHelpRows[15] = {
        { "Left-Drag / Shift+Click", "Marquee select / toggle multi-select" },
        { "Arrows / Shift+Arrows",   "Nudge 1 hu / 4 hu (Alt+Arrows: 1 px)" },
        { "Shift+Drag / Alt+Drag",   "Axis-lock / disable grid & edge snap" },
        { "Alt + Anchor / Pivot",    "Change without preserving position" },
        { "[ / ]",                   "Halve / double snap grid (pow2 hu)" },
        { "Mouse Wheel (canvas)",    "Zoom 50% - 400% at cursor" },
        { "Space+Drag / MMB",        "Pan canvas viewport" },
        { "Double-Click (slider)",   "Inline numeric edit" },
        { "RMB (during drag)",       "Cancel active drag / marquee" },
        { "Tab / Ctrl+0",            "Cycle widgets / Reset zoom & pan" },
        { "Ctrl+D / Del",            "Duplicate / Delete selected widget(s)" },
        { "Ctrl+Z / Ctrl+Y",         "Undo / Redo (Ctrl+Shift+Z also redoes)" },
        { "Ctrl+S",                  "Save profile" },
        { "F2 / F1 / F12",           "Preview / Help / Screenshot bind" },
        { "Esc",                     "Cancel popup / Close editor" }
    };
    if (ed->ui_font) {
        for (int i = 0; i < 15; ++i) {
            HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP, kHelpRows[i].key, ed->ui_font, kColButtonText, false);
            HudDrawText(&ed->host, mx + pad + col1_w, y, HUD_ALIGN_LEFT_TOP, kHelpRows[i].desc, ed->ui_font, kColTextWhite, false);
            y += line_h;
        }
    }

    const int bw = (int)std::lroundf(88.0f * s);
    const int bh = (int)std::lroundf(26.0f * s);
    if (HudUiButton(ui, HudUiHashId("help_close"), { mx + mw - pad - bw, my + mh - pad - bh, bw, bh }, "Close", true, true) ||
        HasEditorKeyInFrame(ui, HUD_ED_KEY_ENTER) || HasEditorKeyInFrame(ui, HUD_ED_KEY_SPACE)) {
        ed->help_modal_open = false;
    }
}

void DrawLegacyImportModal(hud_editor_t *ed, unsigned int time_ms)
{
    if (!ed->legacy_import_modal_open) return;
    hud_ui_ctx_t *ui = &ed->ui;
    ui->pointer_over_ui = true;

    HudDrawRect(&ed->host, 0, 0, ed->last_vid_w, ed->last_vid_h, kColModalShade);

    const float s = ui->ui_scale;
    const int mw = (int)std::lroundf(440.0f * s);
    const int mh = (int)std::lroundf(152.0f * s);
    const int mx = (ed->last_vid_w - mw) / 2;
    const int my = (ed->last_vid_h - mh) / 2;
    const int pad = (int)std::lroundf(14.0f * s);
    const int row_h = (int)std::lroundf(26.0f * s);

    HudUiDrawChromeBox(&ed->host, { mx, my, mw, mh }, 4.0f * s, kColPanelBg, kColChromeFocus);

    int y = my + pad;
    if (ed->ui_font_bold) {
        HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP, "Legacy HUD Detected", ed->ui_font_bold, kColTextWhite, false);
    }
    y += (int)std::lroundf(26.0f * s);

    if (ed->ui_font) {
        char msg1[160];
        const char *name = ed->legacy_source_name[0] ? ed->legacy_source_name : "legacy";
        std::snprintf(msg1, sizeof(msg1), "'%s.hud' uses the legacy script format.", name);
        HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP, msg1, ed->ui_font, kColTextWhite, false);
        y += (int)std::lroundf(18.0f * s);
        HudDrawText(&ed->host, mx + pad, y, HUD_ALIGN_LEFT_TOP,
                    "Convert it to the new HUD format for visual editing?", ed->ui_font, kColTextDim, false);
    }

    y = my + mh - pad - row_h;
    const int bw_conv = (int)std::lroundf(158.0f * s);
    const int bw_def  = (int)std::lroundf(156.0f * s);
    const bool enter_confirm = HasEditorKeyInFrame(ui, HUD_ED_KEY_ENTER);
    if (HudUiButton(ui, HudUiHashId("leg_conv"), { mx + pad, y, bw_conv, row_h }, "Convert Legacy HUD", true, true) ||
        enter_confirm) {
        ed->legacy_import_modal_open = false;
        char summary[256] = { 0 };
        const bool ok = HudEditor_ConvertCurrentLegacy(ed, summary, sizeof(summary));
        SetToast(ed, summary[0] ? summary : (ok ? "Converted legacy HUD" : "Legacy conversion failed"), !ok, time_ms);
    }
    if (HudUiButton(ui, HudUiHashId("leg_def"), { mx + mw - pad - bw_def, y, bw_def, row_h }, "Use Default Template", false, true)) {
        ed->legacy_import_modal_open = false;
    }
}

void DrawToast(hud_editor_t *ed, unsigned int time_ms)
{
    if (ed->toast_msg[0] == '\0' || time_ms > ed->toast_until_ms || !ed->ui_font) {
        return;
    }
    const float s = ed->ui.ui_scale;
    const int pad = (int)std::lroundf(14.0f * s);
    const int min_w = (int)std::lroundf(280.0f * s);
    const int max_w = (ed->last_vid_w > 48) ? (ed->last_vid_w - 24) : ed->last_vid_w;
    const std::size_t msg_len = std::strlen(ed->toast_msg);
    int text_w = 0;
    if (ed->host.StrWidth) {
        text_w = (int)ed->host.StrWidth(ed->toast_msg, ed->ui_font, msg_len, 0);
    } else {
        const int fh = (ed->ui.font_h > 0) ? ed->ui.font_h : (int)std::lroundf(14.0f * s);
        text_w = (int)std::lroundf((float)msg_len * (float)fh * 0.55f);
    }
    const int tw = (std::min)(max_w, (std::max)(min_w, text_w + pad * 2));
    const int th = (int)std::lroundf(28.0f * s);
    const int tx = (ed->last_vid_w - tw) / 2;
    const int ty = ed->last_vid_h - th - (int)std::lroundf(34.0f * s);
    HudUiDrawChromeBox(&ed->host, { tx, ty, tw, th }, 3.0f * s, kColToastBg,
                       ed->toast_is_error ? kColErrorText : kColChromeFocus);
    const float *col = ed->toast_is_error ? kColErrorText : kColTextWhite;
    if (ed->host.DrawClampString && text_w + pad > tw && tw > pad) {
        const int fh = (ed->ui.font_h > 0) ? ed->ui.font_h : (int)std::lroundf(14.0f * s);
        const int inner_x = tx + pad / 2;
        const int inner_w = tw - pad;
        const int draw_y = ty + (th - fh) / 2;
        float c[4] = { col[0], col[1], col[2], col[3] };
        ed->host.DrawClampString(inner_x, draw_y, ed->toast_msg,
                                 inner_x, ty + 1, inner_x + inner_w, ty + th - 1,
                                 ed->ui_font, c, 0);
    } else {
        HudDrawText(&ed->host, tx + tw / 2, ty + th / 2, HUD_ALIGN_CENTER_MIDDLE,
                    ed->toast_msg, ed->ui_font, col, false);
    }
}

} // namespace

// ============================================================================
// Public C-Style Editor API
// ============================================================================

hud_editor_t *HudEditor_Create(const hud_host_t *host,
                               const char *initial_hud_name,
                               bool in_live_match,
                               hud_editor_on_save_fn on_save,
                               void *on_save_user,
                               bool is_spec_slot)
{
    if (!host) {
        return nullptr;
    }

    hud_editor_t *ed = new hud_editor_t();
    std::memset(ed, 0, sizeof(*ed));
    ed->host = *host;
    ed->preview_host = *host;
    ed->preview_host.user = ed;
    ed->on_save = on_save;
    ed->on_save_user = on_save_user;
    ed->is_spec_slot = is_spec_slot;
    ed->in_live_match = in_live_match;
    ed->last_vid_w = 1280;
    ed->last_vid_h = 720;
    ed->fit_mode = true;
    ed->canvas_zoom = 1.0f;
    ed->preview_scale = 1.0f;
    ed->last_preview_scale = 1.0f;
    ed->primary_sel = -1;
    ed->hovered_widget = -1;
    ed->outliner_scroll_to_idx = -1;
    ClearPreviewVisOverrides(ed);
    ed->pending_outliner_click_idx = -1;
    ed->pending_outliner_shift = false;
    ed->panel_dock_right = true;
    ed->panel_collapsed = false;
    ed->show_grid = true;
    ed->show_safe_area = true;
    ed->show_hidden_widgets = false;
    ed->sec_identity = true;
    ed->sec_layout = true;
    ed->sec_typo = true;
    ed->sec_display = false;
    ed->sec_specific = true;
    ed->sec_vis = false;
    ed->sec_rules = false;
    ed->theme_font_idx = 0;
    ed->theme_font_style = 2;
    ed->theme_shadow_offset = HudDimHu(0.6f);
    ed->theme_shadow_color[0] = 0.0f; ed->theme_shadow_color[1] = 0.0f; ed->theme_shadow_color[2] = 0.0f; ed->theme_shadow_color[3] = 0.85f;
    ed->theme_bg_color[0] = 0.0f; ed->theme_bg_color[1] = 0.0f; ed->theme_bg_color[2] = 0.0f; ed->theme_bg_color[3] = 0.50f;
    ed->theme_border_color[0] = 0.45f; ed->theme_border_color[1] = 0.55f; ed->theme_border_color[2] = 0.75f; ed->theme_border_color[3] = 0.85f;
    ed->theme_border_w = HudDimPx(1.0f);
    ed->theme_corner_r = HudDimHu(2.0f);
    ed->font_drag_widget = -1;
    ed->save_as_equip = true;
    ed->mock_preset = HUD_MOCK_CA;

    HudUiInit(&ed->ui, &ed->host);

    const char *base = (initial_hud_name && initial_hud_name[0] != '\0')
                           ? initial_hud_name
                           : (is_spec_slot ? "spec" : "default");

    const hud_load_result_t load_res = LoadProfileFromHost(ed, base);
    if (load_res == HUD_LOAD_OK) {
        CopyStr(ed->current_file_base, sizeof(ed->current_file_base), base);
        ed->loaded_as_template = false;
        ed->loaded_not_found = false;
        ed->legacy_source_name[0] = '\0';
        ed->legacy_import_modal_open = false;
    } else {
        HudProfileResetDefault(&ed->profile);
        HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
        ed->loaded_as_template = true;
        ed->loaded_not_found = (load_res == HUD_LOAD_NOT_FOUND);
        ed->current_file_base[0] = '\0';
        if (load_res == HUD_LOAD_LEGACY) {
            CopyStr(ed->legacy_source_name, sizeof(ed->legacy_source_name), base);
            ed->legacy_import_modal_open = true;
        } else {
            ed->legacy_source_name[0] = '\0';
            ed->legacy_import_modal_open = false;
        }
    }

    InitUndoBaseline(ed);
    HudTelemetryMakeMock(&ed->telemetry, ed->mock_preset, 12345u);
    RefreshProfileList(ed);
    UpdatePreviewTransform(ed);
    EnsureValidViewport(ed);
    return ed;
}

void HudEditor_Destroy(hud_editor_t *ed)
{
    if (!ed) {
        return;
    }
    if (s_preview_ed == ed) {
        s_preview_ed = nullptr;
    }
    HudInvalidateShaderCache();
    HudInvalidateFontCache(&ed->profile);
    HudResetScissorStack();
    delete ed;
}

void HudEditor_MouseMove(hud_editor_t *ed, int x, int y)
{
    if (!ed) return;
    ed->ui.mouse_x = x;
    ed->ui.mouse_y = y;
}

bool HudEditor_KeyEvent(hud_editor_t *ed, int key, bool down)
{
    if (!ed) return false;

    // Track modifier keys
    if (key == HUD_ED_KEY_LSHIFT || key == HUD_ED_KEY_RSHIFT) {
        ed->ui.shift_down = down;
        return !ed->close_requested;
    }
    if (key == HUD_ED_KEY_LCTRL || key == HUD_ED_KEY_RCTRL) {
        ed->ui.ctrl_down = down;
        return !ed->close_requested;
    }
    if (key == HUD_ED_KEY_LALT || key == HUD_ED_KEY_RALT) {
        ed->ui.alt_down = down;
        return !ed->close_requested;
    }

    // Mouse buttons & wheel
    if (key == HUD_ED_KEY_MOUSE1DBLCLK) {
        if (down) {
            ed->ui.mouse_dblclick = true;
        }
        return !ed->close_requested;
    }
    if (key == HUD_ED_KEY_MOUSE1) {
        if (down) {
            if (!ed->ui.mouse_down) ed->ui.mouse_pressed = true;
            ed->ui.mouse_down = true;
        } else {
            if (ed->ui.mouse_down) ed->ui.mouse_released = true;
            ed->ui.mouse_down = false;
        }
        return !ed->close_requested;
    }
    if (key == HUD_ED_KEY_MOUSE2) {
        if (down) {
            ed->ui.rmouse_pressed = true;
            ed->ui.rmouse_down = true;
            if (ed->drag_mode != DRAG_NONE) {
                ed->profile = ed->history[ed->history_head];
                HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
                HudInvalidateFontCache(&ed->profile);
                ed->drag_mode = DRAG_NONE;
                ed->drag_dirty = false;
            }
            ed->marquee_active = false;
        } else {
            ed->ui.rmouse_down = false;
        }
        return !ed->close_requested;
    }
    if (key == HUD_ED_KEY_MOUSE3) {
        if (down) {
            if (!ed->mmouse_down) ed->mmouse_pressed = true;
            ed->mmouse_down = true;
        } else {
            ed->mmouse_down = false;
        }
        return !ed->close_requested;
    }
    if (key == HUD_ED_KEY_MWHEELUP && down) {
        ed->ui.wheel_delta += 1;
        return !ed->close_requested;
    }
    if (key == HUD_ED_KEY_MWHEELDOWN && down) {
        ed->ui.wheel_delta -= 1;
        return !ed->close_requested;
    }

    // Space pan key (MUST ignore when text focus, popup, or any modal is open)
    if (key == HUD_ED_KEY_SPACE) {
        if (!down) {
            ed->space_down = false;
            return !ed->close_requested;
        }
        if (ed->help_modal_open) {
            ed->help_modal_open = false;
            return !ed->close_requested;
        }
        if (!HudUiHasTextFocus(&ed->ui) && !HudUiHasOpenPopup(&ed->ui) && !ed->add_menu_open &&
            !ed->save_as_open && !ed->dirty_confirm_open && !ed->help_modal_open &&
            !ed->legacy_import_modal_open) {
            ed->space_down = true;
            return !ed->close_requested;
        }
        HudUiPushKeyEvent(&ed->ui, key, ed->ui.ctrl_down, ed->ui.shift_down);
        return !ed->close_requested;
    }

    if (!down) {
        return !ed->close_requested;
    }

    if (!ed->ui.color_picker.open &&
        ed->ui.color_picker.finished_this_frame &&
        ed->ui.color_picker.finished_id != 0) {
        HudEditor_FlushColorPicker(ed);
    }

    const int norm_key = NormalizeEditorKeypadKey(key);

    // Exact SPEC §5.2.2 Escape handling chain
    if (key == HUD_ED_KEY_ESCAPE) {
        if (ed->ui.color_picker.open) {
            if (HudUiHasTextFocus(&ed->ui)) {
                HudUiPushKeyEvent(&ed->ui, HUD_ED_KEY_ESCAPE, ed->ui.ctrl_down, ed->ui.shift_down);
                return true;
            }
            hud_ui_color_popup_t &cp = ed->ui.color_picker;
            for (int i = 0; i < 4; ++i) {
                cp.rgba[i] = cp.initial_rgba[i];
                if (cp.target_rgba) {
                    cp.target_rgba[i] = cp.initial_rgba[i];
                }
            }
            HudRgbToHsv(cp.rgba[0], cp.rgba[1], cp.rgba[2], &cp.hue, &cp.sat, &cp.val);
            cp.alpha = cp.rgba[3];
            std::snprintf(cp.hex_buf, sizeof(cp.hex_buf), "#%02X%02X%02X%02X",
                          ClampI((int)std::lroundf(ClampF(cp.rgba[0], 0.0f, 1.0f) * 255.0f), 0, 255),
                          ClampI((int)std::lroundf(ClampF(cp.rgba[1], 0.0f, 1.0f) * 255.0f), 0, 255),
                          ClampI((int)std::lroundf(ClampF(cp.rgba[2], 0.0f, 1.0f) * 255.0f), 0, 255),
                          ClampI((int)std::lroundf(ClampF(cp.rgba[3], 0.0f, 1.0f) * 255.0f), 0, 255));
            cp.changed_this_frame = true;
            cp.finished_this_frame = false;
            cp.finished_id = 0;
            cp.target_rgba = nullptr;
            cp.dragging_sv = false;
            cp.dragging_hue = false;
            cp.dragging_alpha = false;
            cp.open = false;
            return true;
        }
        if (ed->ui.dropdown.open) {
            HudUiClosePopups(&ed->ui);
            return true;
        }
        if (ed->add_menu_open) {
            ed->add_menu_open = false;
            return true;
        }
        if (HudUiHasTextFocus(&ed->ui)) {
            HudUiPushKeyEvent(&ed->ui, HUD_ED_KEY_ESCAPE, ed->ui.ctrl_down, ed->ui.shift_down);
            return true;
        }
        if (ed->help_modal_open) {
            ed->help_modal_open = false;
            return true;
        }
        if (ed->legacy_import_modal_open) {
            ed->legacy_import_modal_open = false;
            return true;
        }
        if (ed->dirty_confirm_open) {
            ed->dirty_confirm_open = false;
            ed->dirty_action = DIRTY_ACT_NONE;
            ed->dirty_pending_profile[0] = '\0';
            return true;
        }
        if (ed->save_as_open) {
            ed->save_as_open = false;
            ed->dirty_action = DIRTY_ACT_NONE;
            ed->dirty_pending_profile[0] = '\0';
            return true;
        }
        if (ed->drag_mode != DRAG_NONE || ed->marquee_active || ed->pan_active) {
            if (ed->drag_mode != DRAG_NONE) {
                ed->profile = ed->history[ed->history_head];
                HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
                HudInvalidateFontCache(&ed->profile);
                ed->drag_mode = DRAG_NONE;
                ed->drag_dirty = false;
            }
            ed->marquee_active = false;
            ed->pan_active = false;
            return true;
        }
        if (ed->dirty) {
            ed->dirty_confirm_open = true;
            ed->dirty_action = DIRTY_ACT_CLOSE;
            return true;
        }
        ed->close_requested = true;
        return false;
    }

    // Forward editing keys when a text input is focused
    if (HudUiHasTextFocus(&ed->ui)) {
        HudUiPushKeyEvent(&ed->ui, key, ed->ui.ctrl_down, ed->ui.shift_down);
        return !ed->close_requested;
    }

    // Forward dropdown keyboard navigation & commit without firing canvas shortcuts
    if (ed->ui.dropdown.open) {
        if (norm_key == HUD_ED_KEY_UPARROW || norm_key == HUD_ED_KEY_DOWNARROW ||
            norm_key == HUD_ED_KEY_HOME || norm_key == HUD_ED_KEY_END ||
            norm_key == HUD_ED_KEY_PGUP || norm_key == HUD_ED_KEY_PGDN ||
            norm_key == HUD_ED_KEY_ENTER) {
            HudUiPushKeyEvent(&ed->ui, key, ed->ui.ctrl_down, ed->ui.shift_down);
        }
        return !ed->close_requested;
    }

    if (ed->help_modal_open && norm_key == HUD_ED_KEY_ENTER) {
        ed->help_modal_open = false;
        return !ed->close_requested;
    }

    if (key == HUD_ED_KEY_F1 && !HudUiHasOpenPopup(&ed->ui) && !ed->add_menu_open &&
        !ed->save_as_open && !ed->dirty_confirm_open && !ed->legacy_import_modal_open) {
        ed->help_modal_open = !ed->help_modal_open;
        return !ed->close_requested;
    }
    if (key == HUD_ED_KEY_F2 && !HudUiHasOpenPopup(&ed->ui) && !ed->add_menu_open &&
        !ed->save_as_open && !ed->dirty_confirm_open && !ed->help_modal_open && !ed->legacy_import_modal_open) {
        ed->clean_preview = !ed->clean_preview;
        return !ed->close_requested;
    }

    // Ctrl shortcuts
    if (ed->ui.ctrl_down) {
        if (ed->save_as_open || ed->dirty_confirm_open || ed->help_modal_open || ed->legacy_import_modal_open) {
            HudUiPushKeyEvent(&ed->ui, key, ed->ui.ctrl_down, ed->ui.shift_down);
            return !ed->close_requested;
        }
        if (key == '0' && !HudUiHasOpenPopup(&ed->ui) && !ed->add_menu_open) {
            ed->canvas_zoom = 1.0f;
            ed->canvas_pan_x = 0.0f;
            ed->canvas_pan_y = 0.0f;
            UpdatePreviewTransform(ed);
            return !ed->close_requested;
        }
        if (key == 'z' || key == 'Z') {
            if (HudUiHasOpenPopup(&ed->ui) || ed->add_menu_open) {
                return !ed->close_requested;
            }
            if (ed->ui.shift_down) HudEditor_Redo(ed);
            else HudEditor_Undo(ed);
            return !ed->close_requested;
        }
        if (key == 'y' || key == 'Y') {
            if (HudUiHasOpenPopup(&ed->ui) || ed->add_menu_open) {
                return !ed->close_requested;
            }
            HudEditor_Redo(ed);
            return !ed->close_requested;
        }
        if (key == 'd' || key == 'D') {
            if (HudUiHasOpenPopup(&ed->ui) || ed->add_menu_open) {
                return !ed->close_requested;
            }
            DuplicateSelected(ed);
            return !ed->close_requested;
        }
        if (key == 's' || key == 'S') {
            if (ed->add_menu_open) {
                return !ed->close_requested;
            }
            HudEditor_FlushColorPicker(ed);
            char check_fn[80];
            if (ed->loaded_as_template || !HudValidateSaveName(ed->current_file_base, check_fn, sizeof(check_fn))) {
                OpenSaveAsModal(ed);
            } else {
                const unsigned int now_ms = ed->host.Milliseconds ? ed->host.Milliseconds() : 0u;
                char err[128] = { 0 };
                if (HudEditor_Save(ed, err, sizeof(err))) {
                    char msg[128];
                    std::snprintf(msg, sizeof(msg), "Saved huds/%s.hud", ed->current_file_base);
                    SetToast(ed, msg, false, now_ms);
                } else {
                    SetToast(ed, err[0] ? err : "Save failed", true, now_ms);
                }
            }
            return !ed->close_requested;
        }
    }

    if (HudUiHasOpenPopup(&ed->ui) || ed->add_menu_open) {
        return !ed->close_requested;
    }

    if (ed->save_as_open || ed->dirty_confirm_open || ed->help_modal_open || ed->legacy_import_modal_open) {
        HudUiPushKeyEvent(&ed->ui, key, ed->ui.ctrl_down, ed->ui.shift_down);
        return !ed->close_requested;
    }

    // Canvas shortcuts
    if (norm_key == HUD_ED_KEY_TAB) {
        CycleTabSelection(ed);
    } else if (norm_key == HUD_ED_KEY_DEL) {
        DeleteSelected(ed);
    } else if (norm_key == HUD_ED_KEY_LEFTARROW) {
        const float step = ed->ui.alt_down ? -1.0f : (ed->ui.shift_down ? -4.0f : -1.0f);
        NudgeSelected(ed, step, 0.0f, ed->ui.alt_down);
    } else if (norm_key == HUD_ED_KEY_RIGHTARROW) {
        const float step = ed->ui.alt_down ? 1.0f : (ed->ui.shift_down ? 4.0f : 1.0f);
        NudgeSelected(ed, step, 0.0f, ed->ui.alt_down);
    } else if (norm_key == HUD_ED_KEY_UPARROW) {
        const float step = ed->ui.alt_down ? -1.0f : (ed->ui.shift_down ? -4.0f : -1.0f);
        NudgeSelected(ed, 0.0f, step, ed->ui.alt_down);
    } else if (norm_key == HUD_ED_KEY_DOWNARROW) {
        const float step = ed->ui.alt_down ? 1.0f : (ed->ui.shift_down ? 4.0f : 1.0f);
        NudgeSelected(ed, 0.0f, step, ed->ui.alt_down);
    } else if (key == '[' || key == ']') {
        const int cur_idx = NearestPow2GridIndex(ed->profile.editor_grid_size);
        const int next_idx = ClampI(cur_idx + ((key == ']') ? 1 : -1), 0, kGridPow2Count - 1);
        const float next_hu = kGridPow2Steps[next_idx];
        if (std::fabs(ed->profile.editor_grid_size - next_hu) > 1e-4f) {
            ed->profile.editor_grid_size = next_hu;
            HudEditor_PushUndoSnapshot(ed);
        }
        const unsigned int now_ms = ed->host.Milliseconds ? ed->host.Milliseconds() : 0u;
        char gstr[24], msg[48];
        FormatGridHu(next_hu, gstr, sizeof(gstr));
        std::snprintf(msg, sizeof(msg), "Snap grid: %s", gstr);
        SetToast(ed, msg, false, now_ms);
    }

    return !ed->close_requested;
}

void HudEditor_CharEvent(hud_editor_t *ed, wchar_t ch)
{
    if (!ed) return;
    if (ch >= 32 && ch < 127 && ed->ui.num_typed_chars < HUD_UI_MAX_TYPED_CHARS) {
        ed->ui.typed_chars[ed->ui.num_typed_chars++] = (char)ch;
    }
}

void HudEditor_Render(hud_editor_t *ed, int vid_w, int vid_h, unsigned int time_ms, bool in_game)
{
    if (!ed || vid_w <= 0 || vid_h <= 0) return;

    ed->last_vid_w = vid_w;
    ed->last_vid_h = vid_h;
    EnsureUiFonts(ed, vid_h);

    if (!ed->fit_mode_explicit && !ed->fit_mode_initialized) {
        ed->fit_mode = true;
        ed->fit_mode_initialized = true;
    }

    HudUiBeginFrame(&ed->ui, vid_w, vid_h, time_ms, ed->ui_font, ed->ui_font_bold);

    // 1. Compute chrome rects & viewport transform upfront
    hud_rect_t toolbar_r = { 0, 0, 0, 0 };
    hud_rect_t banner_r  = { 0, 0, 0, 0 };
    hud_rect_t status_r  = { 0, 0, 0, 0 };
    hud_rect_t panel_r   = { 0, 0, 0, 0 };
    ComputeChromeRects(ed, vid_w, vid_h, ed->ui.ui_scale,
                       &toolbar_r, &banner_r, &status_r, &panel_r, &ed->canvas_box);

    const float user_scale = ComputeEffectiveUserScale(ed);
    ed->viewport = HudComputeViewport(vid_w, vid_h, user_scale,
                                      ed->profile.safe_aspect_max, ed->profile.safe_margin);
    UpdatePreviewTransform(ed);

    // Font-size slider debounce (~140ms pause applies font registration cleanly without atlas churn)
    if (ed->font_drag_active && ed->font_pending_apply &&
        ed->font_drag_widget >= 0 && ed->font_drag_widget < ed->profile.num_widgets &&
        (time_ms - ed->font_debounce_at_ms) >= 140u) {
        hud_widget_t &fw = ed->profile.widgets[ed->font_drag_widget];
        fw.style.font_size = ed->font_drag_size;
        fw.cached_font = nullptr;
        fw.cached_font_px = 0;
        ed->font_pending_apply = false;
    }

    // 2. Phase A: Continue active canvas drag / pan / marquee BEFORE layout & render (zero lag)
    UpdateCanvasPhaseA(ed);

    // 3. Backdrop + Scissored WYSIWYG HUD Preview + Overlays
    DrawWorkspaceBackdrop(ed, in_game);
    HudTelemetryMakeMock(&ed->telemetry, ed->mock_preset, time_ms);
    HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);

    if (HudPushScissor(&ed->host, ed->canvas_box.x, ed->canvas_box.y, ed->canvas_box.w, ed->canvas_box.h)) {
        const bool is_identity = (std::fabs(ed->preview_scale - 1.0f) < 1e-4f &&
                                  std::fabs(ed->preview_origin_x) < 0.5f &&
                                  std::fabs(ed->preview_origin_y) < 0.5f);
        hud_host_t *render_host = &ed->host;
        if (!is_identity) {
            SyncPreviewHost(ed);
            s_preview_ed = ed;
            render_host = &ed->preview_host;
        }
        const int wcount = (ed->profile.num_widgets < 0)
            ? 0
            : ((ed->profile.num_widgets > HUD_MAX_WIDGETS) ? HUD_MAX_WIDGETS : ed->profile.num_widgets);
        bool built_full_preview_base = false;
        for (int order_i = 0; order_i < wcount; ++order_i) {
            const int idx = ed->profile.draw_order[order_i];
            if (idx < 0 || idx >= wcount) continue;
            if (!IsWidgetEditorVisible(ed, idx)) continue;
            hud_widget_t &rw = ed->profile.widgets[idx];
            if (IsWidgetActiveInPreset(rw, &ed->telemetry)) {
                HudRenderWidget(render_host, &rw, &ed->viewport, &ed->telemetry);
            } else {
                if (!built_full_preview_base) {
                    MakeFullPreviewTelemetryBase(&ed->full_preview_telem, time_ms);
                    built_full_preview_base = true;
                }
                const int saved_ammo = ed->full_preview_telem.ammo;
                const int saved_ammo_low = ed->full_preview_telem.ammo_low;
                const bool saved_team_based = ed->full_preview_telem.team_based;
                const bool saved_indiv_gt = ed->full_preview_telem.individual_gametype;
                const int saved_score = ed->full_preview_telem.score;
                const bool saved_race = ed->full_preview_telem.race;

                if (rw.type == HUD_W_AMMO_WARNING) {
                    ed->full_preview_telem.ammo = 2;
                    ed->full_preview_telem.ammo_low = 5;
                } else if (rw.type == HUD_W_SCORES_INDIVIDUAL) {
                    ed->full_preview_telem.team_based = false;
                    ed->full_preview_telem.individual_gametype = false;
                    ed->full_preview_telem.score = 12;
                } else if (rw.type == HUD_W_RACE_TIMERS) {
                    ed->full_preview_telem.race = true;
                }

                HudRenderWidget(render_host, &rw, &ed->viewport, &ed->full_preview_telem);

                ed->full_preview_telem.ammo = saved_ammo;
                ed->full_preview_telem.ammo_low = saved_ammo_low;
                ed->full_preview_telem.team_based = saved_team_based;
                ed->full_preview_telem.individual_gametype = saved_indiv_gt;
                ed->full_preview_telem.score = saved_score;
                ed->full_preview_telem.race = saved_race;
            }
        }
        s_preview_ed = nullptr;

        if (!ed->clean_preview) {
            DrawCanvasOverlays(ed);
        }
        HudPopScissor(&ed->host);
    }

    // 4. Chrome UI (mask background pointer input while any modal is open to block click/scroll-through)
    const bool any_modal_open = ed->dirty_confirm_open || ed->save_as_open ||
                                ed->help_modal_open || ed->legacy_import_modal_open;
    hud_ui_saved_pointer_t saved_modal_ptr = {};
    if (any_modal_open) {
        saved_modal_ptr = MaskUiPointer(&ed->ui);
    }
    DrawTopToolbar(ed, toolbar_r, time_ms);
    DrawBanners(ed, banner_r);
    DrawSidePanel(ed, panel_r);
    DrawStatusBar(ed, status_r);
    if (any_modal_open) {
        RestoreUiPointer(&ed->ui, saved_modal_ptr);
        ed->ui.pointer_over_ui = true;
    }
    const bool was_dirty_confirm_open = ed->dirty_confirm_open;
    const bool was_save_as_open = ed->save_as_open;
    const bool was_legacy_import_open = ed->legacy_import_modal_open;
    DrawDirtyConfirmModal(ed, time_ms);
    if (!(was_dirty_confirm_open && !was_save_as_open && ed->save_as_open)) {
        DrawSaveAsModal(ed, time_ms);
    } else if (ed->ui.focus_text_id == HudUiHashId("modal_saveas_in")) {
        ed->ui.focus_text_alive = true;
    }
    DrawHelpModal(ed);
    if (!(was_dirty_confirm_open && !was_legacy_import_open && ed->legacy_import_modal_open)) {
        DrawLegacyImportModal(ed, time_ms);
    }
    DrawToast(ed, time_ms);

    // 5. Phase B: New canvas interaction, hover & cursor-anchored wheel zoom (after chrome)
    UpdateCanvasPhaseB(ed, toolbar_r, banner_r, status_r, panel_r);
    if (ed->drag_mode == DRAG_NONE && !ed->pan_active && !ed->marquee_active && ed->ui.hover_drag_float) {
        ed->cursor_shape = CUR_EW;
    }

    // 6. End UI frame (renders deferred dropdown, color picker popup & tooltips)
    HudUiEndFrame(&ed->ui);
    ed->mmouse_pressed = false;

    // 7. Software cursor on top of everything
    DrawSoftwareCursor(&ed->host, ed->ui.mouse_x, ed->ui.mouse_y, ed->cursor_shape);
}

bool HudEditor_IsCloseRequested(const hud_editor_t *ed)
{
    return ed ? ed->close_requested : true;
}

bool HudEditor_IsDirty(const hud_editor_t *ed)
{
    return ed ? ed->dirty : false;
}

const char *HudEditor_GetProfileName(const hud_editor_t *ed)
{
    return ed ? ed->current_file_base : "";
}

const hud_profile_t *HudEditor_GetProfile(const hud_editor_t *ed)
{
    return ed ? &ed->profile : nullptr;
}

hud_profile_t *HudEditor_GetMutableProfile(hud_editor_t *ed)
{
    return ed ? &ed->profile : nullptr;
}

bool HudEditor_IsLoadedAsTemplate(const hud_editor_t *ed)
{
    return ed ? ed->loaded_as_template : false;
}

bool HudEditor_IsSpecSlot(const hud_editor_t *ed)
{
    return ed ? ed->is_spec_slot : false;
}

bool HudEditor_IsFitMode(const hud_editor_t *ed)
{
    return ed ? ed->fit_mode : false;
}

void HudEditor_SetFitMode(hud_editor_t *ed, bool fit_mode)
{
    if (!ed) return;
    ed->fit_mode = fit_mode;
    ed->fit_mode_explicit = true;
    ed->fit_mode_initialized = true;
    UpdatePreviewTransform(ed);
}

hud_mock_preset_t HudEditor_GetMockPreset(const hud_editor_t *ed)
{
    return ed ? ed->mock_preset : HUD_MOCK_PLAYING;
}

void HudEditor_SetMockPreset(hud_editor_t *ed, hud_mock_preset_t preset)
{
    if (!ed) return;
    if ((int)preset < 0 || preset >= HUD_MOCK_COUNT) {
        preset = HUD_MOCK_PLAYING;
    }
    ed->mock_preset = preset;
    ClearPreviewVisOverrides(ed);
    HudTelemetryMakeMock(&ed->telemetry, ed->mock_preset, ed->telemetry.time_ms ? ed->telemetry.time_ms : 12345u);
    EnsureValidViewport(ed);
    HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);
}

bool HudEditor_GetDirtyConfirmOpen(const hud_editor_t *ed)
{
    return ed ? ed->dirty_confirm_open : false;
}

bool HudEditor_GetSaveAsOpen(const hud_editor_t *ed)
{
    return ed ? ed->save_as_open : false;
}

bool HudEditor_GetLegacyImportModalOpen(const hud_editor_t *ed)
{
    return ed ? ed->legacy_import_modal_open : false;
}

bool HudEditor_IsTextInputFocused(const hud_editor_t *ed)
{
    return ed ? HudUiHasTextFocus(&ed->ui) : false;
}

bool HudEditor_ConvertCurrentLegacy(hud_editor_t *ed, char *out_summary, std::size_t out_cap)
{
    if (!ed || ed->legacy_source_name[0] == '\0') {
        CopyStr(out_summary, out_cap, "No legacy HUD selected");
        return false;
    }
    hud_profile_t imported;
    hud_legacy_import_report_t rep;
    if (!HudImportLegacyProfile(&ed->host, ed->legacy_source_name, &imported, &rep)) {
        CopyStr(out_summary, out_cap, rep.summary[0] ? rep.summary : "Failed to convert legacy HUD");
        return false;
    }
    HudEditor_FlushColorPicker(ed);
    ed->font_drag_active = false;
    ed->font_drag_widget = -1;
    ed->font_pending_apply = false;
    ed->profile = imported;
    HudInvalidateFontCache(&ed->profile);
    HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
    ClearSelection(ed);
    ClearPreviewVisOverrides(ed);
    ed->drag_mode = DRAG_NONE;
    ed->legacy_import_modal_open = false;
    ed->loaded_as_template = true; // Save safely prompts Save As instead of overwriting legacy file
    ed->loaded_not_found = false;
    ed->current_file_base[0] = '\0';
    EnsureValidViewport(ed);
    HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);
    HudEditor_PushUndoSnapshot(ed);
    CopyStr(out_summary, out_cap, rep.summary);
    return true;
}

void HudEditor_ScreenToCanvas(const hud_editor_t *ed, float sx, float sy,
                              float *out_cx, float *out_cy)
{
    if (!ed) {
        if (out_cx) *out_cx = sx;
        if (out_cy) *out_cy = sy;
        return;
    }
    const float scale = (ed->preview_scale > 1e-4f) ? ed->preview_scale : 1.0f;
    if (out_cx) *out_cx = (sx - ed->preview_origin_x) / scale;
    if (out_cy) *out_cy = (sy - ed->preview_origin_y) / scale;
}

void HudEditor_CanvasToScreen(const hud_editor_t *ed, float cx, float cy,
                              float *out_sx, float *out_sy)
{
    if (!ed) {
        if (out_sx) *out_sx = cx;
        if (out_sy) *out_sy = cy;
        return;
    }
    if (out_sx) *out_sx = ed->preview_origin_x + cx * ed->preview_scale;
    if (out_sy) *out_sy = ed->preview_origin_y + cy * ed->preview_scale;
}

bool HudEditor_ConvertWidgetDimUnit(hud_editor_t *ed, int widget_idx,
                                    bool is_x_axis, bool is_size, hud_unit_t new_unit)
{
    if (!ed || widget_idx < 0 || widget_idx >= ed->profile.num_widgets) {
        return false;
    }
    if (new_unit != HUD_UNIT_HU && new_unit != HUD_UNIT_PCT && new_unit != HUD_UNIT_PX) {
        return false;
    }

    EnsureValidViewport(ed);
    HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);

    hud_widget_t &w = ed->profile.widgets[widget_idx];
    const float axis_px = GetDimConvertAxisPx(&ed->profile, &ed->viewport, w, is_x_axis);
    hud_dim_t *dim = is_size ? (is_x_axis ? &w.w : &w.h) : (is_x_axis ? &w.x : &w.y);

    if (dim->unit != new_unit) {
        const float px = DimValueToPx(dim->value, dim->unit, ed->viewport.unit_px, axis_px);
        dim->value = PixelsToDimDelta(px, new_unit, ed->viewport.unit_px, axis_px);
        dim->unit = new_unit;
        HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);
        HudEditor_PushUndoSnapshot(ed);
    }
    return true;
}

bool HudEditor_SetWidgetAnchorPivotSafeArea(hud_editor_t *ed, int widget_idx,
                                            hud_anchor_h_t ah, hud_anchor_v_t av,
                                            hud_anchor_h_t ph, hud_anchor_v_t pv,
                                            bool use_safe_area, bool preserve_screen_pos)
{
    if (!ed || widget_idx < 0 || widget_idx >= ed->profile.num_widgets) {
        return false;
    }

    EnsureValidViewport(ed);
    HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);

    hud_widget_t &w = ed->profile.widgets[widget_idx];
    const float old_rx = (float)w.resolved_x;
    const float old_ry = (float)w.resolved_y;
    const float old_rw = (float)w.resolved_w;
    const float old_rh = (float)w.resolved_h;

    w.anchor_h = ah;
    w.anchor_v = av;
    w.pivot_h = ph;
    w.pivot_v = pv;
    w.use_safe_area = use_safe_area;

    if (preserve_screen_pos) {
        float px = 0.0f, py = 0.0f, pw = 0.0f, ph_rect = 0.0f;
        GetWidgetFloatParentRect(&ed->profile, &ed->viewport, &w, &px, &py, &pw, &ph_rect);

        float new_ax = px;
        if (ah == HUD_ANCHOR_CENTER) new_ax += pw * 0.5f;
        else if (ah == HUD_ANCHOR_RIGHT) new_ax += pw;

        float new_ay = py;
        if (av == HUD_ANCHOR_MIDDLE) new_ay += ph_rect * 0.5f;
        else if (av == HUD_ANCHOR_BOTTOM) new_ay += ph_rect;

        float piv_x = old_rx;
        if (ph == HUD_ANCHOR_CENTER) piv_x += old_rw * 0.5f;
        else if (ph == HUD_ANCHOR_RIGHT) piv_x += old_rw;

        float piv_y = old_ry;
        if (pv == HUD_ANCHOR_MIDDLE) piv_y += old_rh * 0.5f;
        else if (pv == HUD_ANCHOR_BOTTOM) piv_y += old_rh;

        w.x.value = PixelsToDimDelta(piv_x - new_ax, w.x.unit, ed->viewport.unit_px, pw);
        w.y.value = PixelsToDimDelta(piv_y - new_ay, w.y.unit, ed->viewport.unit_px, ph_rect);
    }

    HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);
    HudEditor_PushUndoSnapshot(ed);
    return true;
}

bool HudEditor_SetWidgetParent(hud_editor_t *ed, int widget_idx,
                               const char *new_parent_id, bool preserve_screen_pos)
{
    if (!ed || widget_idx < 0 || widget_idx >= ed->profile.num_widgets) {
        return false;
    }

    int new_pidx = -1;
    if (new_parent_id && new_parent_id[0] != '\0') {
        for (int i = 0; i < ed->profile.num_widgets; ++i) {
            if (StrIEq(ed->profile.widgets[i].id, new_parent_id)) {
                new_pidx = i;
                break;
            }
        }
        if (new_pidx < 0 || new_pidx == widget_idx || IsDescendantOf(&ed->profile, new_pidx, widget_idx)) {
            return false;
        }
    }

    EnsureValidViewport(ed);
    HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);

    hud_widget_t &w = ed->profile.widgets[widget_idx];
    const float old_rx = (float)w.resolved_x;
    const float old_ry = (float)w.resolved_y;
    const float old_rw = (float)w.resolved_w;
    const float old_rh = (float)w.resolved_h;

    if (new_pidx < 0) {
        w.parent_id[0] = '\0';
    } else {
        CopyStr(w.parent_id, sizeof(w.parent_id), ed->profile.widgets[new_pidx].id);
    }
    HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
    HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);

    if (preserve_screen_pos) {
        float px = 0.0f, py = 0.0f, pw = 0.0f, ph_rect = 0.0f;
        GetWidgetFloatParentRect(&ed->profile, &ed->viewport, &w, &px, &py, &pw, &ph_rect);

        float new_ax = px;
        if (w.anchor_h == HUD_ANCHOR_CENTER) new_ax += pw * 0.5f;
        else if (w.anchor_h == HUD_ANCHOR_RIGHT) new_ax += pw;

        float new_ay = py;
        if (w.anchor_v == HUD_ANCHOR_MIDDLE) new_ay += ph_rect * 0.5f;
        else if (w.anchor_v == HUD_ANCHOR_BOTTOM) new_ay += ph_rect;

        float piv_x = old_rx;
        if (w.pivot_h == HUD_ANCHOR_CENTER) piv_x += old_rw * 0.5f;
        else if (w.pivot_h == HUD_ANCHOR_RIGHT) piv_x += old_rw;

        float piv_y = old_ry;
        if (w.pivot_v == HUD_ANCHOR_MIDDLE) piv_y += old_rh * 0.5f;
        else if (w.pivot_v == HUD_ANCHOR_BOTTOM) piv_y += old_rh;

        w.x.value = PixelsToDimDelta(piv_x - new_ax, w.x.unit, ed->viewport.unit_px, pw);
        w.y.value = PixelsToDimDelta(piv_y - new_ay, w.y.unit, ed->viewport.unit_px, ph_rect);
        HudLayoutProfile(&ed->profile, &ed->viewport, &ed->telemetry);
    }

    HudEditor_PushUndoSnapshot(ed);
    return true;
}

void HudEditor_PushUndoSnapshot(hud_editor_t *ed)
{
    if (!ed) return;
    ed->history_head = (ed->history_head + 1) % kUndoRingSlots;
    ed->history[ed->history_head] = ed->profile;
    ed->history_rev[ed->history_head] = ed->next_rev++;
    if (ed->undo_avail < HUD_EDITOR_MAX_UNDO) {
        ++ed->undo_avail;
    }
    ed->redo_avail = 0;
    ed->dirty = (ed->history_rev[ed->history_head] != ed->saved_rev);
}

bool HudEditor_CanUndo(const hud_editor_t *ed)
{
    return ed && ed->undo_avail > 0;
}

bool HudEditor_CanRedo(const hud_editor_t *ed)
{
    return ed && ed->redo_avail > 0;
}

bool HudEditor_Undo(hud_editor_t *ed)
{
    if (!ed) {
        return false;
    }
    HudEditor_FlushColorPicker(ed);
    if (ed->undo_avail <= 0) {
        return false;
    }
    ed->font_drag_active = false;
    ed->font_drag_widget = -1;
    ed->font_pending_apply = false;
    ed->history_head = (ed->history_head + kUndoRingSlots - 1) % kUndoRingSlots;
    --ed->undo_avail;
    ++ed->redo_avail;
    ed->profile = ed->history[ed->history_head];
    HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
    HudInvalidateFontCache(&ed->profile);
    ClampSelection(ed);
    ClearPreviewVisOverrides(ed);
    ed->dirty = (ed->history_rev[ed->history_head] != ed->saved_rev);
    return true;
}

bool HudEditor_Redo(hud_editor_t *ed)
{
    if (!ed) {
        return false;
    }
    HudEditor_FlushColorPicker(ed);
    if (ed->redo_avail <= 0) {
        return false;
    }
    ed->font_drag_active = false;
    ed->font_drag_widget = -1;
    ed->font_pending_apply = false;
    ed->history_head = (ed->history_head + 1) % kUndoRingSlots;
    ++ed->undo_avail;
    --ed->redo_avail;
    ed->profile = ed->history[ed->history_head];
    HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
    HudInvalidateFontCache(&ed->profile);
    ClampSelection(ed);
    ClearPreviewVisOverrides(ed);
    ed->dirty = (ed->history_rev[ed->history_head] != ed->saved_rev);
    return true;
}

int HudEditor_GetUndoCount(const hud_editor_t *ed)
{
    return ed ? ed->undo_avail : 0;
}

int HudEditor_GetRedoCount(const hud_editor_t *ed)
{
    return ed ? ed->redo_avail : 0;
}

bool HudEditor_Save(hud_editor_t *ed, char *err_buf, std::size_t err_cap)
{
    if (!ed) {
        CopyStr(err_buf, err_cap, "Editor not initialized");
        return false;
    }
    if (ed->loaded_as_template || ed->current_file_base[0] == '\0') {
        CopyStr(err_buf, err_cap, "Cannot overwrite template; use Save As");
        return false;
    }
    char filename[80] = { 0 };
    auto logErr = [](const char *msg, void *u) {
        char **pair = static_cast<char **>(u);
        if (pair[0] && pair[1]) {
            const std::size_t cap = (std::size_t)(std::uintptr_t)pair[1];
            CopyStr(pair[0], cap, msg);
        }
    };
    char *err_pair[2] = { err_buf, (char *)(std::uintptr_t)err_cap };
    if (!HudValidateSaveName(ed->current_file_base, filename, sizeof(filename), logErr, err_pair)) {
        return false;
    }
    if (!WriteProfileToHost(ed, filename, err_buf, err_cap)) {
        return false;
    }
    ed->saved_profile = ed->profile;
    ed->saved_rev = ed->history_rev[ed->history_head];
    ed->dirty = false;
    if (ed->on_save) {
        ed->on_save(ed->current_file_base, false, ed->on_save_user);
    }
    return true;
}

bool HudEditor_SaveAs(hud_editor_t *ed, const char *new_name,
                      char *err_buf, std::size_t err_cap,
                      bool equip_after_save)
{
    if (!ed) {
        CopyStr(err_buf, err_cap, "Editor not initialized");
        return false;
    }
    char filename[80] = { 0 };
    auto logErr = [](const char *msg, void *u) {
        char **pair = static_cast<char **>(u);
        if (pair[0] && pair[1]) {
            const std::size_t cap = (std::size_t)(std::uintptr_t)pair[1];
            CopyStr(pair[0], cap, msg);
        }
    };
    char *err_pair[2] = { err_buf, (char *)(std::uintptr_t)err_cap };
    if (!HudValidateSaveName(new_name, filename, sizeof(filename), logErr, err_pair)) {
        return false;
    }
    if (ed->profile.name[0] == '\0' || StrIEq(ed->profile.name, ed->current_file_base) ||
        ed->loaded_as_template) {
        CopyStr(ed->profile.name, sizeof(ed->profile.name), new_name);
    }
    if (!WriteProfileToHost(ed, filename, err_buf, err_cap)) {
        return false;
    }
    CopyStr(ed->current_file_base, sizeof(ed->current_file_base), new_name);
    ed->loaded_as_template = false;
    ed->saved_profile = ed->profile;
    ed->saved_rev = ed->history_rev[ed->history_head];
    ed->dirty = false;
    RefreshProfileList(ed);
    if (ed->on_save) {
        ed->on_save(ed->current_file_base, equip_after_save, ed->on_save_user);
    }
    return true;
}

bool HudEditor_Revert(hud_editor_t *ed)
{
    if (!ed) return false;
    HudEditor_FlushColorPicker(ed);
    ed->font_drag_active = false;
    ed->font_drag_widget = -1;
    ed->font_pending_apply = false;
    ed->profile = ed->saved_profile;
    HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
    HudInvalidateFontCache(&ed->profile);
    ClampSelection(ed);
    ClearPreviewVisOverrides(ed);
    HudEditor_PushUndoSnapshot(ed);
    ed->saved_rev = ed->history_rev[ed->history_head];
    ed->dirty = false;
    return true;
}

void HudEditor_ResetDefault(hud_editor_t *ed)
{
    if (!ed) return;
    HudEditor_FlushColorPicker(ed);
    ed->font_drag_active = false;
    ed->font_drag_widget = -1;
    ed->font_pending_apply = false;
    HudProfileResetDefault(&ed->profile);
    HudResolveParents(&ed->profile, EditorLogBridge, &ed->host);
    HudInvalidateFontCache(&ed->profile);
    ClearSelection(ed);
    ClearPreviewVisOverrides(ed);
    HudEditor_PushUndoSnapshot(ed);
}

void HudEditor_InvalidateFonts(hud_editor_t *ed)
{
    if (!ed) return;
    ed->ui_font = nullptr;
    ed->ui_font_bold = nullptr;
    ed->ui_font_px = 0;
    HudInvalidateShaderCache();
    HudInvalidateFontCache(&ed->profile);
}

void HudEditor_NotifyUnsavedWarning(hud_editor_t *ed, const char *msg)
{
    if (!ed) return;
    const unsigned int now_ms = ed->host.Milliseconds ? ed->host.Milliseconds() : ed->ui.time_ms;
    SetToast(ed, (msg && msg[0]) ? msg : "Save or discard current changes first", true, now_ms);
}

static bool IsThemeStagingColorId(std::uint32_t id)
{
    return id == HudUiHashId("th_shdc") ||
           id == HudUiHashId("th_bg") ||
           id == HudUiHashId("th_bc");
}

bool HudEditor_FlushColorPicker(hud_editor_t *ed)
{
    if (!ed) return false;
    hud_ui_color_popup_t &cp = ed->ui.color_picker;
    if (cp.finished_this_frame && cp.finished_id != 0) {
        const std::uint32_t fid = cp.finished_id;
        cp.finished_this_frame = false;
        cp.finished_id = 0;
        if (!IsThemeStagingColorId(fid)) {
            HudEditor_PushUndoSnapshot(ed);
            return true;
        }
        return false;
    }
    if (cp.open) {
        const std::uint32_t cid = cp.id;
        if (cp.target_rgba) {
            for (int i = 0; i < 4; ++i) {
                cp.target_rgba[i] = cp.rgba[i];
            }
        }
        bool any_diff = false;
        for (int i = 0; i < 4; ++i) {
            if (std::fabs(cp.rgba[i] - cp.initial_rgba[i]) > 1e-5f) {
                any_diff = true;
                break;
            }
        }
        cp.finished_this_frame = false;
        cp.finished_id = 0;
        HudUiClosePopups(&ed->ui);
        if (any_diff && !IsThemeStagingColorId(cid)) {
            HudEditor_PushUndoSnapshot(ed);
            return true;
        }
    }
    return false;
}
