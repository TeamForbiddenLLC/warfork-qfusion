#include "hud_editor_controls.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

static const float kColPanelBg[4]       = { 0.094f, 0.086f, 0.122f, 0.95f };
static const float kColCtrlBg[4]        = { 0.141f, 0.133f, 0.173f, 0.98f };
static const float kColCtrlBgBot[4]     = { 0.090f, 0.082f, 0.118f, 0.98f };
static const float kColCtrlFrame[4]     = { 0.086f, 0.078f, 0.110f, 1.00f };
static const float kColCtrlHover[4]     = { 0.212f, 0.196f, 0.255f, 0.98f };
static const float kColCtrlActive[4]    = { 0.247f, 0.235f, 0.286f, 1.00f };
static const float kColSliderFill[4]    = { 0.306f, 0.286f, 0.361f, 1.00f };
static const float kColCtrlBorder[4]    = { 0.188f, 0.173f, 0.235f, 0.95f };
static const float kColBorderFocus[4]   = { 0.486f, 0.463f, 0.569f, 1.00f };
static const float kColAccent[4]        = { 0.486f, 0.463f, 0.569f, 1.00f };
static const float kColButtonText[4]    = { 0.600f, 0.800f, 1.000f, 1.00f };
static const float kColText[4]          = { 0.945f, 0.937f, 0.965f, 1.00f };
static const float kColTextBright[4]    = { 0.980f, 0.970f, 0.990f, 1.00f };
static const float kColTextDim[4]       = { 0.675f, 0.647f, 0.725f, 1.00f };
static const float kColTextDisabled[4]  = { 0.440f, 0.410f, 0.500f, 1.00f };
static const float kColSectionBg[4]     = { 0.125f, 0.114f, 0.161f, 0.98f };
static const float kColPopupBg[4]       = { 0.078f, 0.071f, 0.098f, 0.99f };
static const float kColTooltipBg[4]     = { 0.067f, 0.063f, 0.086f, 0.97f };
static const float kColTrackDark[4]     = { 0.082f, 0.075f, 0.106f, 1.00f };
static const float kColSelectBg[4]      = { 0.486f, 0.463f, 0.569f, 0.48f };
static const float kColWhite[4]         = { 1.00f, 1.00f, 1.00f, 1.00f };
static const float kColBlack[4]         = { 0.00f, 0.00f, 0.00f, 1.00f };

static const float kHalfPi = 1.57079632679489661923f;

static std::uint32_t s_dd_just_opened_id = 0;
static std::uint32_t s_cp_just_opened_id = 0;
static std::uint32_t s_pending_focus_id = 0;
static bool s_pending_focus_select_all = false;
static bool s_pending_focus_armed = false;
static int s_pending_focus_mouse_x = 0;
static hud_rect_t s_scroll_clip_stack[4];

float ClampF(float v, float lo, float hi)
{
    if (!(v >= lo)) return lo;
    if (v > hi) return hi;
    return v;
}

int ClampI(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

std::uint8_t FloatToByte(float v)
{
    const float c = ClampF(v, 0.0f, 1.0f);
    const int b = (int)std::lroundf(c * 255.0f);
    return (std::uint8_t)ClampI(b, 0, 255);
}

void CopyStrSafe(char *dst, std::size_t cap, const char *src)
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

void FormatCleanNumeric(float v, char *out, std::size_t cap)
{
    if (!out || cap == 0) return;
    if (!std::isfinite(v)) {
        CopyStrSafe(out, cap, "0");
        return;
    }
    if (std::fabs(v) < 1e-6f) {
        CopyStrSafe(out, cap, "0");
        return;
    }
    std::snprintf(out, cap, "%.4f", (double)v);
    char *dot = std::strchr(out, '.');
    if (dot) {
        char *end = out + std::strlen(out);
        while (end > dot + 1 && end[-1] == '0') {
            --end;
        }
        if (end == dot + 1) {
            --end;
        }
        *end = '\0';
    }
}

bool CanInteractWithNormalControl(const hud_ui_ctx_t *ctx)
{
    if (!ctx) return false;
    if (ctx->popup_internal) {
        return true;
    }
    if (ctx->dropdown.open || ctx->color_picker.open) {
        return false;
    }
    return true;
}

hud_rect_t IntersectRect(const hud_rect_t &a, const hud_rect_t &b)
{
    const int x0 = (a.x > b.x) ? a.x : b.x;
    const int y0 = (a.y > b.y) ? a.y : b.y;
    const int ax1 = a.x + a.w;
    const int ay1 = a.y + a.h;
    const int bx1 = b.x + b.w;
    const int by1 = b.y + b.h;
    const int x1 = (ax1 < bx1) ? ax1 : bx1;
    const int y1 = (ay1 < by1) ? ay1 : by1;
    hud_rect_t out;
    out.x = x0;
    out.y = y0;
    out.w = (x1 > x0) ? (x1 - x0) : 0;
    out.h = (y1 > y0) ? (y1 - y0) : 0;
    return out;
}

bool ControlPointInRect(const hud_ui_ctx_t *ctx, int px, int py, const hud_rect_t &r)
{
    if (!HudUiPointInRect(px, py, r)) {
        return false;
    }
    if (ctx && !ctx->popup_internal && ctx->scroll_depth > 0) {
        const int idx = (ctx->scroll_depth <= 4 ? ctx->scroll_depth : 4) - 1;
        if (!HudUiPointInRect(px, py, s_scroll_clip_stack[idx])) {
            return false;
        }
    }
    return true;
}

void DrawClampedLabel(const hud_ui_ctx_t *ctx, int x, int y, int w, int h,
                      const char *text, const float color[4], bool bold = false,
                      bool shadow = false)
{
    if (!ctx || !ctx->host || !text || text[0] == '\0' || w <= 2) {
        return;
    }
    qfontface_s *f = (bold && ctx->font_bold) ? ctx->font_bold : ctx->font;
    if (!f) {
        return;
    }
    const int fh = (ctx->font_h > 0) ? ctx->font_h : 12;
    const int ty = y + (h - fh) / 2;
    if (ctx->host->DrawClampString) {
        if (shadow) {
            float sc[4] = { 0.0f, 0.0f, 0.0f, color[3] };
            ctx->host->DrawClampString(x + 1, ty + 1, text, x + 1, y + 1, x + w + 1, y + h + 1, f, sc, 0);
        }
        float c[4] = { color[0], color[1], color[2], color[3] };
        ctx->host->DrawClampString(x, ty, text, x, y, x + w, y + h, f, c, 0);
    } else {
        HudDrawText(ctx->host, x, y + h / 2, HUD_ALIGN_LEFT_MIDDLE, text, f, color, shadow);
    }
}

int MeasureTextWidth(const hud_ui_ctx_t *ctx, const char *str, std::size_t len)
{
    if (!ctx || !str || len == 0) {
        return 0;
    }
    if (ctx->host && ctx->host->StrWidth && ctx->font) {
        return (int)ctx->host->StrWidth(str, ctx->font, len, 0);
    }
    const int fh = (ctx->font_h > 0) ? ctx->font_h : 12;
    return (int)std::lroundf((float)len * (float)fh * 0.55f);
}

int NormalizeKeypadKey(int key)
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
    default:                       return key;
    }
}

bool HasKeyInFrame(const hud_ui_ctx_t *ctx, int target_key)
{
    if (!ctx) return false;
    if (ctx->num_key_events > 0) {
        const int n = (ctx->num_key_events <= HUD_UI_MAX_KEY_EVENTS) ? ctx->num_key_events : HUD_UI_MAX_KEY_EVENTS;
        for (int i = 0; i < n; ++i) {
            if (NormalizeKeypadKey(ctx->key_events[i].key) == target_key) {
                return true;
            }
        }
        return false;
    }
    return NormalizeKeypadKey(ctx->last_key) == target_key;
}

void SyncColorPickerTarget(hud_ui_color_popup_t &cp)
{
    if (cp.target_rgba) {
        for (int i = 0; i < 4; ++i) {
            cp.target_rgba[i] = cp.rgba[i];
        }
    }
}

int CaretIndexFromMouseX(const hud_ui_ctx_t *ctx, const char *text, int text_x, int mouse_x)
{
    if (!text) return 0;
    const int len = (int)std::strlen(text);
    const int adj_mouse_x = mouse_x + (ctx ? ctx->edit_scroll_x : 0);
    if (len <= 0 || adj_mouse_x <= text_x) return 0;
    if (!ctx || !ctx->host || !ctx->host->StrWidth || !ctx->font) {
        return len;
    }
    int prev_w = 0;
    for (int i = 1; i <= len; ++i) {
        const int w = (int)ctx->host->StrWidth(text, ctx->font, (std::size_t)i, 0);
        const int mid = text_x + (prev_w + w) / 2;
        if (adj_mouse_x < mid) {
            return i - 1;
        }
        prev_w = w;
    }
    return len;
}

void UpdateEditScrollX(hud_ui_ctx_t *ctx, const hud_rect_t &box, int pad_x)
{
    if (!ctx) return;
    const std::size_t len = std::strlen(ctx->edit_buf);
    const std::size_t cur = (std::size_t)ClampI(ctx->edit_cursor, 0, (int)len);
    const int inner_w = (box.w > pad_x * 2) ? (box.w - pad_x * 2) : 0;
    if (inner_w <= 0) {
        ctx->edit_scroll_x = 0;
        return;
    }
    const int caret_x = MeasureTextWidth(ctx, ctx->edit_buf, cur);
    const int max_vis_x = (inner_w > 1) ? (inner_w - 1) : 0;
    if (caret_x - ctx->edit_scroll_x > max_vis_x) {
        ctx->edit_scroll_x = caret_x - max_vis_x;
    }
    if (caret_x - ctx->edit_scroll_x < 0) {
        ctx->edit_scroll_x = caret_x;
    }
    const int total_w = MeasureTextWidth(ctx, ctx->edit_buf, len);
    const int max_scroll = (total_w > max_vis_x) ? (total_w - max_vis_x) : 0;
    ctx->edit_scroll_x = ClampI(ctx->edit_scroll_x, 0, max_scroll);
}

void DrawSelectionAndCaret(const hud_ui_ctx_t *ctx, const hud_rect_t &box, int pad_x)
{
    if (!ctx || !ctx->host) return;
    if (ctx->edit_select_all && ctx->edit_buf[0] != '\0') {
        const int text_w = MeasureTextWidth(ctx, ctx->edit_buf, std::strlen(ctx->edit_buf));
        const int clip_x0 = box.x + pad_x;
        const int inner_w = (box.w > pad_x * 2) ? (box.w - pad_x * 2) : 0;
        const int clip_x1 = clip_x0 + inner_w;
        const int raw_x0 = clip_x0 - ctx->edit_scroll_x - 1;
        const int raw_x1 = raw_x0 + text_w + 2;
        const int draw_x0 = (raw_x0 > clip_x0 - 1) ? raw_x0 : (clip_x0 - 1);
        const int draw_x1 = (raw_x1 < clip_x1) ? raw_x1 : clip_x1;
        const int sel_w = draw_x1 - draw_x0;
        if (sel_w > 0 && box.h > 6) {
            HudDrawRect(ctx->host, draw_x0, box.y + 3, sel_w, box.h - 6, kColSelectBg);
        }
    }
}

void DrawTextCaret(const hud_ui_ctx_t *ctx, const hud_rect_t &box, int pad_x)
{
    if (!ctx || !ctx->host || ((ctx->time_ms / 450u) & 1u) != 0u) {
        return;
    }
    const std::size_t len = std::strlen(ctx->edit_buf);
    const std::size_t cur = (std::size_t)ClampI(ctx->edit_cursor, 0, (int)len);
    const int cx = box.x + pad_x - ctx->edit_scroll_x + MeasureTextWidth(ctx, ctx->edit_buf, cur);
    if (cx >= box.x + pad_x && cx < box.x + box.w - pad_x && box.h > 6) {
        HudDrawRect(ctx->host, cx, box.y + 3, 1, box.h - 6, kColWhite);
    }
}

void DrawFocusedTextBoxContents(hud_ui_ctx_t *ctx, const hud_rect_t &box, int pad_x,
                                const float text_col[4])
{
    UpdateEditScrollX(ctx, box, pad_x);
    const int clip_x = box.x + pad_x;
    const int inner_w = (box.w > pad_x * 2) ? (box.w - pad_x * 2) : 0;
    const bool scissored = (inner_w > 0 && box.h > 2)
                               ? HudPushScissor(ctx->host, clip_x, box.y + 1, inner_w, box.h - 2)
                               : false;

    DrawSelectionAndCaret(ctx, box, pad_x);

    const int text_x = clip_x - ctx->edit_scroll_x;
    if (ctx->edit_buf[0] != '\0' && inner_w > 0) {
        qfontface_s *f = ctx->font;
        if (f) {
            const int fh = (ctx->font_h > 0) ? ctx->font_h : 12;
            const int ty = box.y + (box.h - fh) / 2;
            if (ctx->host->DrawClampString) {
                float c[4] = { text_col[0], text_col[1], text_col[2], text_col[3] };
                ctx->host->DrawClampString(text_x, ty, ctx->edit_buf,
                                           clip_x, box.y, clip_x + inner_w, box.y + box.h,
                                           f, c, 0);
            } else {
                HudDrawText(ctx->host, text_x, box.y + box.h / 2, HUD_ALIGN_LEFT_MIDDLE,
                            ctx->edit_buf, f, text_col, false);
            }
        }
    }

    DrawTextCaret(ctx, box, pad_x);

    if (scissored) {
        HudPopScissor(ctx->host);
    }
}

void ProcessTextEditInput(hud_ui_ctx_t *ctx, std::size_t max_len,
                          bool *out_committed, bool *out_cancelled)
{
    if (out_committed) *out_committed = false;
    if (out_cancelled) *out_cancelled = false;

    std::size_t len = std::strlen(ctx->edit_buf);
    ctx->edit_cursor = ClampI(ctx->edit_cursor, 0, (int)len);

    const std::size_t cap = (max_len < sizeof(ctx->edit_buf) - 1) ? max_len : (sizeof(ctx->edit_buf) - 1);

    hud_ui_key_event_t fallback_ev;
    const hud_ui_key_event_t *evs = nullptr;
    int num_evs = 0;
    if (ctx->num_key_events > 0) {
        evs = ctx->key_events;
        num_evs = (ctx->num_key_events <= HUD_UI_MAX_KEY_EVENTS) ? ctx->num_key_events : HUD_UI_MAX_KEY_EVENTS;
    } else if (ctx->last_key != 0) {
        fallback_ev.key = ctx->last_key;
        fallback_ev.ctrl = ctx->ctrl_down;
        fallback_ev.shift = ctx->shift_down;
        evs = &fallback_ev;
        num_evs = 1;
    }

    for (int ei = 0; ei < num_evs; ++ei) {
        const int k = NormalizeKeypadKey(evs[ei].key);
        const bool ctrl = evs[ei].ctrl;

        // Ctrl+A (Select All)
        if (ctrl && (k == 'a' || k == 'A')) {
            ctx->edit_select_all = true;
            ctx->edit_cursor = (int)len;
            continue;
        }

        // Ctrl+V (Clipboard Paste)
        if (ctrl && (k == 'v' || k == 'V')) {
            if (ctx->host && ctx->host->GetClipboardText) {
                char clip[sizeof(ctx->edit_buf)];
                std::memset(clip, 0, sizeof(clip));
                if (ctx->host->GetClipboardText(clip, sizeof(clip))) {
                    if (ctx->edit_select_all) {
                        ctx->edit_buf[0] = '\0';
                        ctx->edit_cursor = 0;
                        len = 0;
                        ctx->edit_select_all = false;
                    }
                    for (std::size_t i = 0; clip[i] != '\0' && len < cap; ++i) {
                        const unsigned char uch = (unsigned char)clip[i];
                        if (uch >= 32u && uch < 127u) {
                            std::memmove(ctx->edit_buf + ctx->edit_cursor + 1,
                                         ctx->edit_buf + ctx->edit_cursor,
                                         len - (std::size_t)ctx->edit_cursor + 1);
                            ctx->edit_buf[ctx->edit_cursor] = (char)uch;
                            ++ctx->edit_cursor;
                            ++len;
                        }
                    }
                }
            }
            continue;
        }

        // Handle special keys
        if (k == HUD_ED_KEY_BACKSPACE) {
            if (ctx->edit_select_all) {
                ctx->edit_buf[0] = '\0';
                ctx->edit_cursor = 0;
                len = 0;
                ctx->edit_select_all = false;
            } else if (ctx->edit_cursor > 0 && len > 0) {
                std::memmove(ctx->edit_buf + ctx->edit_cursor - 1,
                             ctx->edit_buf + ctx->edit_cursor,
                             len - (std::size_t)ctx->edit_cursor + 1);
                --ctx->edit_cursor;
                --len;
            }
        } else if (k == HUD_ED_KEY_DEL) {
            if (ctx->edit_select_all) {
                ctx->edit_buf[0] = '\0';
                ctx->edit_cursor = 0;
                len = 0;
                ctx->edit_select_all = false;
            } else if ((std::size_t)ctx->edit_cursor < len) {
                std::memmove(ctx->edit_buf + ctx->edit_cursor,
                             ctx->edit_buf + ctx->edit_cursor + 1,
                             len - (std::size_t)ctx->edit_cursor);
                --len;
            }
        } else if (k == HUD_ED_KEY_LEFTARROW) {
            if (ctx->edit_select_all) {
                ctx->edit_select_all = false;
                ctx->edit_cursor = 0;
            } else if (ctx->edit_cursor > 0) {
                --ctx->edit_cursor;
            }
        } else if (k == HUD_ED_KEY_RIGHTARROW) {
            if (ctx->edit_select_all) {
                ctx->edit_select_all = false;
                ctx->edit_cursor = (int)len;
            } else if ((std::size_t)ctx->edit_cursor < len) {
                ++ctx->edit_cursor;
            }
        } else if (k == HUD_ED_KEY_HOME) {
            ctx->edit_select_all = false;
            ctx->edit_cursor = 0;
        } else if (k == HUD_ED_KEY_END) {
            ctx->edit_select_all = false;
            ctx->edit_cursor = (int)len;
        } else if (k == HUD_ED_KEY_ENTER || k == HUD_ED_KEY_KP_ENTER) {
            if (out_committed) *out_committed = true;
            return;
        } else if (k == HUD_ED_KEY_ESCAPE) {
            if (out_cancelled) *out_cancelled = true;
            return;
        }
    }

    // Insert printable characters (skip when Ctrl chord is held)
    if (!ctx->ctrl_down) {
        for (int i = 0; i < ctx->num_typed_chars; ++i) {
            const unsigned char uch = (unsigned char)ctx->typed_chars[i];
            if (uch >= 32u && uch < 127u) {
                if (ctx->edit_select_all) {
                    ctx->edit_buf[0] = '\0';
                    ctx->edit_cursor = 0;
                    len = 0;
                    ctx->edit_select_all = false;
                }
                if (len < cap) {
                    std::memmove(ctx->edit_buf + ctx->edit_cursor + 1,
                                 ctx->edit_buf + ctx->edit_cursor,
                                 len - (std::size_t)ctx->edit_cursor + 1);
                    ctx->edit_buf[ctx->edit_cursor] = (char)uch;
                    ++ctx->edit_cursor;
                    ++len;
                }
            }
        }
    }
}

void FormatColorHex(const float rgba[4], char *out, std::size_t cap)
{
    if (!out || cap == 0) return;
    std::snprintf(out, cap, "#%02X%02X%02X%02X",
                  (int)FloatToByte(rgba[0]),
                  (int)FloatToByte(rgba[1]),
                  (int)FloatToByte(rgba[2]),
                  (int)FloatToByte(rgba[3]));
}

int HexDigitValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool ParseColorHex(const char *str, float out_rgba[4])
{
    if (!str || !out_rgba) return false;
    while (*str == ' ' || *str == '\t') {
        ++str;
    }
    if (*str == '#') {
        ++str;
    }
    std::size_t len = 0;
    while (str[len] != '\0' && str[len] != ' ' && str[len] != '\t') {
        if (HexDigitValue(str[len]) < 0) {
            return false;
        }
        ++len;
    }
    for (std::size_t k = len; str[k] != '\0'; ++k) {
        if (str[k] != ' ' && str[k] != '\t') {
            return false;
        }
    }
    if (len != 6u && len != 8u) {
        return false;
    }
    const int r = (HexDigitValue(str[0]) << 4) | HexDigitValue(str[1]);
    const int g = (HexDigitValue(str[2]) << 4) | HexDigitValue(str[3]);
    const int b = (HexDigitValue(str[4]) << 4) | HexDigitValue(str[5]);
    const int a = (len == 8u) ? ((HexDigitValue(str[6]) << 4) | HexDigitValue(str[7])) : 255;

    out_rgba[0] = (float)r / 255.0f;
    out_rgba[1] = (float)g / 255.0f;
    out_rgba[2] = (float)b / 255.0f;
    out_rgba[3] = (float)a / 255.0f;
    return true;
}

void DrawCheckerRect(const hud_host_t *host, const hud_rect_t &r, int cell_px)
{
    if (!host || r.w <= 0 || r.h <= 0) return;
    const int cell = (cell_px >= 2) ? cell_px : 4;
    const float c0[4] = { 0.24f, 0.25f, 0.29f, 1.0f };
    const float c1[4] = { 0.42f, 0.44f, 0.49f, 1.0f };
    HudDrawRect(host, r.x, r.y, r.w, r.h, c0);
    for (int py = 0; py < r.h; py += cell) {
        const int row = py / cell;
        const int ch = (py + cell <= r.h) ? cell : (r.h - py);
        for (int px = ((row & 1) ? cell : 0); px < r.w; px += cell * 2) {
            const int cw = (px + cell <= r.w) ? cell : (r.w - px);
            HudDrawRect(host, r.x + px, r.y + py, cw, ch, c1);
        }
    }
}

void RenderDropdownPopup(hud_ui_ctx_t *ctx)
{
    hud_ui_dropdown_popup_t &dd = ctx->dropdown;
    if (!dd.open || dd.count <= 0) {
        dd.open = false;
        dd.scrollbar_dragging = false;
        s_dd_just_opened_id = 0;
        return;
    }

    const bool just_opened = (s_dd_just_opened_id != 0 && s_dd_just_opened_id == dd.id);
    s_dd_just_opened_id = 0;

    const float s = ctx->ui_scale;
    const int row_h = (int)std::lroundf(22.0f * s);
    const int max_visible = 10;
    const int vis_rows = (dd.count < max_visible) ? dd.count : max_visible;
    const bool has_sb = (dd.count > max_visible);
    const int max_scroll = has_sb ? (dd.count - vis_rows) : 0;

    // Keyboard navigation & commit / escape
    hud_ui_key_event_t fallback_ev;
    const hud_ui_key_event_t *evs = nullptr;
    int num_evs = 0;
    if (ctx->num_key_events > 0) {
        evs = ctx->key_events;
        num_evs = (ctx->num_key_events <= HUD_UI_MAX_KEY_EVENTS) ? ctx->num_key_events : HUD_UI_MAX_KEY_EVENTS;
    } else if (ctx->last_key != 0) {
        fallback_ev.key = ctx->last_key;
        fallback_ev.ctrl = ctx->ctrl_down;
        fallback_ev.shift = ctx->shift_down;
        evs = &fallback_ev;
        num_evs = 1;
    }

    bool nav_moved = false;
    for (int ei = 0; ei < num_evs; ++ei) {
        const int k = NormalizeKeypadKey(evs[ei].key);
        if (k == HUD_ED_KEY_ESCAPE) {
            dd.open = false;
            dd.scrollbar_dragging = false;
            ctx->any_control_interacted = true;
            return;
        } else if (k == HUD_ED_KEY_UPARROW) {
            if (dd.hovered_index < 0) {
                dd.hovered_index = (dd.selected >= 0) ? dd.selected : 0;
            } else if (dd.hovered_index > 0) {
                --dd.hovered_index;
            }
            nav_moved = true;
            ctx->any_control_interacted = true;
        } else if (k == HUD_ED_KEY_DOWNARROW) {
            if (dd.hovered_index < 0) {
                dd.hovered_index = (dd.selected >= 0) ? dd.selected : 0;
            } else if (dd.hovered_index + 1 < dd.count) {
                ++dd.hovered_index;
            }
            nav_moved = true;
            ctx->any_control_interacted = true;
        } else if (k == HUD_ED_KEY_PGUP) {
            if (dd.hovered_index < 0) {
                dd.hovered_index = (dd.selected >= 0) ? dd.selected : 0;
            }
            dd.hovered_index = ClampI(dd.hovered_index - vis_rows, 0, dd.count - 1);
            nav_moved = true;
            ctx->any_control_interacted = true;
        } else if (k == HUD_ED_KEY_PGDN) {
            if (dd.hovered_index < 0) {
                dd.hovered_index = (dd.selected >= 0) ? dd.selected : 0;
            }
            dd.hovered_index = ClampI(dd.hovered_index + vis_rows, 0, dd.count - 1);
            nav_moved = true;
            ctx->any_control_interacted = true;
        } else if (k == HUD_ED_KEY_HOME) {
            dd.hovered_index = 0;
            nav_moved = true;
            ctx->any_control_interacted = true;
        } else if (k == HUD_ED_KEY_END) {
            dd.hovered_index = dd.count - 1;
            nav_moved = true;
            ctx->any_control_interacted = true;
        } else if (k == HUD_ED_KEY_ENTER || k == HUD_ED_KEY_KP_ENTER) {
            const int chosen_idx = (dd.hovered_index >= 0 && dd.hovered_index < dd.count)
                                       ? dd.hovered_index
                                       : ((dd.selected >= 0 && dd.selected < dd.count) ? dd.selected : 0);
            dd.chosen_index = chosen_idx;
            dd.chosen_id = dd.id;
            dd.open = false;
            dd.scrollbar_dragging = false;
            ctx->any_control_interacted = true;
            return;
        }
    }

    if (nav_moved) {
        dd.hovered_index = ClampI(dd.hovered_index, 0, dd.count - 1);
        if (has_sb) {
            if (dd.hovered_index < dd.scroll) {
                dd.scroll = dd.hovered_index;
            } else if (dd.hovered_index >= dd.scroll + vis_rows) {
                dd.scroll = dd.hovered_index - vis_rows + 1;
            }
            dd.scroll = ClampI(dd.scroll, 0, max_scroll);
        }
    }

    int max_item_text_w = 0;
    for (int i = 0; i < dd.count; ++i) {
        if (dd.items[i] && dd.items[i][0] != '\0') {
            const int tw = MeasureTextWidth(ctx, dd.items[i], std::strlen(dd.items[i]));
            if (tw > max_item_text_w) {
                max_item_text_w = tw;
            }
        }
    }
    const int desired_w = max_item_text_w + (int)std::lroundf(24.0f * s) + (has_sb ? 12 : 0);
    const int raw_w = (dd.anchor_rect.w > desired_w) ? dd.anchor_rect.w : desired_w;
    const int min_w = (int)std::lroundf(120.0f * s);
    const int max_w = (ctx->vid_w > 8) ? (ctx->vid_w - 8) : min_w;
    const int popup_w = ClampI(raw_w, min_w, (max_w >= min_w) ? max_w : min_w);
    const int popup_h = vis_rows * row_h + 4;

    int px = dd.anchor_rect.x;
    int py = dd.anchor_rect.y + dd.anchor_rect.h + 1;
    if (py + popup_h > ctx->vid_h - 4) {
        py = dd.anchor_rect.y - popup_h - 1;
    }
    if (py < 4) py = 4;
    if (px + popup_w > ctx->vid_w - 4) {
        px = ctx->vid_w - popup_w - 4;
    }
    if (px < 4) px = 4;

    dd.popup_rect.x = px;
    dd.popup_rect.y = py;
    dd.popup_rect.w = popup_w;
    dd.popup_rect.h = popup_h;

    const bool over_popup = HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, dd.popup_rect);
    if (over_popup || dd.scrollbar_dragging) {
        ctx->pointer_over_ui = true;
        if (over_popup && ctx->wheel_delta != 0 && has_sb) {
            dd.scroll -= ctx->wheel_delta * 2;
            dd.scroll = ClampI(dd.scroll, 0, max_scroll);
        }
    }

    HudUiDrawChromeBox(ctx->host, dd.popup_rect, 3.0f * s, kColPopupBg, kColBorderFocus);

    const int rows_w = has_sb ? (popup_w - 12) : (popup_w - 4);
    const bool pointer_moved = (ctx->mouse_x != ctx->prev_mouse_x || ctx->mouse_y != ctx->prev_mouse_y);

    if (has_sb) {
        const int sb_vis_w = 6;
        const int sb_x = px + popup_w - sb_vis_w - 3;
        const int sb_y = py + 2;
        const int sb_h = popup_h - 4;
        const hud_rect_t sb_hit = { px + popup_w - 10, sb_y, 9, sb_h };

        const float ratio = ClampF((float)vis_rows / (float)dd.count, 0.1f, 1.0f);
        const int thumb_h = ClampI((int)std::lroundf(ratio * (float)sb_h), 14, sb_h);
        const float frac = (max_scroll > 0) ? ClampF((float)dd.scroll / (float)max_scroll, 0.0f, 1.0f) : 0.0f;
        const int thumb_range = (sb_h > thumb_h) ? (sb_h - thumb_h) : 1;
        int thumb_y = sb_y + (int)std::lroundf(frac * (float)(sb_h - thumb_h));
        const hud_rect_t thumb_hit = { sb_hit.x, thumb_y, sb_hit.w, thumb_h };

        const bool sb_hov = HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, sb_hit);
        const bool thumb_hov = sb_hov && HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, thumb_hit);

        if (!just_opened && sb_hov && ctx->mouse_pressed) {
            ctx->any_control_interacted = true;
            if (thumb_hov) {
                dd.scrollbar_dragging = true;
                dd.scrollbar_drag_offset_y = ctx->mouse_y - thumb_y;
            } else if (sb_h > thumb_h) {
                if (ctx->mouse_y < thumb_y) {
                    dd.scroll = ClampI(dd.scroll - vis_rows, 0, max_scroll);
                } else {
                    dd.scroll = ClampI(dd.scroll + vis_rows, 0, max_scroll);
                }
                const float new_frac = (max_scroll > 0) ? ClampF((float)dd.scroll / (float)max_scroll, 0.0f, 1.0f) : 0.0f;
                thumb_y = sb_y + (int)std::lroundf(new_frac * (float)(sb_h - thumb_h));
            }
        }

        if (dd.scrollbar_dragging) {
            ctx->pointer_over_ui = true;
            ctx->any_control_interacted = true;
            if (ctx->mouse_down && sb_h > thumb_h) {
                const int new_thumb_y = ClampI(ctx->mouse_y - dd.scrollbar_drag_offset_y,
                                               sb_y, sb_y + sb_h - thumb_h);
                const float new_frac = (float)(new_thumb_y - sb_y) / (float)thumb_range;
                dd.scroll = ClampI((int)std::lroundf(new_frac * (float)max_scroll), 0, max_scroll);
                thumb_y = new_thumb_y;
            }
            if (!ctx->mouse_down || ctx->mouse_released) {
                dd.scrollbar_dragging = false;
            }
        }

        const float track_col[4]      = { 0.078f, 0.071f, 0.098f, 0.85f };
        const float thumb_col_idle[4] = { 0.247f, 0.235f, 0.286f, 0.92f };
        const float thumb_col_hot[4]  = { 0.365f, 0.345f, 0.427f, 0.98f };
        const float thumb_col_drag[4] = { 0.486f, 0.463f, 0.569f, 1.00f };
        const float *tcol = dd.scrollbar_dragging ? thumb_col_drag : (sb_hov ? thumb_col_hot : thumb_col_idle);
        HudDrawRoundedRect(ctx->host, sb_x, sb_y, sb_vis_w, sb_h, 2.5f, track_col);
        HudDrawRoundedRect(ctx->host, sb_x, thumb_y, sb_vis_w, thumb_h, 2.5f, tcol);
    }

    for (int i = 0; i < vis_rows; ++i) {
        const int idx = dd.scroll + i;
        if (idx < 0 || idx >= dd.count) break;
        const hud_rect_t rr = { px + 2, py + 2 + i * row_h, rows_w, row_h };
        const bool hovered = HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, rr);
        if (pointer_moved && hovered) {
            dd.hovered_index = idx;
        }
        if (idx == dd.hovered_index) {
            HudDrawRoundedRect(ctx->host, rr.x, rr.y, rr.w, rr.h, 2.0f * s, kColCtrlActive);
        } else if (idx == dd.selected) {
            HudDrawRoundedRect(ctx->host, rr.x, rr.y, rr.w, rr.h, 2.0f * s, kColCtrlHover);
        }
        DrawClampedLabel(ctx, rr.x + 6, rr.y, rr.w - 12, rr.h, dd.items[idx],
                         (idx == dd.hovered_index) ? kColWhite : kColText);

        if (!just_opened && !dd.scrollbar_dragging && hovered && ctx->mouse_pressed) {
            dd.chosen_id = dd.id;
            dd.chosen_index = idx;
            dd.open = false;
            dd.scrollbar_dragging = false;
            ctx->any_control_interacted = true;
            return;
        }
    }

    if (!just_opened && !dd.scrollbar_dragging && ctx->mouse_pressed && !over_popup) {
        dd.open = false;
        dd.scrollbar_dragging = false;
        ctx->any_control_interacted = true;
    }
}

void DrawSvSquareSmooth(const hud_host_t *host, const hud_rect_t &sv_rect, float hue)
{
    const shader_s *white = (host && host->WhiteShader) ? host->WhiteShader() : nullptr;
    if (host && host->DrawPoly2D && white) {
        static const int kGrid = 8;
        static const int kStride = kGrid + 1; // 9 -> 81 verts
        float verts[81][4];
        float st[81][2];
        std::uint8_t colors[81][4];
        unsigned short elems[384]; // 8 * 8 * 6 = 384

        for (int gy = 0; gy <= kGrid; ++gy) {
            const float val = 1.0f - (float)gy / (float)kGrid;
            const float py = (float)sv_rect.y + ((float)gy / (float)kGrid) * (float)sv_rect.h;
            for (int gx = 0; gx <= kGrid; ++gx) {
                const float sat = (float)gx / (float)kGrid;
                const float px = (float)sv_rect.x + ((float)gx / (float)kGrid) * (float)sv_rect.w;
                const int idx = gy * kStride + gx;
                float r = 1.0f, g = 1.0f, b = 1.0f;
                HudHsvToRgb(hue, sat, val, &r, &g, &b);
                verts[idx][0] = px;
                verts[idx][1] = py;
                verts[idx][2] = 0.0f;
                verts[idx][3] = 1.0f;
                st[idx][0] = 0.5f;
                st[idx][1] = 0.5f;
                colors[idx][0] = FloatToByte(r);
                colors[idx][1] = FloatToByte(g);
                colors[idx][2] = FloatToByte(b);
                colors[idx][3] = 255;
            }
        }

        int e = 0;
        for (int gy = 0; gy < kGrid; ++gy) {
            for (int gx = 0; gx < kGrid; ++gx) {
                const unsigned short v00 = (unsigned short)(gy * kStride + gx);
                const unsigned short v10 = (unsigned short)(v00 + 1);
                const unsigned short v01 = (unsigned short)(v00 + kStride);
                const unsigned short v11 = (unsigned short)(v01 + 1);
                elems[e++] = v00;
                elems[e++] = v10;
                elems[e++] = v11;
                elems[e++] = v00;
                elems[e++] = v11;
                elems[e++] = v01;
            }
        }

        host->DrawPoly2D(81, verts, st, colors, 384, elems, white);
        return;
    }

    // Fallback when DrawPoly2D is unavailable
    const int grid = 16;
    for (int gy = 0; gy < grid; ++gy) {
        const float v = 1.0f - ((float)gy + 0.5f) / (float)grid;
        const int y0 = sv_rect.y + (gy * sv_rect.h) / grid;
        const int y1 = sv_rect.y + ((gy + 1) * sv_rect.h) / grid;
        for (int gx = 0; gx < grid; ++gx) {
            const float sat = ((float)gx + 0.5f) / (float)grid;
            const int x0 = sv_rect.x + (gx * sv_rect.w) / grid;
            const int x1 = sv_rect.x + ((gx + 1) * sv_rect.w) / grid;
            float c[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
            HudHsvToRgb(hue, sat, v, &c[0], &c[1], &c[2]);
            HudDrawRect(host, x0, y0, x1 - x0, y1 - y0, c);
        }
    }
}

void DrawHueStripSmooth(const hud_host_t *host, const hud_rect_t &hue_rect)
{
    const shader_s *white = (host && host->WhiteShader) ? host->WhiteShader() : nullptr;
    if (host && host->DrawPoly2D && white) {
        float verts[14][4];
        float st[14][2];
        std::uint8_t colors[14][4];
        unsigned short elems[36]; // 6 quads * 6 indices

        for (int i = 0; i <= 6; ++i) {
            const float h = (i == 6) ? 0.0f : (float)i * 60.0f;
            const float y = (float)hue_rect.y + ((float)i / 6.0f) * (float)hue_rect.h;
            float r = 1.0f, g = 0.0f, b = 0.0f;
            HudHsvToRgb(h, 1.0f, 1.0f, &r, &g, &b);
            const std::uint8_t br = FloatToByte(r);
            const std::uint8_t bg = FloatToByte(g);
            const std::uint8_t bb = FloatToByte(b);

            const int il = i * 2;
            const int ir = il + 1;
            verts[il][0] = (float)hue_rect.x;
            verts[il][1] = y;
            verts[il][2] = 0.0f;
            verts[il][3] = 1.0f;
            st[il][0] = 0.5f;
            st[il][1] = 0.5f;
            colors[il][0] = br;
            colors[il][1] = bg;
            colors[il][2] = bb;
            colors[il][3] = 255;

            verts[ir][0] = (float)(hue_rect.x + hue_rect.w);
            verts[ir][1] = y;
            verts[ir][2] = 0.0f;
            verts[ir][3] = 1.0f;
            st[ir][0] = 0.5f;
            st[ir][1] = 0.5f;
            colors[ir][0] = br;
            colors[ir][1] = bg;
            colors[ir][2] = bb;
            colors[ir][3] = 255;
        }

        int e = 0;
        for (int i = 0; i < 6; ++i) {
            const unsigned short tl = (unsigned short)(i * 2);
            const unsigned short tr = (unsigned short)(tl + 1);
            const unsigned short bl = (unsigned short)(tl + 2);
            const unsigned short br = (unsigned short)(tl + 3);
            elems[e++] = tl;
            elems[e++] = tr;
            elems[e++] = br;
            elems[e++] = tl;
            elems[e++] = br;
            elems[e++] = bl;
        }

        host->DrawPoly2D(14, verts, st, colors, 36, elems, white);
        return;
    }

    const int hsteps = 24;
    for (int i = 0; i < hsteps; ++i) {
        const float h = ((float)i + 0.5f) * (360.0f / (float)hsteps);
        const int y0 = hue_rect.y + (i * hue_rect.h) / hsteps;
        const int y1 = hue_rect.y + ((i + 1) * hue_rect.h) / hsteps;
        float c[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        HudHsvToRgb(h, 1.0f, 1.0f, &c[0], &c[1], &c[2]);
        HudDrawRect(host, hue_rect.x, y0, hue_rect.w, y1 - y0, c);
    }
}

void DrawAlphaStripSmooth(const hud_host_t *host, const hud_rect_t &alpha_rect, const float rgb[3])
{
    const int cell = (alpha_rect.w >= 10) ? (alpha_rect.w / 2) : 4;
    DrawCheckerRect(host, alpha_rect, cell);

    const shader_s *white = (host && host->WhiteShader) ? host->WhiteShader() : nullptr;
    if (host && host->DrawPoly2D && white) {
        const std::uint8_t br = FloatToByte(rgb[0]);
        const std::uint8_t bg = FloatToByte(rgb[1]);
        const std::uint8_t bb = FloatToByte(rgb[2]);
        const float x0 = (float)alpha_rect.x;
        const float x1 = (float)(alpha_rect.x + alpha_rect.w);
        const float y0 = (float)alpha_rect.y;
        const float y1 = (float)(alpha_rect.y + alpha_rect.h);

        const float verts[4][4] = {
            { x0, y0, 0.0f, 1.0f },
            { x1, y0, 0.0f, 1.0f },
            { x1, y1, 0.0f, 1.0f },
            { x0, y1, 0.0f, 1.0f }
        };
        const float st[4][2] = {
            { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }
        };
        const std::uint8_t colors[4][4] = {
            { br, bg, bb, 255 },
            { br, bg, bb, 255 },
            { br, bg, bb, 0 },
            { br, bg, bb, 0 }
        };
        static const unsigned short elems[6] = { 0, 1, 2, 0, 2, 3 };
        host->DrawPoly2D(4, verts, st, colors, 6, elems, white);
        return;
    }

    const int asteps = 16;
    for (int i = 0; i < asteps; ++i) {
        const float a = 1.0f - ((float)i + 0.5f) / (float)asteps;
        const int y0 = alpha_rect.y + (i * alpha_rect.h) / asteps;
        const int y1 = alpha_rect.y + ((i + 1) * alpha_rect.h) / asteps;
        const float fg[4] = { rgb[0], rgb[1], rgb[2], a };
        HudDrawRect(host, alpha_rect.x, y0, alpha_rect.w, y1 - y0, fg);
    }
}

void RenderColorPickerPopup(hud_ui_ctx_t *ctx)
{
    hud_ui_color_popup_t &cp = ctx->color_picker;
    if (!cp.open) {
        s_cp_just_opened_id = 0;
        return;
    }

    const bool just_opened = (s_cp_just_opened_id != 0 && s_cp_just_opened_id == cp.id);
    s_cp_just_opened_id = 0;

    struct PopupInternalGuard {
        hud_ui_ctx_t *c;
        bool prev;
        explicit PopupInternalGuard(hud_ui_ctx_t *ctx_in) : c(ctx_in), prev(ctx_in->popup_internal) {
            c->popup_internal = true;
        }
        ~PopupInternalGuard() {
            c->popup_internal = prev;
        }
    } guard(ctx);

    const float s = ctx->ui_scale;
    const int pad = (int)std::lroundf(8.0f * s);
    const int gap = (int)std::lroundf(6.0f * s);
    const int sv_size = (int)std::lroundf(152.0f * s);
    const int bar_w = (int)std::lroundf(18.0f * s);
    const int row_h = (int)std::lroundf(20.0f * s);
    const int swatch_sz = (int)std::lroundf(18.0f * s);
    const int swatch_gap = (int)std::lroundf(4.0f * s);
    const int popup_w = pad * 2 + sv_size + gap + bar_w + gap + bar_w;
    const int popup_h = pad * 2 + sv_size + gap +
                        (row_h + gap) * 4 +
                        (row_h + gap) +
                        (swatch_sz * 2 + swatch_gap + gap) +
                        (int)std::lroundf(24.0f * s);

    int px = cp.anchor_rect.x;
    int py = cp.anchor_rect.y + cp.anchor_rect.h + 2;
    if (px + popup_w > ctx->vid_w - 4) px = ctx->vid_w - popup_w - 4;
    if (py + popup_h > ctx->vid_h - 4) py = cp.anchor_rect.y - popup_h - 2;
    if (px < 4) px = 4;
    if (py < 4) py = 4;

    cp.popup_rect.x = px;
    cp.popup_rect.y = py;
    cp.popup_rect.w = popup_w;
    cp.popup_rect.h = popup_h;

    const bool over_popup = HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, cp.popup_rect);
    if (over_popup || cp.dragging_sv || cp.dragging_hue || cp.dragging_alpha) {
        ctx->pointer_over_ui = true;
    }

    HudUiDrawChromeBox(ctx->host, cp.popup_rect, 4.0f * s, kColPopupBg, kColBorderFocus);

    const hud_rect_t sv_rect    = { px + pad, py + pad, sv_size, sv_size };
    const hud_rect_t hue_rect   = { sv_rect.x + sv_size + gap, py + pad, bar_w, sv_size };
    const hud_rect_t alpha_rect = { hue_rect.x + bar_w + gap, py + pad, bar_w, sv_size };

    // Smooth SV, Hue, Alpha rendering via DrawPoly2D
    DrawSvSquareSmooth(ctx->host, sv_rect, cp.hue);
    HudDrawBorder(ctx->host, sv_rect.x, sv_rect.y, sv_rect.w, sv_rect.h, 1, kColCtrlBorder);

    DrawHueStripSmooth(ctx->host, hue_rect);
    HudDrawBorder(ctx->host, hue_rect.x, hue_rect.y, hue_rect.w, hue_rect.h, 1, kColCtrlBorder);

    DrawAlphaStripSmooth(ctx->host, alpha_rect, cp.rgba);
    HudDrawBorder(ctx->host, alpha_rect.x, alpha_rect.y, alpha_rect.w, alpha_rect.h, 1, kColCtrlBorder);

    // Handle mouse dragging on SV / Hue / Alpha
    if (!just_opened && ctx->mouse_pressed) {
        if (HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, sv_rect)) {
            cp.dragging_sv = true;
            ctx->any_control_interacted = true;
        } else if (HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, hue_rect)) {
            cp.dragging_hue = true;
            ctx->any_control_interacted = true;
        } else if (HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, alpha_rect)) {
            cp.dragging_alpha = true;
            ctx->any_control_interacted = true;
        }
    }

    if (cp.dragging_sv) {
        cp.sat = ClampF((float)(ctx->mouse_x - sv_rect.x) / (float)sv_rect.w, 0.0f, 1.0f);
        cp.val = 1.0f - ClampF((float)(ctx->mouse_y - sv_rect.y) / (float)sv_rect.h, 0.0f, 1.0f);
        HudHsvToRgb(cp.hue, cp.sat, cp.val, &cp.rgba[0], &cp.rgba[1], &cp.rgba[2]);
        FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
        SyncColorPickerTarget(cp);
        cp.changed_this_frame = true;
    }
    if (cp.dragging_hue) {
        cp.hue = ClampF((float)(ctx->mouse_y - hue_rect.y) / (float)hue_rect.h, 0.0f, 0.999f) * 360.0f;
        HudHsvToRgb(cp.hue, cp.sat, cp.val, &cp.rgba[0], &cp.rgba[1], &cp.rgba[2]);
        FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
        SyncColorPickerTarget(cp);
        cp.changed_this_frame = true;
    }
    if (cp.dragging_alpha) {
        cp.alpha = 1.0f - ClampF((float)(ctx->mouse_y - alpha_rect.y) / (float)alpha_rect.h, 0.0f, 1.0f);
        cp.rgba[3] = cp.alpha;
        FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
        SyncColorPickerTarget(cp);
        cp.changed_this_frame = true;
    }

    if (ctx->mouse_released) {
        if (cp.dragging_sv || cp.dragging_hue || cp.dragging_alpha) {
            cp.dragging_sv = false;
            cp.dragging_hue = false;
            cp.dragging_alpha = false;
        }
    }

    // Markers on SV, Hue, Alpha
    const int sv_mx = sv_rect.x + (int)std::lroundf(cp.sat * (float)sv_rect.w);
    const int sv_my = sv_rect.y + (int)std::lroundf((1.0f - cp.val) * (float)sv_rect.h);
    HudDrawBorder(ctx->host, sv_mx - 4, sv_my - 4, 8, 8, 1, kColBlack);
    HudDrawBorder(ctx->host, sv_mx - 3, sv_my - 3, 6, 6, 1, kColWhite);

    const int hue_my = hue_rect.y + (int)std::lroundf((cp.hue / 360.0f) * (float)hue_rect.h);
    HudDrawRect(ctx->host, hue_rect.x - 1, hue_my - 1, hue_rect.w + 2, 3, kColWhite);

    const int alp_my = alpha_rect.y + (int)std::lroundf((1.0f - cp.alpha) * (float)alpha_rect.h);
    HudDrawRect(ctx->host, alpha_rect.x - 1, alp_my - 1, alpha_rect.w + 2, 3, kColWhite);

    // High-contrast RGBA bars (dark track + thin colored accent underline + shadowed bright label)
    const char *chan_labels[4] = { "R", "G", "B", "A" };
    const float chan_cols[4][4] = {
        { 0.94f, 0.28f, 0.28f, 1.0f },
        { 0.26f, 0.88f, 0.40f, 1.0f },
        { 0.28f, 0.60f, 0.98f, 1.0f },
        { 0.82f, 0.85f, 0.90f, 1.0f }
    };
    int cur_y = sv_rect.y + sv_rect.h + gap;
    const int bar_area_w = popup_w - pad * 2;
    const int accent_h = ClampI((int)std::lroundf(3.0f * s), 2, 4);

    for (int ch = 0; ch < 4; ++ch) {
        const hud_rect_t rr = { px + pad, cur_y, bar_area_w, row_h };
        const std::uint32_t cid = HudUiHashIdIdx("cp_rgba", ch);
        const bool hovered = HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, rr);
        if (!just_opened && hovered && ctx->mouse_pressed) {
            ctx->active_id = cid;
            ctx->any_control_interacted = true;
        }
        if (ctx->active_id == cid && ctx->mouse_down) {
            ctx->pointer_over_ui = true;
            const float t = ClampF((float)(ctx->mouse_x - rr.x) / (float)(rr.w > 1 ? rr.w : 1), 0.0f, 1.0f);
            cp.rgba[ch] = t;
            if (ch < 3) {
                HudRgbToHsv(cp.rgba[0], cp.rgba[1], cp.rgba[2], &cp.hue, &cp.sat, &cp.val);
            } else {
                cp.alpha = t;
            }
            FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
            SyncColorPickerTarget(cp);
            cp.changed_this_frame = true;
        }
        if (ctx->active_id == cid && ctx->mouse_released) {
            ctx->active_id = 0;
        }

        HudUiDrawChromeBox(ctx->host, rr, 3.0f * s, kColTrackDark,
                           (ctx->active_id == cid || hovered) ? kColBorderFocus : kColCtrlBorder);
        const int fill_w = (int)std::lroundf(ClampF(cp.rgba[ch], 0.0f, 1.0f) * (float)(rr.w - 2));
        if (fill_w > 0) {
            HudDrawRect(ctx->host, rr.x + 1, rr.y + rr.h - 1 - accent_h, fill_w, accent_h, chan_cols[ch]);
        }
        char val_str[32];
        const int byte_v = (int)FloatToByte(cp.rgba[ch]);
        std::snprintf(val_str, sizeof(val_str), "%s: %.2f (%d)", chan_labels[ch], (double)cp.rgba[ch], byte_v);
        DrawClampedLabel(ctx, rr.x + 6, rr.y, rr.w - 12, rr.h - 2, val_str, kColTextBright, false, true);
        cur_y += row_h + gap;
    }

    // Editable #RRGGBBAA Hex input (rendered BEFORE Escape check so focused Hex consumes Escape first)
    const hud_rect_t hex_r = { px + pad, cur_y, bar_area_w, row_h };
    const std::uint32_t hex_id = HudUiHashId("cp_hex_input");
    const bool hex_was_focused = (ctx->focus_text_id == hex_id);
    if (cp.hex_buf[0] == '\0') {
        FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
    }
    bool hex_committed = false;
    bool hex_enter = false;
    HudUiTextInput(ctx, hex_id, hex_r, "Hex", cp.hex_buf, sizeof(cp.hex_buf),
                   &hex_committed, &hex_enter);
    if (hex_committed || hex_enter) {
        if (cp.changed_this_frame) {
            FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
        } else {
            float parsed_rgba[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
            if (ParseColorHex(cp.hex_buf, parsed_rgba)) {
                for (int i = 0; i < 4; ++i) {
                    cp.rgba[i] = parsed_rgba[i];
                }
                HudRgbToHsv(cp.rgba[0], cp.rgba[1], cp.rgba[2], &cp.hue, &cp.sat, &cp.val);
                cp.alpha = cp.rgba[3];
                FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
                SyncColorPickerTarget(cp);
                cp.changed_this_frame = true;
            } else {
                FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
            }
        }
    }
    cur_y += row_h + gap;

    // 10 Warfork quick swatches (2 rows of 5)
    static const float kWarforkSwatches[10][4] = {
        { 1.0f, 1.0f, 1.0f, 1.0f }, // White
        { 0.0f, 0.0f, 0.0f, 1.0f }, // Black
        { 1.0f, 0.2f, 0.2f, 1.0f }, // Alpha Red
        { 0.2f, 0.5f, 1.0f, 1.0f }, // Beta Blue
        { 1.0f, 0.0f, 0.0f, 1.0f }, // RA Red
        { 1.0f, 1.0f, 0.0f, 1.0f }, // YA Yellow
        { 0.0f, 1.0f, 0.0f, 1.0f }, // GA Green
        { 1.0f, 0.0f, 1.0f, 1.0f }, // Mega Magenta
        { 1.0f, 0.5f, 0.0f, 1.0f }, // Quad Orange
        { 0.0f, 1.0f, 1.0f, 1.0f }  // Warshell Cyan
    };
    const int sw_cols = 5;
    const int sw_w = (bar_area_w - swatch_gap * (sw_cols - 1)) / sw_cols;
    for (int i = 0; i < 10; ++i) {
        const int row = i / sw_cols;
        const int col = i % sw_cols;
        const hud_rect_t sr = {
            px + pad + col * (sw_w + swatch_gap),
            cur_y + row * (swatch_sz + swatch_gap),
            sw_w,
            swatch_sz
        };
        const bool sw_hov = HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, sr);
        HudDrawRect(ctx->host, sr.x + 1, sr.y + 1, sr.w - 2, sr.h - 2, kWarforkSwatches[i]);
        HudDrawBorder(ctx->host, sr.x, sr.y, sr.w, sr.h, 1, sw_hov ? kColBorderFocus : kColCtrlBorder);
        if (!just_opened && sw_hov && ctx->mouse_pressed) {
            for (int k = 0; k < 4; ++k) {
                cp.rgba[k] = kWarforkSwatches[i][k];
            }
            HudRgbToHsv(cp.rgba[0], cp.rgba[1], cp.rgba[2], &cp.hue, &cp.sat, &cp.val);
            cp.alpha = cp.rgba[3];
            FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
            SyncColorPickerTarget(cp);
            cp.changed_this_frame = true;
            ctx->any_control_interacted = true;
        }
    }
    cur_y += swatch_sz * 2 + swatch_gap + gap;

    // Bottom row: Before/After split preview + Cancel + Done
    const int btn_h = (int)std::lroundf(22.0f * s);
    const int cancel_w = (int)std::lroundf(54.0f * s);
    const int done_w = (int)std::lroundf(48.0f * s);
    const int prev_w = bar_area_w - cancel_w - done_w - gap * 2;
    const hud_rect_t prev_r   = { px + pad, cur_y, prev_w, btn_h };
    const hud_rect_t cancel_r = { prev_r.x + prev_r.w + gap, cur_y, cancel_w, btn_h };
    const hud_rect_t done_r   = { cancel_r.x + cancel_r.w + gap, cur_y, done_w, btn_h };

    // Before (left half) / After (right half) over checkerboard
    const int half_w = prev_r.w / 2;
    const hud_rect_t before_r = { prev_r.x + 1, prev_r.y + 1, half_w - 1, prev_r.h - 2 };
    const hud_rect_t after_r  = { prev_r.x + half_w, prev_r.y + 1, prev_r.w - half_w - 1, prev_r.h - 2 };
    DrawCheckerRect(ctx->host, { prev_r.x + 1, prev_r.y + 1, prev_r.w - 2, prev_r.h - 2 }, 4);
    HudDrawRect(ctx->host, before_r.x, before_r.y, before_r.w, before_r.h, cp.initial_rgba);
    HudDrawRect(ctx->host, after_r.x, after_r.y, after_r.w, after_r.h, cp.rgba);
    HudDrawRect(ctx->host, prev_r.x + half_w, prev_r.y + 1, 1, prev_r.h - 2, kColBlack);
    const bool before_hov = HudUiPointInRect(ctx->mouse_x, ctx->mouse_y, before_r);
    HudDrawBorder(ctx->host, prev_r.x, prev_r.y, prev_r.w, prev_r.h, 1,
                  before_hov ? kColBorderFocus : kColCtrlBorder);
    if (!just_opened && before_hov && ctx->mouse_pressed) {
        for (int i = 0; i < 4; ++i) {
            cp.rgba[i] = cp.initial_rgba[i];
        }
        HudRgbToHsv(cp.rgba[0], cp.rgba[1], cp.rgba[2], &cp.hue, &cp.sat, &cp.val);
        cp.alpha = cp.rgba[3];
        FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
        SyncColorPickerTarget(cp);
        cp.changed_this_frame = true;
        ctx->any_control_interacted = true;
    }

    const bool cancel_clicked = HudUiButton(ctx, HudUiHashId("cp_cancel"), cancel_r, "Cancel", false, true);
    const bool done_clicked   = HudUiButton(ctx, HudUiHashId("cp_done"), done_r, "Done", true, true);
    const bool escape_cancel  = (!hex_was_focused && HasKeyInFrame(ctx, HUD_ED_KEY_ESCAPE));

    if (cancel_clicked || escape_cancel) {
        for (int i = 0; i < 4; ++i) {
            cp.rgba[i] = cp.initial_rgba[i];
        }
        SyncColorPickerTarget(cp);
        HudRgbToHsv(cp.rgba[0], cp.rgba[1], cp.rgba[2], &cp.hue, &cp.sat, &cp.val);
        cp.alpha = cp.rgba[3];
        FormatColorHex(cp.rgba, cp.hex_buf, sizeof(cp.hex_buf));
        cp.changed_this_frame = true;
        cp.finished_this_frame = false;
        cp.finished_id = 0;
        cp.target_rgba = nullptr;
        cp.dragging_sv = false;
        cp.dragging_hue = false;
        cp.dragging_alpha = false;
        cp.open = false;
        ctx->any_control_interacted = true;
        return;
    }

    if (done_clicked || (!just_opened && ctx->mouse_pressed && !over_popup)) {
        SyncColorPickerTarget(cp);
        bool any_diff = false;
        for (int i = 0; i < 4; ++i) {
            if (std::fabs(cp.rgba[i] - cp.initial_rgba[i]) > 1e-5f) {
                any_diff = true;
                break;
            }
        }
        if (any_diff) {
            cp.finished_this_frame = true;
            cp.finished_id = cp.id;
        } else {
            cp.finished_this_frame = false;
            cp.finished_id = 0;
        }
        cp.target_rgba = nullptr;
        cp.dragging_sv = false;
        cp.dragging_hue = false;
        cp.dragging_alpha = false;
        cp.open = false;
        ctx->any_control_interacted = true;
        return;
    }
}

void RenderTooltip(hud_ui_ctx_t *ctx)
{
    if (!ctx || !ctx->host || !ctx->tooltip_active || ctx->tooltip_text[0] == '\0' || HudUiHasOpenPopup(ctx)) {
        return;
    }
    const float s = ctx->ui_scale;
    const int pad_x = (int)std::lroundf(8.0f * s);
    const int pad_y = (int)std::lroundf(4.0f * s);
    const int fh = (ctx->font_h > 0) ? ctx->font_h : 12;
    const int text_w = MeasureTextWidth(ctx, ctx->tooltip_text, std::strlen(ctx->tooltip_text));
    const int tip_w = ClampI(text_w + pad_x * 2, 32, ctx->vid_w - 8);
    const int tip_h = fh + pad_y * 2;

    int tx = ctx->mouse_x + (int)std::lroundf(12.0f * s);
    int ty = ctx->mouse_y + (int)std::lroundf(18.0f * s);
    if (tx + tip_w > ctx->vid_w - 4) {
        tx = ctx->vid_w - tip_w - 4;
    }
    if (tx < 4) tx = 4;
    if (ty + tip_h > ctx->vid_h - 4) {
        ty = ctx->mouse_y - tip_h - (int)std::lroundf(8.0f * s);
    }
    if (ty < 4) ty = 4;

    const hud_rect_t tr = { tx, ty, tip_w, tip_h };
    HudUiDrawChromeBox(ctx->host, tr, 3.0f * s, kColTooltipBg, kColBorderFocus);
    DrawClampedLabel(ctx, tx + pad_x, ty, tip_w - pad_x * 2, tip_h, ctx->tooltip_text, kColTextBright);
}

} // namespace

void HudUiInit(hud_ui_ctx_t *ctx, const hud_host_t *host)
{
    s_dd_just_opened_id = 0;
    s_cp_just_opened_id = 0;
    s_pending_focus_id = 0;
    s_pending_focus_select_all = false;
    s_pending_focus_armed = false;
    s_pending_focus_mouse_x = 0;
    std::memset(s_scroll_clip_stack, 0, sizeof(s_scroll_clip_stack));
    if (!ctx) return;
    std::memset(ctx, 0, sizeof(*ctx));
    ctx->host = host;
    ctx->ui_scale = 1.0f;
}

void HudUiBeginFrame(hud_ui_ctx_t *ctx, int vid_w, int vid_h, unsigned int time_ms,
                     qfontface_s *font, qfontface_s *font_bold)
{
    if (!ctx) return;
    ctx->vid_w = (vid_w > 0) ? vid_w : 1280;
    ctx->vid_h = (vid_h > 0) ? vid_h : 720;
    ctx->ui_scale = ClampF((float)ctx->vid_h / 1080.0f, 0.78f, 1.85f);
    ctx->time_ms = time_ms;
    ctx->font = font;
    ctx->font_bold = font_bold ? font_bold : font;
    ctx->font_h = (ctx->host && ctx->host->FontHeight && ctx->font)
                      ? (int)ctx->host->FontHeight(ctx->font)
                      : (int)std::lroundf(14.0f * ctx->ui_scale);
    if (ctx->font_h < 8) ctx->font_h = 8;

    ctx->hot_id = 0;
    ctx->pointer_over_ui = false;
    ctx->any_control_interacted = false;
    ctx->focus_text_alive = false;
    ctx->hover_drag_float = false;
    ctx->popup_internal = false;
    ctx->scroll_depth = 0;
    std::memset(s_scroll_clip_stack, 0, sizeof(s_scroll_clip_stack));
    ctx->wheel_consumed = false;
    ctx->tooltip_active = false;
    ctx->tooltip_text[0] = '\0';
}

void HudUiEndFrame(hud_ui_ctx_t *ctx)
{
    if (!ctx) return;

    // Reset per-frame popup finished flags before rendering popups for this frame
    ctx->color_picker.changed_this_frame = false;
    ctx->color_picker.finished_this_frame = false;
    ctx->color_picker.finished_id = 0;

    if (ctx->dropdown.open) {
        RenderDropdownPopup(ctx);
    }
    if (ctx->color_picker.open) {
        RenderColorPickerPopup(ctx);
    }

    RenderTooltip(ctx);

    // Clear orphaned focus from collapsed/hidden controls
    if (ctx->focus_text_id != 0 && !ctx->focus_text_alive) {
        ctx->focus_text_id = 0;
        ctx->edit_select_all = false;
        ctx->edit_scroll_x = 0;
    }

    if (s_pending_focus_id != 0) {
        if (ctx->focus_text_id != 0 || s_pending_focus_armed) {
            s_pending_focus_id = 0;
            s_pending_focus_select_all = false;
            s_pending_focus_armed = false;
            ctx->pending_text_focus = false;
        } else {
            s_pending_focus_armed = true;
            ctx->pending_text_focus = true;
        }
    } else {
        ctx->pending_text_focus = false;
    }

    if (ctx->mouse_released && ctx->active_id != 0) {
        ctx->active_id = 0;
    }
    if (!ctx->mouse_down || ctx->mouse_released) {
        ctx->scrollbar_drag_id = 0;
    }

    ctx->prev_mouse_x = ctx->mouse_x;
    ctx->prev_mouse_y = ctx->mouse_y;
    ctx->mouse_pressed = false;
    ctx->mouse_released = false;
    ctx->mouse_dblclick = false;
    ctx->rmouse_pressed = false;
    ctx->wheel_delta = 0;
    ctx->last_key = 0;
    ctx->num_key_events = 0;
    ctx->num_typed_chars = 0;
}

void HudUiClosePopups(hud_ui_ctx_t *ctx)
{
    s_dd_just_opened_id = 0;
    s_cp_just_opened_id = 0;
    if (!ctx) return;
    ctx->dropdown.open = false;
    ctx->dropdown.scrollbar_dragging = false;
    ctx->color_picker.open = false;
    ctx->color_picker.target_rgba = nullptr;
    ctx->color_picker.dragging_sv = false;
    ctx->color_picker.dragging_hue = false;
    ctx->color_picker.dragging_alpha = false;
    ctx->popup_internal = false;
}

bool HudUiHasOpenPopup(const hud_ui_ctx_t *ctx)
{
    return ctx && (ctx->dropdown.open || ctx->color_picker.open);
}

bool HudUiHasTextFocus(const hud_ui_ctx_t *ctx)
{
    return ctx && (ctx->focus_text_id != 0 || ctx->pending_text_focus);
}

void HudUiPushKeyEvent(hud_ui_ctx_t *ctx, int key, bool ctrl, bool shift)
{
    if (!ctx || key == 0) return;
    ctx->last_key = key;
    if (ctx->num_key_events >= 0 && ctx->num_key_events < HUD_UI_MAX_KEY_EVENTS) {
        ctx->key_events[ctx->num_key_events].key = key;
        ctx->key_events[ctx->num_key_events].ctrl = ctrl;
        ctx->key_events[ctx->num_key_events].shift = shift;
        ++ctx->num_key_events;
    }
}

bool HudUiPointInRect(int px, int py, const hud_rect_t &r)
{
    return px >= r.x && py >= r.y && px < (r.x + r.w) && py < (r.y + r.h);
}

std::uint32_t HudUiHashId(const char *str)
{
    std::uint32_t h = 2166136261u;
    if (str) {
        for (const unsigned char *p = (const unsigned char *)str; *p != 0; ++p) {
            h ^= (std::uint32_t)(*p);
            h *= 16777619u;
        }
    }
    return (h == 0) ? 1u : h;
}

std::uint32_t HudUiHashIdIdx(const char *str, int idx)
{
    std::uint32_t h = HudUiHashId(str);
    h ^= (std::uint32_t)(idx + 0x9e3779b9u);
    h *= 16777619u;
    return (h == 0) ? 1u : h;
}

void HudUiDrawMicroIcon(const hud_host_t *host, hud_ui_icon_t icon,
                        const hud_rect_t &r, const float color[4])
{
    if (!host || !color || color[3] <= 0.0f || r.w <= 0 || r.h <= 0) {
        return;
    }
    const float cx = (float)r.x + (float)r.w * 0.5f;
    const float cy = (float)r.y + (float)r.h * 0.5f;
    const float dim = (float)((r.w < r.h) ? r.w : r.h);
    const float s = dim * 0.34f;
    const float t = ClampF(dim * 0.11f, 1.3f, 2.2f);

    switch (icon) {
    case HUD_UI_ICON_CHEVRON_DOWN:
        HudDrawLine(host, cx - s * 0.95f, cy - s * 0.35f, cx, cy + s * 0.55f, t, color);
        HudDrawLine(host, cx, cy + s * 0.55f, cx + s * 0.95f, cy - s * 0.35f, t, color);
        break;

    case HUD_UI_ICON_CHEVRON_RIGHT:
        HudDrawLine(host, cx - s * 0.35f, cy - s * 0.95f, cx + s * 0.55f, cy, t, color);
        HudDrawLine(host, cx + s * 0.55f, cy, cx - s * 0.35f, cy + s * 0.95f, t, color);
        break;

    case HUD_UI_ICON_EYE_OPEN:
    case HUD_UI_ICON_EYE_CLOSED: {
        // Almond eye contour
        HudDrawLine(host, cx - s * 1.1f, cy, cx - s * 0.45f, cy - s * 0.65f, t * 0.9f, color);
        HudDrawLine(host, cx - s * 0.45f, cy - s * 0.65f, cx + s * 0.45f, cy - s * 0.65f, t * 0.9f, color);
        HudDrawLine(host, cx + s * 0.45f, cy - s * 0.65f, cx + s * 1.1f, cy, t * 0.9f, color);
        HudDrawLine(host, cx - s * 1.1f, cy, cx - s * 0.45f, cy + s * 0.65f, t * 0.9f, color);
        HudDrawLine(host, cx - s * 0.45f, cy + s * 0.65f, cx + s * 0.45f, cy + s * 0.65f, t * 0.9f, color);
        HudDrawLine(host, cx + s * 0.45f, cy + s * 0.65f, cx + s * 1.1f, cy, t * 0.9f, color);
        // Pupil
        const int pr = ClampI((int)std::lroundf(s * 0.48f), 2, 6);
        HudDrawRoundedRect(host, (int)std::lroundf(cx) - pr / 2, (int)std::lroundf(cy) - pr / 2,
                           pr, pr, (float)pr * 0.5f, color);
        if (icon == HUD_UI_ICON_EYE_CLOSED) {
            HudDrawLine(host, cx - s * 0.95f, cy + s * 0.85f, cx + s * 0.95f, cy - s * 0.85f, t * 1.05f, color);
        }
        break;
    }

    case HUD_UI_ICON_LOCK_CLOSED: {
        const int bw = ClampI((int)std::lroundf(s * 1.6f), 4, r.w);
        const int bh = ClampI((int)std::lroundf(s * 1.25f), 4, r.h);
        const int bx = (int)std::lroundf(cx) - bw / 2;
        const int by = (int)std::lroundf(cy - s * 0.05f);
        HudDrawRoundedRect(host, bx, by, bw, bh, 1.5f, color);
        // Closed shackle arch
        const float sw = s * 0.48f;
        const float sy_top = cy - s * 0.95f;
        HudDrawLine(host, cx - sw, (float)by, cx - sw, sy_top + sw * 0.4f, t * 0.9f, color);
        HudDrawLine(host, cx - sw, sy_top + sw * 0.4f, cx + sw, sy_top + sw * 0.4f, t * 0.9f, color);
        HudDrawLine(host, cx + sw, sy_top + sw * 0.4f, cx + sw, (float)by, t * 0.9f, color);
        break;
    }

    case HUD_UI_ICON_LOCK_OPEN: {
        const int bw = ClampI((int)std::lroundf(s * 1.6f), 4, r.w);
        const int bh = ClampI((int)std::lroundf(s * 1.25f), 4, r.h);
        const int bx = (int)std::lroundf(cx - s * 0.15f) - bw / 2;
        const int by = (int)std::lroundf(cy);
        HudDrawRoundedRect(host, bx, by, bw, bh, 1.5f, color);
        // Open shackle shifted right
        const float sx0 = cx - s * 0.15f + s * 0.30f;
        const float sx1 = sx0 + s * 0.70f;
        const float sy_top = cy - s * 0.95f;
        HudDrawLine(host, sx0, (float)by, sx0, sy_top, t * 0.9f, color);
        HudDrawLine(host, sx0, sy_top, sx1, sy_top, t * 0.9f, color);
        HudDrawLine(host, sx1, sy_top, sx1, sy_top + s * 0.45f, t * 0.9f, color);
        break;
    }

    case HUD_UI_ICON_UNDO:
        HudDrawLine(host, cx - s * 0.85f, cy - s * 0.25f, cx + s * 0.55f, cy - s * 0.25f, t, color);
        HudDrawLine(host, cx + s * 0.55f, cy - s * 0.25f, cx + s * 0.85f, cy + s * 0.20f, t, color);
        HudDrawLine(host, cx + s * 0.85f, cy + s * 0.20f, cx + s * 0.45f, cy + s * 0.65f, t, color);
        HudDrawLine(host, cx + s * 0.45f, cy + s * 0.65f, cx - s * 0.25f, cy + s * 0.65f, t, color);
        HudDrawLine(host, cx - s * 0.85f, cy - s * 0.25f, cx - s * 0.25f, cy - s * 0.75f, t, color);
        HudDrawLine(host, cx - s * 0.85f, cy - s * 0.25f, cx - s * 0.25f, cy + s * 0.25f, t, color);
        break;

    case HUD_UI_ICON_REDO:
        HudDrawLine(host, cx + s * 0.85f, cy - s * 0.25f, cx - s * 0.55f, cy - s * 0.25f, t, color);
        HudDrawLine(host, cx - s * 0.55f, cy - s * 0.25f, cx - s * 0.85f, cy + s * 0.20f, t, color);
        HudDrawLine(host, cx - s * 0.85f, cy + s * 0.20f, cx - s * 0.45f, cy + s * 0.65f, t, color);
        HudDrawLine(host, cx - s * 0.45f, cy + s * 0.65f, cx + s * 0.25f, cy + s * 0.65f, t, color);
        HudDrawLine(host, cx + s * 0.85f, cy - s * 0.25f, cx + s * 0.25f, cy - s * 0.75f, t, color);
        HudDrawLine(host, cx + s * 0.85f, cy - s * 0.25f, cx + s * 0.25f, cy + s * 0.25f, t, color);
        break;

    case HUD_UI_ICON_TRASH:
        // Handle & lid
        HudDrawLine(host, cx - s * 0.35f, cy - s * 0.90f, cx + s * 0.35f, cy - s * 0.90f, t * 0.9f, color);
        HudDrawLine(host, cx - s * 0.95f, cy - s * 0.60f, cx + s * 0.95f, cy - s * 0.60f, t, color);
        // Bin outline
        HudDrawLine(host, cx - s * 0.65f, cy - s * 0.55f, cx - s * 0.50f, cy + s * 0.90f, t * 0.9f, color);
        HudDrawLine(host, cx + s * 0.65f, cy - s * 0.55f, cx + s * 0.50f, cy + s * 0.90f, t * 0.9f, color);
        HudDrawLine(host, cx - s * 0.50f, cy + s * 0.90f, cx + s * 0.50f, cy + s * 0.90f, t * 0.9f, color);
        // Inner ribs
        HudDrawLine(host, cx - s * 0.20f, cy - s * 0.25f, cx - s * 0.16f, cy + s * 0.60f, t * 0.8f, color);
        HudDrawLine(host, cx + s * 0.20f, cy - s * 0.25f, cx + s * 0.16f, cy + s * 0.60f, t * 0.8f, color);
        break;

    case HUD_UI_ICON_DUPLICATE: {
        // Back square (top-left)
        const float bx0 = cx - s * 0.85f, by0 = cy - s * 0.85f;
        const float bx1 = cx + s * 0.25f, by1 = cy + s * 0.25f;
        HudDrawLine(host, bx0, by0, bx1, by0, t * 0.85f, color);
        HudDrawLine(host, bx0, by0, bx0, by1, t * 0.85f, color);
        // Front square (bottom-right)
        const float fx0 = cx - s * 0.25f, fy0 = cy - s * 0.25f;
        const float fx1 = cx + s * 0.85f, fy1 = cy + s * 0.85f;
        HudDrawLine(host, fx0, fy0, fx1, fy0, t * 0.9f, color);
        HudDrawLine(host, fx1, fy0, fx1, fy1, t * 0.9f, color);
        HudDrawLine(host, fx1, fy1, fx0, fy1, t * 0.9f, color);
        HudDrawLine(host, fx0, fy1, fx0, fy0, t * 0.9f, color);
        break;
    }

    case HUD_UI_ICON_UP:
        HudDrawLine(host, cx - s * 0.80f, cy + s * 0.35f, cx, cy - s * 0.55f, t, color);
        HudDrawLine(host, cx, cy - s * 0.55f, cx + s * 0.80f, cy + s * 0.35f, t, color);
        break;

    case HUD_UI_ICON_DOWN:
        HudDrawLine(host, cx - s * 0.80f, cy - s * 0.35f, cx, cy + s * 0.55f, t, color);
        HudDrawLine(host, cx, cy + s * 0.55f, cx + s * 0.80f, cy - s * 0.35f, t, color);
        break;

    case HUD_UI_ICON_HELP: {
        // Crisp '?' curve + dot
        HudDrawLine(host, cx - s * 0.45f, cy - s * 0.55f, cx - s * 0.10f, cy - s * 0.85f, t, color);
        HudDrawLine(host, cx - s * 0.10f, cy - s * 0.85f, cx + s * 0.35f, cy - s * 0.85f, t, color);
        HudDrawLine(host, cx + s * 0.35f, cy - s * 0.85f, cx + s * 0.55f, cy - s * 0.45f, t, color);
        HudDrawLine(host, cx + s * 0.55f, cy - s * 0.45f, cx, cy + s * 0.05f, t, color);
        HudDrawLine(host, cx, cy + s * 0.05f, cx, cy + s * 0.35f, t, color);
        const int dot_sz = ClampI((int)std::lroundf(t * 1.25f), 2, 4);
        HudDrawRect(host, (int)std::lroundf(cx) - dot_sz / 2, (int)std::lroundf(cy + s * 0.72f),
                    dot_sz, dot_sz, color);
        break;
    }
    }
}

void HudUiDrawChromeBox(const hud_host_t *host, const hud_rect_t &r,
                        float radius_px, const float bg[4], const float border[4])
{
    if (!host || r.w <= 0 || r.h <= 0) {
        return;
    }

    const bool has_border = (border != nullptr && border[3] > 0.0f);
    const shader_s *white = host->WhiteShader ? host->WhiteShader() : nullptr;

    if (!std::isfinite(radius_px) || radius_px <= 0.5f || !host->DrawPoly2D || !white || r.w <= 3 || r.h <= 3) {
        if (bg && bg[3] > 0.0f) {
            HudDrawRect(host, r.x, r.y, r.w, r.h, bg);
        }
        if (has_border) {
            HudDrawBorder(host, r.x, r.y, r.w, r.h, 1, border);
        }
        return;
    }

    if (!has_border) {
        if (bg && bg[3] > 0.0f) {
            HudDrawRoundedRect(host, r.x, r.y, r.w, r.h, radius_px, bg);
        }
        return;
    }

    // Draw interior rounded fill inset by 1px so translucent bg never blends over border
    const float max_r = 0.5f * (float)(std::min)(r.w, r.h);
    const float r_out = (radius_px > max_r) ? max_r : radius_px;
    const float r_in = (r_out > 1.0f) ? (r_out - 1.0f) : 0.0f;

    if (bg && bg[3] > 0.0f) {
        HudDrawRoundedRect(host, r.x + 1, r.y + 1, r.w - 2, r.h - 2, r_in, bg);
    }

    // Draw 1px rounded border ring via DrawPoly2D
    int segs = (int)std::ceil(r_out * 0.5f);
    if (segs < 2) segs = 2;
    else if (segs > 8) segs = 8;

    const int pts_per_corner = segs + 1;
    const int ring_pts = 4 * pts_per_corner; // <= 36
    const int numverts = ring_pts * 2;       // <= 72

    float verts[72][4];
    float st[72][2];
    std::uint8_t colors[72][4];
    unsigned short elems[216]; // 36 * 6 = 216

    const std::uint8_t br = FloatToByte(border[0]);
    const std::uint8_t bgc = FloatToByte(border[1]);
    const std::uint8_t bb = FloatToByte(border[2]);
    const std::uint8_t ba = FloatToByte(border[3]);

    const float fx = (float)r.x;
    const float fy = (float)r.y;
    const float fw = (float)r.w;
    const float fh = (float)r.h;

    const float ox0 = fx + r_out;
    const float oy0 = fy + r_out;
    const float ox1 = fx + fw - r_out;
    const float oy1 = fy + fh - r_out;

    const float ix0 = (fx + 1.0f) + r_in;
    const float iy0 = (fy + 1.0f) + r_in;
    const float ix1 = (fx + fw - 1.0f) - r_in;
    const float iy1 = (fy + fh - 1.0f) - r_in;

    for (int s = 0; s <= segs; ++s) {
        float c0 = 1.0f;
        float s0 = 0.0f;
        if (s == segs) {
            c0 = 0.0f;
            s0 = 1.0f;
        } else if (s > 0) {
            const float ang = ((float)s / (float)segs) * kHalfPi;
            c0 = std::cos(ang);
            s0 = std::sin(ang);
        }

        const int p0 = s;
        const int p1 = pts_per_corner + s;
        const int p2 = 2 * pts_per_corner + s;
        const int p3 = 3 * pts_per_corner + s;

        verts[p0][0] = ox0 - r_out * c0; verts[p0][1] = oy0 - r_out * s0;
        verts[p1][0] = ox1 + r_out * s0; verts[p1][1] = oy0 - r_out * c0;
        verts[p2][0] = ox1 + r_out * c0; verts[p2][1] = oy1 + r_out * s0;
        verts[p3][0] = ox0 - r_out * s0; verts[p3][1] = oy1 + r_out * c0;

        verts[ring_pts + p0][0] = ix0 - r_in * c0; verts[ring_pts + p0][1] = iy0 - r_in * s0;
        verts[ring_pts + p1][0] = ix1 + r_in * s0; verts[ring_pts + p1][1] = iy0 - r_in * c0;
        verts[ring_pts + p2][0] = ix1 + r_in * c0; verts[ring_pts + p2][1] = iy1 + r_in * s0;
        verts[ring_pts + p3][0] = ix0 - r_in * s0; verts[ring_pts + p3][1] = iy1 + r_in * c0;
    }

    for (int i = 0; i < numverts; ++i) {
        verts[i][2] = 0.0f;
        verts[i][3] = 1.0f;
        st[i][0] = 0.5f;
        st[i][1] = 0.5f;
        colors[i][0] = br;
        colors[i][1] = bgc;
        colors[i][2] = bb;
        colors[i][3] = ba;
    }

    int numelems = 0;
    for (int i = 0; i < ring_pts; ++i) {
        const int next = (i + 1) % ring_pts;
        const unsigned short o0 = (unsigned short)i;
        const unsigned short o1 = (unsigned short)next;
        const unsigned short n0 = (unsigned short)(ring_pts + i);
        const unsigned short n1 = (unsigned short)(ring_pts + next);
        elems[numelems++] = o0;
        elems[numelems++] = o1;
        elems[numelems++] = n1;
        elems[numelems++] = o0;
        elems[numelems++] = n1;
        elems[numelems++] = n0;
    }

    host->DrawPoly2D(numverts, verts, st, colors, numelems, elems, white);
}

void HudRgbToHsv(float r, float g, float b, float *out_h, float *out_s, float *out_v)
{
    const float maxc = (r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b);
    const float minc = (r < g) ? ((r < b) ? r : b) : ((g < b) ? g : b);
    const float delta = maxc - minc;

    float h = 0.0f;
    if (delta > 1e-6f) {
        if (maxc == r) {
            h = 60.0f * std::fmod((g - b) / delta, 6.0f);
        } else if (maxc == g) {
            h = 60.0f * (((b - r) / delta) + 2.0f);
        } else {
            h = 60.0f * (((r - g) / delta) + 4.0f);
        }
        if (h < 0.0f) h += 360.0f;
    }

    const float s = (maxc > 1e-6f) ? (delta / maxc) : 0.0f;
    if (out_h) *out_h = h;
    if (out_s) *out_s = s;
    if (out_v) *out_v = maxc;
}

void HudHsvToRgb(float h, float s, float v, float *out_r, float *out_g, float *out_b)
{
    h = std::fmod(h, 360.0f);
    if (h < 0.0f) h += 360.0f;
    s = ClampF(s, 0.0f, 1.0f);
    v = ClampF(v, 0.0f, 1.0f);

    const float c = v * s;
    const float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    const float m = v - c;

    float r1 = 0.0f, g1 = 0.0f, b1 = 0.0f;
    if (h < 60.0f)       { r1 = c; g1 = x; b1 = 0.0f; }
    else if (h < 120.0f) { r1 = x; g1 = c; b1 = 0.0f; }
    else if (h < 180.0f) { r1 = 0.0f; g1 = c; b1 = x; }
    else if (h < 240.0f) { r1 = 0.0f; g1 = x; b1 = c; }
    else if (h < 300.0f) { r1 = x; g1 = 0.0f; b1 = c; }
    else                 { r1 = c; g1 = 0.0f; b1 = x; }

    if (out_r) *out_r = r1 + m;
    if (out_g) *out_g = g1 + m;
    if (out_b) *out_b = b1 + m;
}

void HudUiSetTooltip(hud_ui_ctx_t *ctx, const char *text)
{
    if (!ctx || !text || text[0] == '\0') {
        return;
    }
    CopyStrSafe(ctx->tooltip_text, sizeof(ctx->tooltip_text), text);
    ctx->tooltip_active = true;
}

void HudUiFocusTextInput(hud_ui_ctx_t *ctx, std::uint32_t id,
                         const char *initial_text, bool select_all)
{
    s_pending_focus_id = 0;
    s_pending_focus_select_all = false;
    s_pending_focus_armed = false;
    if (!ctx) return;
    ctx->pending_text_focus = false;
    ctx->focus_text_id = id;
    CopyStrSafe(ctx->edit_backup, sizeof(ctx->edit_backup), initial_text ? initial_text : "");
    CopyStrSafe(ctx->edit_buf, sizeof(ctx->edit_buf), ctx->edit_backup);
    ctx->edit_cursor = (int)std::strlen(ctx->edit_buf);
    ctx->edit_scroll_x = 0;
    ctx->edit_select_all = select_all;
}

static void DrawVerticalGradientRect(const hud_host_t *host, int x, int y, int w, int h,
                                     const float top_col[4], const float bot_col[4])
{
    if (!host || w <= 0 || h <= 0) return;
    const shader_s *white = host->WhiteShader ? host->WhiteShader() : nullptr;
    if (!host->DrawPoly2D || !white) {
        HudDrawRect(host, x, y, w, h, top_col);
        return;
    }

    const float fx0 = (float)x;
    const float fy0 = (float)y;
    const float fx1 = (float)(x + w);
    const float fy1 = (float)(y + h);

    float verts[4][4] = {
        { fx0, fy0, 0.0f, 1.0f },
        { fx1, fy0, 0.0f, 1.0f },
        { fx1, fy1, 0.0f, 1.0f },
        { fx0, fy1, 0.0f, 1.0f }
    };
    float st[4][2] = {
        { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }
    };
    const std::uint8_t tr = FloatToByte(top_col[0]);
    const std::uint8_t tg = FloatToByte(top_col[1]);
    const std::uint8_t tb = FloatToByte(top_col[2]);
    const std::uint8_t ta = FloatToByte(top_col[3]);
    const std::uint8_t br = FloatToByte(bot_col[0]);
    const std::uint8_t bg = FloatToByte(bot_col[1]);
    const std::uint8_t bb = FloatToByte(bot_col[2]);
    const std::uint8_t ba = FloatToByte(bot_col[3]);
    std::uint8_t colors[4][4] = {
        { tr, tg, tb, ta },
        { tr, tg, tb, ta },
        { br, bg, bb, ba },
        { br, bg, bb, ba }
    };
    unsigned short elems[6] = { 0, 1, 2, 0, 2, 3 };
    host->DrawPoly2D(4, verts, st, colors, 6, elems, white);
}

static void DrawPorkButtonBox(const hud_host_t *host, const hud_rect_t &r, float radius_px,
                              bool is_pressed, bool is_active, bool is_hovered, bool enabled)
{
    if (!host || r.w <= 0 || r.h <= 0) return;

    if (!enabled) {
        const float dis_border[4] = { 0.145f, 0.133f, 0.188f, 0.85f };
        HudUiDrawChromeBox(host, r, radius_px, kColPanelBg, dis_border);
        return;
    }

    const float br_active[4] = { 0.510f, 0.486f, 0.600f, 1.00f };
    const float br_hover[4]  = { 0.400f, 0.376f, 0.478f, 1.00f };
    const float *border = is_active ? br_active : ((is_hovered || is_pressed) ? br_hover : kColCtrlBorder);
    HudUiDrawChromeBox(host, r, radius_px, kColCtrlFrame, border);

    const int inset = (r.h >= 18 && r.w >= 18) ? 2 : 1;
    const int ix = r.x + inset;
    const int iy = r.y + inset;
    const int iw = r.w - inset * 2;
    const int ih = r.h - inset * 2;
    if (iw <= 0 || ih <= 0) return;

    if (is_pressed) {
        const float p_top[4] = { 0.086f, 0.078f, 0.110f, 1.00f };
        const float p_bot[4] = { 0.110f, 0.102f, 0.141f, 1.00f };
        DrawVerticalGradientRect(host, ix, iy, iw, ih, p_top, p_bot);
    } else if (is_active) {
        const float a_top[4] = { 0.282f, 0.267f, 0.337f, 1.00f };
        const float a_bot[4] = { 0.227f, 0.216f, 0.271f, 1.00f };
        DrawVerticalGradientRect(host, ix, iy, iw, ih, a_top, a_bot);
        if (iw > 2) {
            const float sheen[4] = { 1.0f, 1.0f, 1.0f, 0.09f };
            HudDrawRect(host, ix, iy, iw, 1, sheen);
        }
    } else if (is_hovered) {
        const float h_top[4] = { 0.267f, 0.251f, 0.314f, 1.00f };
        const float h_bot[4] = { 0.216f, 0.204f, 0.259f, 1.00f };
        DrawVerticalGradientRect(host, ix, iy, iw, ih, h_top, h_bot);
    } else {
        DrawVerticalGradientRect(host, ix, iy, iw, ih, kColCtrlBg, kColCtrlBgBot);
    }
}

bool HudUiButton(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                 const char *label, bool active_highlight, bool enabled)
{
    if (!ctx || !ctx->host) return false;
    bool clicked = false;
    const bool hovered = enabled && CanInteractWithNormalControl(ctx) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, r);
    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if (ctx->mouse_pressed) {
            ctx->active_id = id;
            ctx->any_control_interacted = true;
        }
    }
    if (ctx->active_id == id && ctx->mouse_released) {
        if (hovered) {
            clicked = true;
        }
        ctx->active_id = 0;
        ctx->any_control_interacted = true;
    }

    DrawPorkButtonBox(ctx->host, r, 3.5f * ctx->ui_scale,
                      ctx->active_id == id, active_highlight, hovered, enabled);

    if (label && label[0] != '\0' && ctx->font) {
        const float *tc = !enabled
            ? kColTextDisabled
            : ((ctx->active_id == id || active_highlight || hovered) ? kColWhite : kColButtonText);
        HudDrawText(ctx->host, r.x + r.w / 2, r.y + r.h / 2, HUD_ALIGN_CENTER_MIDDLE,
                    label, ctx->font, tc, enabled, 1.0f, kColBlack);
    }
    return clicked;
}

bool HudUiIconButton(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                     hud_ui_icon_t icon, bool active_highlight, bool enabled)
{
    if (!ctx || !ctx->host) return false;
    bool clicked = false;
    const bool hovered = enabled && CanInteractWithNormalControl(ctx) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, r);
    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if (ctx->mouse_pressed) {
            ctx->active_id = id;
            ctx->any_control_interacted = true;
        }
    }
    if (ctx->active_id == id && ctx->mouse_released) {
        if (hovered) {
            clicked = true;
        }
        ctx->active_id = 0;
        ctx->any_control_interacted = true;
    }

    DrawPorkButtonBox(ctx->host, r, 3.5f * ctx->ui_scale,
                      ctx->active_id == id, active_highlight, hovered, enabled);

    const int min_dim = (r.w < r.h) ? r.w : r.h;
    const int pad = ClampI(min_dim / 6, 2, 6);
    const hud_rect_t ir = { r.x + pad, r.y + pad, r.w - pad * 2, r.h - pad * 2 };
    const float *ic = !enabled
        ? kColTextDisabled
        : ((ctx->active_id == id || active_highlight || hovered) ? kColWhite : kColButtonText);
    HudUiDrawMicroIcon(ctx->host, icon, ir, ic);
    return clicked;
}

bool HudUiCheckbox(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                   const char *label, bool *val)
{
    if (!ctx || !ctx->host || !val) return false;
    bool changed = false;
    const bool hovered = CanInteractWithNormalControl(ctx) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, r);
    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if (ctx->mouse_pressed) {
            ctx->active_id = id;
            ctx->any_control_interacted = true;
        }
    }
    if (ctx->active_id == id && ctx->mouse_released) {
        if (hovered) {
            *val = !(*val);
            changed = true;
        }
        ctx->active_id = 0;
        ctx->any_control_interacted = true;
    }

    const int box_sz = ClampI(r.h - 6, 10, 18);
    const int bx = r.x + 2;
    const int by = r.y + (r.h - box_sz) / 2;
    const hud_rect_t box_r = { bx, by, box_sz, box_sz };
    HudUiDrawChromeBox(ctx->host, box_r, 2.5f * ctx->ui_scale,
                       (*val) ? kColCtrlActive : ((ctx->active_id == id || hovered) ? kColCtrlHover : kColCtrlBg),
                       (*val || ctx->active_id == id || hovered) ? kColBorderFocus : kColCtrlBorder);
    if (*val) {
        const float x0 = (float)bx + (float)box_sz * 0.22f;
        const float y0 = (float)by + (float)box_sz * 0.54f;
        const float xm = (float)bx + (float)box_sz * 0.44f;
        const float ym = (float)by + (float)box_sz * 0.76f;
        const float x1 = (float)bx + (float)box_sz * 0.80f;
        const float y1 = (float)by + (float)box_sz * 0.26f;
        const float stroke = ClampF((float)box_sz * 0.13f, 1.4f, 2.2f);
        HudDrawLine(ctx->host, x0, y0, xm, ym, stroke, kColWhite);
        HudDrawLine(ctx->host, xm, ym, x1, y1, stroke, kColWhite);
    }

    if (label && label[0] != '\0') {
        DrawClampedLabel(ctx, bx + box_sz + 6, r.y, r.w - (box_sz + 8), r.h, label, kColText);
    }
    return changed;
}

bool HudUiSliderFloat(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                      const char *label, float *val, float min_v, float max_v,
                      float step, const char *fmt,
                      bool *out_dragging, bool *out_finished)
{
    if (out_dragging) *out_dragging = false;
    if (out_finished) *out_finished = false;
    if (!ctx || !ctx->host || !val || max_v <= min_v) return false;

    const int label_w = (label && label[0] != '\0') ? (int)(r.w * 0.40f) : 0;
    const hud_rect_t track = { r.x + label_w, r.y + 1, r.w - label_w, r.h - 2 };

    if (label && label[0] != '\0') {
        DrawClampedLabel(ctx, r.x, r.y, label_w - 4, r.h, label, kColTextDim);
    }

    bool changed = false;
    bool just_claimed_pending = false;
    if (ctx->focus_text_id == 0 && s_pending_focus_id == id) {
        char init_str[32];
        FormatCleanNumeric(*val, init_str, sizeof(init_str));
        HudUiFocusTextInput(ctx, id, init_str, true);
        just_claimed_pending = true;
    }
    const bool was_editing = (ctx->focus_text_id == id);
    const bool hovered = CanInteractWithNormalControl(ctx) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, track);

    if (was_editing) {
        ctx->focus_text_alive = true;
        bool key_enter = false;
        bool key_cancel = false;
        ProcessTextEditInput(ctx, 31, &key_enter, &key_cancel);

        if (!just_claimed_pending && hovered && ctx->mouse_pressed) {
            ctx->edit_cursor = CaretIndexFromMouseX(ctx, ctx->edit_buf, track.x + 5, ctx->mouse_x);
            ctx->edit_select_all = false;
            ctx->any_control_interacted = true;
        }
        if (!just_claimed_pending && hovered && ctx->mouse_dblclick) {
            ctx->edit_select_all = true;
            ctx->edit_cursor = (int)std::strlen(ctx->edit_buf);
        }

        const bool blur = (ctx->mouse_pressed && !hovered);
        if (key_cancel) {
            CopyStrSafe(ctx->edit_buf, sizeof(ctx->edit_buf), ctx->edit_backup);
            ctx->focus_text_id = 0;
            ctx->edit_select_all = false;
            ctx->edit_scroll_x = 0;
        } else if (key_enter || blur) {
            char *endp = nullptr;
            const float parsed = std::strtof(ctx->edit_buf, &endp);
            if (endp != ctx->edit_buf && std::isfinite(parsed)) {
                const float clamped = ClampF(parsed, min_v, max_v);
                if (std::fabs(clamped - *val) > 1e-5f) {
                    *val = clamped;
                    changed = true;
                    if (out_finished) *out_finished = true;
                }
            }
            ctx->focus_text_id = 0;
            ctx->edit_select_all = false;
            ctx->edit_scroll_x = 0;
        }

        HudUiDrawChromeBox(ctx->host, track, 3.0f * ctx->ui_scale, kColPopupBg, kColBorderFocus);
        DrawFocusedTextBoxContents(ctx, track, 5, kColWhite);
        return changed;
    }

    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if ((ctx->mouse_pressed && ctx->ctrl_down) || ctx->mouse_dblclick) {
            ctx->active_id = 0;
            ctx->any_control_interacted = true;
            if (ctx->focus_text_id != 0 && ctx->focus_text_id != id) {
                s_pending_focus_id = id;
                s_pending_focus_select_all = true;
                s_pending_focus_mouse_x = ctx->mouse_x;
                s_pending_focus_armed = false;
                ctx->pending_text_focus = true;
            } else {
                char init_str[32];
                FormatCleanNumeric(*val, init_str, sizeof(init_str));
                HudUiFocusTextInput(ctx, id, init_str, true);
                ctx->focus_text_alive = true;

                HudUiDrawChromeBox(ctx->host, track, 3.0f * ctx->ui_scale, kColPopupBg, kColBorderFocus);
                DrawFocusedTextBoxContents(ctx, track, 5, kColWhite);
                return false;
            }
        } else if (ctx->mouse_pressed) {
            ctx->active_id = id;
            ctx->any_control_interacted = true;
        }
    }

    if (ctx->active_id == id) {
        ctx->pointer_over_ui = true;
        ctx->any_control_interacted = true;
        if (ctx->mouse_down) {
            if (out_dragging) *out_dragging = true;
            const float t = ClampF((float)(ctx->mouse_x - track.x) / (float)(track.w > 1 ? track.w : 1), 0.0f, 1.0f);
            float nv = min_v + t * (max_v - min_v);
            if (step > 0.0f) {
                nv = std::floor(nv / step + 0.5f) * step;
            }
            nv = ClampF(nv, min_v, max_v);
            if (std::fabs(nv - *val) > 1e-5f) {
                *val = nv;
                changed = true;
            }
        }
        if (ctx->mouse_released) {
            ctx->active_id = 0;
            if (out_finished) *out_finished = true;
        }
    }

    HudUiDrawChromeBox(ctx->host, track, 3.0f * ctx->ui_scale,
                       hovered ? kColCtrlBg : kColTrackDark,
                       (ctx->active_id == id || hovered) ? kColBorderFocus : kColCtrlBorder);

    const float norm = ClampF((*val - min_v) / (max_v - min_v), 0.0f, 1.0f);
    const int fill_w = (int)std::lroundf(norm * (float)(track.w > 2 ? track.w - 2 : 0));
    if (fill_w > 0 && track.h > 2) {
        HudDrawRoundedRect(ctx->host, track.x + 1, track.y + 1, fill_w, track.h - 2,
                           2.0f * ctx->ui_scale, kColSliderFill);
    }

    // Crisp 4px vertical thumb pill indicator
    const int thumb_w = ClampI((int)std::lroundf(4.0f * ctx->ui_scale), 4, 8);
    const int thumb_x = ClampI(track.x + (int)std::lroundf(norm * (float)track.w) - thumb_w / 2,
                               track.x, track.x + track.w - thumb_w);
    const hud_rect_t thumb_r = { thumb_x, track.y - 1, thumb_w, track.h + 2 };
    HudUiDrawChromeBox(ctx->host, thumb_r, 2.0f * ctx->ui_scale, kColWhite, kColBorderFocus);

    char num_buf[32];
    std::snprintf(num_buf, sizeof(num_buf), fmt ? fmt : "%.2f", (double)(*val));
    if (ctx->font) {
        HudDrawText(ctx->host, track.x + track.w / 2, track.y + track.h / 2,
                    HUD_ALIGN_CENTER_MIDDLE, num_buf, ctx->font, kColTextBright, true, 1.0f, kColBlack);
    }
    return changed;
}

bool HudUiDragFloat(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                    const char *label, float *val, float speed, float min_v, float max_v,
                    const char *fmt, bool *out_dragging, bool *out_finished)
{
    if (out_dragging) *out_dragging = false;
    if (out_finished) *out_finished = false;
    if (!ctx || !ctx->host || !val) return false;

    const int label_w = (label && label[0] != '\0') ? (int)(r.w * 0.42f) : 0;
    const hud_rect_t box = { r.x + label_w, r.y + 1, r.w - label_w, r.h - 2 };

    if (label && label[0] != '\0') {
        DrawClampedLabel(ctx, r.x, r.y, label_w - 4, r.h, label, kColTextDim);
    }

    bool changed = false;
    if (ctx->focus_text_id == 0 && s_pending_focus_id == id) {
        char init_str[32];
        std::snprintf(init_str, sizeof(init_str), fmt ? fmt : "%.1f", (double)(*val));
        HudUiFocusTextInput(ctx, id, init_str, true);
    }
    const bool is_editing = (ctx->focus_text_id == id);
    const bool hovered = CanInteractWithNormalControl(ctx) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, box);

    if (is_editing) {
        ctx->focus_text_alive = true;
        bool key_enter = false;
        bool key_cancel = false;
        ProcessTextEditInput(ctx, 31, &key_enter, &key_cancel);

        if (hovered && ctx->mouse_pressed) {
            ctx->edit_cursor = CaretIndexFromMouseX(ctx, ctx->edit_buf, box.x + 5, ctx->mouse_x);
            ctx->edit_select_all = false;
            ctx->any_control_interacted = true;
        }
        if (hovered && ctx->mouse_dblclick) {
            ctx->edit_select_all = true;
            ctx->edit_cursor = (int)std::strlen(ctx->edit_buf);
        }

        const bool blur = (ctx->mouse_pressed && !hovered);
        if (key_cancel) {
            CopyStrSafe(ctx->edit_buf, sizeof(ctx->edit_buf), ctx->edit_backup);
            ctx->focus_text_id = 0;
            ctx->edit_select_all = false;
            ctx->edit_scroll_x = 0;
        } else if (key_enter || blur) {
            char *endp = nullptr;
            const float parsed = std::strtof(ctx->edit_buf, &endp);
            if (endp != ctx->edit_buf && std::isfinite(parsed)) {
                const float clamped = ClampF(parsed, min_v, max_v);
                if (std::fabs(clamped - *val) > 1e-5f) {
                    *val = clamped;
                    changed = true;
                    if (out_finished) *out_finished = true;
                }
            }
            ctx->focus_text_id = 0;
            ctx->edit_select_all = false;
            ctx->edit_scroll_x = 0;
        }

        HudUiDrawChromeBox(ctx->host, box, 3.0f * ctx->ui_scale, kColPopupBg, kColBorderFocus);
        DrawFocusedTextBoxContents(ctx, box, 5, kColWhite);
        return changed;
    }

    if (hovered || ctx->active_id == id) {
        ctx->hover_drag_float = true;
    }

    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if (ctx->mouse_pressed) {
            ctx->active_id = id;
            ctx->drag_start_x = ctx->mouse_x;
            ctx->drag_start_val = *val;
            ctx->drag_moved = false;
            ctx->any_control_interacted = true;
        }
    }

    if (ctx->active_id == id) {
        ctx->pointer_over_ui = true;
        ctx->any_control_interacted = true;
        const int dx = ctx->mouse_x - ctx->drag_start_x;
        if (std::abs(dx) >= 3) {
            ctx->drag_moved = true;
        }
        if (ctx->mouse_down && ctx->drag_moved) {
            if (out_dragging) *out_dragging = true;
            const float mult = ctx->shift_down ? 0.2f : 1.0f;
            const float nv = ClampF(ctx->drag_start_val + (float)dx * speed * mult, min_v, max_v);
            if (std::fabs(nv - *val) > 1e-5f) {
                *val = nv;
                changed = true;
            }
        }
        if (ctx->mouse_released) {
            if (!ctx->drag_moved) {
                if (ctx->focus_text_id != 0 && ctx->focus_text_id != id) {
                    s_pending_focus_id = id;
                    s_pending_focus_select_all = true;
                    s_pending_focus_mouse_x = ctx->mouse_x;
                    s_pending_focus_armed = false;
                    ctx->pending_text_focus = true;
                } else {
                    char init_str[32];
                    std::snprintf(init_str, sizeof(init_str), fmt ? fmt : "%.1f", (double)(*val));
                    HudUiFocusTextInput(ctx, id, init_str, true);
                    ctx->focus_text_alive = true;
                }
            } else {
                if (out_finished) *out_finished = true;
            }
            ctx->active_id = 0;
        }
    }

    HudUiDrawChromeBox(ctx->host, box, 3.0f * ctx->ui_scale,
                       (ctx->active_id == id) ? kColCtrlActive : (hovered ? kColCtrlHover : kColCtrlBg),
                       (ctx->active_id == id || hovered) ? kColBorderFocus : kColCtrlBorder);

    char num_buf[32];
    std::snprintf(num_buf, sizeof(num_buf), fmt ? fmt : "%.1f", (double)(*val));
    if (ctx->font) {
        HudDrawText(ctx->host, box.x + box.w / 2, box.y + box.h / 2,
                    HUD_ALIGN_CENTER_MIDDLE, num_buf, ctx->font, kColText, false);
    }
    return changed;
}

bool HudUiDimField(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                   const char *label, hud_dim_t *dim, float min_v, float max_v,
                   bool *out_dragging, bool *out_finished,
                   hud_ui_unit_convert_fn convert_fn, void *convert_user)
{
    if (out_dragging) *out_dragging = false;
    if (out_finished) *out_finished = false;
    if (!ctx || !ctx->host || !dim) return false;

    const int unit_w = (int)std::lroundf(30.0f * ctx->ui_scale);
    const int gap = 3;
    const hud_rect_t drag_r = { r.x, r.y, r.w - unit_w - gap, r.h };
    const hud_rect_t unit_r = { drag_r.x + drag_r.w + gap, r.y + 1, unit_w, r.h - 2 };

    const float speed = (dim->unit == HUD_UNIT_PX) ? 1.0f : 0.5f;
    bool drag_finished = false;
    bool changed = HudUiDragFloat(ctx, id, drag_r, label, &dim->value, speed,
                                  min_v, max_v, "%.1f", out_dragging, &drag_finished);

    const char *unit_lbl = "hu";
    if (dim->unit == HUD_UNIT_PCT) unit_lbl = "%";
    else if (dim->unit == HUD_UNIT_PX) unit_lbl = "px";

    bool unit_changed = false;
    if (HudUiButton(ctx, id ^ 0x55AA3311u, unit_r, unit_lbl, false, true)) {
        const hud_unit_t old_unit = dim->unit;
        const hud_unit_t new_unit = (hud_unit_t)(((int)old_unit + 1) % 3);
        if (convert_fn) {
            dim->value = convert_fn(dim->value, old_unit, new_unit, convert_user);
        }
        dim->unit = new_unit;
        changed = true;
        unit_changed = true;
    }

    if ((drag_finished || unit_changed) && out_finished) {
        *out_finished = true;
    }
    return changed;
}

bool HudUiDropdown(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                   const char *label, int *selected, const char *const *items, int count,
                   const char *fixed_label)
{
    if (!ctx || !ctx->host || !selected || !items || count <= 0) return false;

    bool changed = false;
    if (ctx->dropdown.chosen_id == id) {
        if (ctx->dropdown.chosen_index >= 0 && ctx->dropdown.chosen_index < count &&
            (fixed_label != nullptr || ctx->dropdown.chosen_index != *selected)) {
            *selected = ctx->dropdown.chosen_index;
            changed = true;
        }
        ctx->dropdown.chosen_id = 0;
        ctx->dropdown.chosen_index = -1;
    }

    int label_w = 0;
    if (label && label[0] != '\0') {
        const int min_lw = (int)(r.w * 0.20f);
        const int max_lw = (int)(r.w * 0.40f);
        const int meas_lw = MeasureTextWidth(ctx, label, std::strlen(label)) + (int)std::lroundf(10.0f * ctx->ui_scale);
        label_w = ClampI(meas_lw, min_lw, max_lw);
    }
    const hud_rect_t box = { r.x + label_w, r.y + 1, r.w - label_w, r.h - 2 };
    if (label && label[0] != '\0') {
        DrawClampedLabel(ctx, r.x, r.y, label_w - 4, r.h, label, kColTextDim);
    }

    const bool is_open = (ctx->dropdown.open && ctx->dropdown.id == id);
    const bool hovered = (CanInteractWithNormalControl(ctx) || is_open) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, box);
    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if (ctx->mouse_pressed) {
            ctx->color_picker.open = false;
            ctx->color_picker.target_rgba = nullptr;
            ctx->color_picker.dragging_sv = false;
            ctx->color_picker.dragging_hue = false;
            ctx->color_picker.dragging_alpha = false;
            ctx->any_control_interacted = true;
            if (is_open) {
                ctx->dropdown.open = false;
                ctx->dropdown.scrollbar_dragging = false;
                s_dd_just_opened_id = 0;
            } else {
                ctx->dropdown.open = true;
                ctx->dropdown.id = id;
                s_dd_just_opened_id = id;
                ctx->dropdown.anchor_rect = box;
                ctx->dropdown.count = (count < HUD_UI_MAX_DROPDOWN_ITEMS) ? count : HUD_UI_MAX_DROPDOWN_ITEMS;
                for (int i = 0; i < ctx->dropdown.count; ++i) {
                    CopyStrSafe(ctx->dropdown.item_storage[i], sizeof(ctx->dropdown.item_storage[i]),
                                items[i] ? items[i] : "");
                    ctx->dropdown.items[i] = ctx->dropdown.item_storage[i];
                }
                if (fixed_label != nullptr) {
                    ctx->dropdown.selected = -1;
                    ctx->dropdown.hovered_index = 0;
                    ctx->dropdown.scroll = 0;
                } else {
                    ctx->dropdown.selected = ClampI(*selected, 0, ctx->dropdown.count - 1);
                    ctx->dropdown.hovered_index = ctx->dropdown.selected;
                    ctx->dropdown.scroll = ClampI(ctx->dropdown.selected - 3, 0,
                                                  ctx->dropdown.count > 10 ? ctx->dropdown.count - 10 : 0);
                }
                ctx->dropdown.scrollbar_dragging = false;
                ctx->dropdown.scrollbar_drag_offset_y = 0;
            }
        }
    }

    if (fixed_label) {
        DrawPorkButtonBox(ctx->host, box, 3.5f * ctx->ui_scale, false, is_open, hovered, true);
    } else {
        HudUiDrawChromeBox(ctx->host, box, 3.0f * ctx->ui_scale,
                           is_open ? kColCtrlActive : (hovered ? kColCtrlHover : kColCtrlBg),
                           (is_open || hovered) ? kColBorderFocus : kColCtrlBorder);
    }

    const int chev_sz = ClampI(box.h - 4, 8, 16);
    const hud_rect_t chev_r = { box.x + box.w - chev_sz - 3, box.y + (box.h - chev_sz) / 2, chev_sz, chev_sz };
    const char *btn_text = fixed_label;
    if (!btn_text) {
        const int sel = ClampI(*selected, 0, count - 1);
        btn_text = items[sel] ? items[sel] : "";
    }
    const float *tc = fixed_label
        ? ((is_open || hovered) ? kColWhite : kColButtonText)
        : kColText;
    DrawClampedLabel(ctx, box.x + 6, box.y, box.w - chev_sz - 12, box.h, btn_text, tc);
    HudUiDrawMicroIcon(ctx->host, HUD_UI_ICON_CHEVRON_DOWN, chev_r, (is_open || hovered) ? kColWhite : kColTextDim);
    return changed;
}

bool HudUiTextInput(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                    const char *label, char *buf, std::size_t buf_cap,
                    bool *out_committed, bool *out_enter_pressed)
{
    if (out_committed) *out_committed = false;
    if (out_enter_pressed) *out_enter_pressed = false;
    if (!ctx || !ctx->host || !buf || buf_cap < 2) return false;

    int label_w = 0;
    if (label && label[0] != '\0') {
        const int min_lw = (int)(r.w * 0.20f);
        const int max_lw = (int)(r.w * 0.40f);
        const int meas_lw = MeasureTextWidth(ctx, label, std::strlen(label)) + (int)std::lroundf(10.0f * ctx->ui_scale);
        label_w = ClampI(meas_lw, min_lw, max_lw);
    }
    const hud_rect_t box = { r.x + label_w, r.y + 1, r.w - label_w, r.h - 2 };
    if (label && label[0] != '\0') {
        DrawClampedLabel(ctx, r.x, r.y, label_w - 4, r.h, label, kColTextDim);
    }

    bool changed = false;
    bool just_claimed_pending = false;
    if (ctx->focus_text_id == 0 && s_pending_focus_id == id) {
        const bool sel_all = s_pending_focus_select_all;
        const int mx = s_pending_focus_mouse_x;
        HudUiFocusTextInput(ctx, id, buf, sel_all);
        if (!sel_all) {
            ctx->edit_cursor = CaretIndexFromMouseX(ctx, ctx->edit_buf, box.x + 6, mx);
        }
        just_claimed_pending = true;
    }

    const bool was_focused = (ctx->focus_text_id == id);
    const bool hovered = CanInteractWithNormalControl(ctx) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, box);

    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if (ctx->mouse_pressed) {
            if (!was_focused) {
                if (ctx->focus_text_id != 0 && ctx->focus_text_id != id) {
                    s_pending_focus_id = id;
                    s_pending_focus_select_all = false;
                    s_pending_focus_mouse_x = ctx->mouse_x;
                    s_pending_focus_armed = false;
                    ctx->pending_text_focus = true;
                } else {
                    HudUiFocusTextInput(ctx, id, buf, false);
                    ctx->edit_cursor = CaretIndexFromMouseX(ctx, ctx->edit_buf, box.x + 6, ctx->mouse_x);
                }
            } else {
                ctx->edit_cursor = CaretIndexFromMouseX(ctx, ctx->edit_buf, box.x + 6, ctx->mouse_x);
                ctx->edit_select_all = false;
            }
            ctx->any_control_interacted = true;
        }
        if (ctx->mouse_dblclick) {
            if (!was_focused) {
                if (ctx->focus_text_id != 0 && ctx->focus_text_id != id) {
                    s_pending_focus_id = id;
                    s_pending_focus_select_all = true;
                    s_pending_focus_mouse_x = ctx->mouse_x;
                    s_pending_focus_armed = false;
                    ctx->pending_text_focus = true;
                } else {
                    HudUiFocusTextInput(ctx, id, buf, true);
                }
            } else {
                ctx->edit_select_all = true;
                ctx->edit_cursor = (int)std::strlen(ctx->edit_buf);
            }
            ctx->any_control_interacted = true;
        }
    }

    if ((was_focused || just_claimed_pending) && ctx->focus_text_id == id) {
        bool key_enter = false;
        bool key_cancel = false;
        ProcessTextEditInput(ctx, buf_cap - 1, &key_enter, &key_cancel);

        const bool blur = (ctx->mouse_pressed && !hovered);
        if (key_cancel) {
            CopyStrSafe(ctx->edit_buf, sizeof(ctx->edit_buf), ctx->edit_backup);
            ctx->focus_text_id = 0;
            ctx->edit_select_all = false;
            ctx->edit_scroll_x = 0;
        } else if (key_enter || blur) {
            if (std::strcmp(buf, ctx->edit_buf) != 0) {
                CopyStrSafe(buf, buf_cap, ctx->edit_buf);
                changed = true;
            }
            ctx->focus_text_id = 0;
            ctx->edit_select_all = false;
            ctx->edit_scroll_x = 0;
            if (out_committed) *out_committed = true;
            if (out_enter_pressed) *out_enter_pressed = key_enter;
        }
    }

    const bool focused_now = (ctx->focus_text_id == id);
    if (focused_now) {
        ctx->focus_text_alive = true;
    }

    HudUiDrawChromeBox(ctx->host, box, 3.0f * ctx->ui_scale,
                       focused_now ? kColPopupBg : (hovered ? kColCtrlHover : kColCtrlBg),
                       (focused_now || hovered) ? kColBorderFocus : kColCtrlBorder);
    if (focused_now) {
        DrawFocusedTextBoxContents(ctx, box, 6, kColText);
    } else {
        DrawClampedLabel(ctx, box.x + 6, box.y, box.w - 12, box.h, buf, kColText);
    }
    return changed;
}

bool HudUiColorSwatch(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                      const char *label, float rgba[4], bool *out_finished)
{
    if (out_finished) *out_finished = false;
    if (!ctx || !ctx->host || !rgba) return false;

    if (ctx->color_picker.open && ctx->color_picker.id == id) {
        ctx->color_picker.target_rgba = rgba;
    }

    bool changed = false;
    if (ctx->color_picker.id == id && ctx->color_picker.changed_this_frame) {
        for (int i = 0; i < 4; ++i) {
            rgba[i] = ctx->color_picker.rgba[i];
        }
        changed = true;
    }
    if (ctx->color_picker.finished_this_frame && ctx->color_picker.finished_id == id) {
        for (int i = 0; i < 4; ++i) {
            rgba[i] = ctx->color_picker.rgba[i];
        }
        if (out_finished) *out_finished = true;
    }

    const int label_w = (label && label[0] != '\0') ? (int)(r.w * 0.42f) : 0;
    const hud_rect_t box = { r.x + label_w, r.y + 1, r.w - label_w, r.h - 2 };
    if (label && label[0] != '\0') {
        DrawClampedLabel(ctx, r.x, r.y, label_w - 4, r.h, label, kColTextDim);
    }

    const bool is_open = (ctx->color_picker.open && ctx->color_picker.id == id);
    const bool hovered = (CanInteractWithNormalControl(ctx) || is_open) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, box);
    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if (ctx->mouse_pressed) {
            ctx->dropdown.open = false;
            ctx->dropdown.scrollbar_dragging = false;
            ctx->any_control_interacted = true;
            if (is_open) {
                bool any_diff = false;
                for (int i = 0; i < 4; ++i) {
                    rgba[i] = ctx->color_picker.rgba[i];
                    if (std::fabs(ctx->color_picker.rgba[i] - ctx->color_picker.initial_rgba[i]) > 1e-5f) {
                        any_diff = true;
                    }
                }
                if (any_diff && out_finished) {
                    *out_finished = true;
                }
                ctx->color_picker.open = false;
                ctx->color_picker.target_rgba = nullptr;
                ctx->color_picker.dragging_sv = false;
                ctx->color_picker.dragging_hue = false;
                ctx->color_picker.dragging_alpha = false;
                s_cp_just_opened_id = 0;
            } else {
                ctx->color_picker.open = true;
                ctx->color_picker.id = id;
                ctx->color_picker.target_rgba = rgba;
                s_cp_just_opened_id = id;
                ctx->color_picker.anchor_rect = box;
                for (int i = 0; i < 4; ++i) {
                    const float c = ClampF(rgba[i], 0.0f, 1.0f);
                    ctx->color_picker.rgba[i] = c;
                    ctx->color_picker.initial_rgba[i] = c;
                }
                HudRgbToHsv(ctx->color_picker.rgba[0], ctx->color_picker.rgba[1],
                            ctx->color_picker.rgba[2],
                            &ctx->color_picker.hue, &ctx->color_picker.sat, &ctx->color_picker.val);
                ctx->color_picker.alpha = ctx->color_picker.rgba[3];
                FormatColorHex(ctx->color_picker.rgba, ctx->color_picker.hex_buf,
                               sizeof(ctx->color_picker.hex_buf));
                ctx->color_picker.dragging_sv = false;
                ctx->color_picker.dragging_hue = false;
                ctx->color_picker.dragging_alpha = false;
            }
        }
    }

    // Swatch preview + summary
    const int sw_w = ClampI(box.h + 10, 22, 34);
    HudUiDrawChromeBox(ctx->host, box, 3.0f * ctx->ui_scale,
                       hovered ? kColCtrlHover : kColCtrlBg,
                       (is_open || hovered) ? kColBorderFocus : kColCtrlBorder);
    const hud_rect_t sw_r = { box.x + 2, box.y + 2, sw_w, box.h - 4 };
    DrawCheckerRect(ctx->host, sw_r, 4);
    HudDrawRect(ctx->host, sw_r.x, sw_r.y, sw_r.w, sw_r.h, rgba);

    char hex[32];
    std::snprintf(hex, sizeof(hex), "#%02X%02X%02X %d%%",
                  (int)FloatToByte(rgba[0]),
                  (int)FloatToByte(rgba[1]),
                  (int)FloatToByte(rgba[2]),
                  ClampI((int)std::lroundf(ClampF(rgba[3], 0.0f, 1.0f) * 100.0f), 0, 100));
    DrawClampedLabel(ctx, box.x + sw_w + 8, box.y, box.w - sw_w - 10, box.h, hex, kColText);
    return changed;
}

bool HudUiSectionHeader(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                        const char *title, bool *expanded)
{
    if (!ctx || !ctx->host || !expanded) return false;
    bool toggled = false;
    const bool hovered = CanInteractWithNormalControl(ctx) &&
                         ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, r);
    if (hovered) {
        ctx->hot_id = id;
        ctx->pointer_over_ui = true;
        if (ctx->mouse_pressed) {
            ctx->active_id = id;
            ctx->any_control_interacted = true;
        }
    }
    if (ctx->active_id == id && ctx->mouse_released) {
        if (hovered) {
            *expanded = !(*expanded);
            toggled = true;
        }
        ctx->active_id = 0;
        ctx->any_control_interacted = true;
    }

    HudUiDrawChromeBox(ctx->host, r, 3.0f * ctx->ui_scale,
                       (ctx->active_id == id || hovered) ? kColCtrlHover : kColSectionBg, kColCtrlBorder);

    const int icon_sz = ClampI(r.h - 6, 8, 16);
    const hud_rect_t icon_r = { r.x + 5, r.y + (r.h - icon_sz) / 2, icon_sz, icon_sz };
    HudUiDrawMicroIcon(ctx->host, (*expanded) ? HUD_UI_ICON_CHEVRON_DOWN : HUD_UI_ICON_CHEVRON_RIGHT,
                       icon_r, hovered ? kColWhite : kColButtonText);
    DrawClampedLabel(ctx, r.x + icon_sz + 10, r.y, r.w - icon_sz - 14, r.h,
                     title ? title : "", hovered ? kColWhite : kColButtonText, true);
    return toggled;
}

bool HudUiBeginScrollArea(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                          float *scroll_y, float content_h)
{
    if (!ctx || !ctx->host || !scroll_y || r.w <= 0 || r.h <= 0) return false;
    if (ctx->scroll_depth < 0 || ctx->scroll_depth >= 4) return false;

    const float max_scroll = (content_h > (float)r.h) ? (content_h - (float)r.h) : 0.0f;
    *scroll_y = ClampF(*scroll_y, 0.0f, max_scroll);

    if (!HudPushScissor(ctx->host, r.x, r.y, r.w, r.h)) {
        return false;
    }
    const int d = ctx->scroll_depth;
    s_scroll_clip_stack[d] = (d == 0) ? r : IntersectRect(s_scroll_clip_stack[d - 1], r);
    ctx->scroll_id_stack[d] = id;
    ctx->scroll_depth = d + 1;
    return true;
}

void HudUiEndScrollArea(hud_ui_ctx_t *ctx, const hud_rect_t &r,
                        float *scroll_y, float content_h)
{
    if (!ctx || !ctx->host || !scroll_y) return;
    HudPopScissor(ctx->host);

    std::uint32_t area_id = 0;
    if (ctx->scroll_depth > 0) {
        area_id = ctx->scroll_id_stack[--ctx->scroll_depth];
    }

    const float max_scroll = (content_h > (float)r.h) ? (content_h - (float)r.h) : 0.0f;

    if (CanInteractWithNormalControl(ctx) &&
        ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, r) &&
        !ctx->wheel_consumed && max_scroll > 0.0f) {
        ctx->pointer_over_ui = true;
        if (ctx->wheel_delta != 0) {
            *scroll_y = ClampF(*scroll_y - (float)ctx->wheel_delta * 34.0f * ctx->ui_scale, 0.0f, max_scroll);
            ctx->wheel_consumed = true;
        }
    }

    if (content_h > (float)r.h && r.h > 8) {
        const int hit_w = 8;
        const hud_rect_t sb_hit = { r.x + r.w - hit_w, r.y, hit_w, r.h };
        const int vis_w = 6;
        const int sb_x = r.x + r.w - vis_w - 1;

        const float ratio = ClampF((float)r.h / content_h, 0.08f, 1.0f);
        const int thumb_h = ClampI((int)std::lroundf(ratio * (float)r.h), 16, r.h);
        const float frac = (max_scroll > 0.0f) ? ClampF(*scroll_y / max_scroll, 0.0f, 1.0f) : 0.0f;
        const int thumb_range = (r.h > thumb_h) ? (r.h - thumb_h) : 1;
        int thumb_y = r.y + (int)std::lroundf(frac * (float)(r.h - thumb_h));
        const hud_rect_t thumb_hit = { sb_hit.x, thumb_y, sb_hit.w, thumb_h };

        const bool sb_hovered = CanInteractWithNormalControl(ctx) &&
                                ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, sb_hit);
        const bool thumb_hovered = sb_hovered && ControlPointInRect(ctx, ctx->mouse_x, ctx->mouse_y, thumb_hit);

        if (area_id != 0 && sb_hovered) {
            ctx->pointer_over_ui = true;
            if (ctx->mouse_pressed) {
                ctx->any_control_interacted = true;
                if (thumb_hovered) {
                    ctx->scrollbar_drag_id = area_id;
                    ctx->scrollbar_drag_offset_y = ctx->mouse_y - thumb_y;
                } else if (r.h > thumb_h) {
                    const float page = 0.85f * (float)r.h;
                    if (ctx->mouse_y < thumb_y) {
                        *scroll_y = ClampF(*scroll_y - page, 0.0f, max_scroll);
                    } else {
                        *scroll_y = ClampF(*scroll_y + page, 0.0f, max_scroll);
                    }
                    const float new_frac = (max_scroll > 0.0f) ? ClampF(*scroll_y / max_scroll, 0.0f, 1.0f) : 0.0f;
                    thumb_y = r.y + (int)std::lroundf(new_frac * (float)(r.h - thumb_h));
                }
            }
        }

        if (area_id != 0 && ctx->scrollbar_drag_id == area_id) {
            ctx->pointer_over_ui = true;
            ctx->any_control_interacted = true;
            if (ctx->mouse_down && r.h > thumb_h) {
                const int new_thumb_y = ClampI(ctx->mouse_y - ctx->scrollbar_drag_offset_y,
                                               r.y, r.y + r.h - thumb_h);
                const float new_frac = (float)(new_thumb_y - r.y) / (float)thumb_range;
                *scroll_y = ClampF(new_frac * max_scroll, 0.0f, max_scroll);
                thumb_y = new_thumb_y;
            }
            if (!ctx->mouse_down || ctx->mouse_released) {
                ctx->scrollbar_drag_id = 0;
            }
        }

        const float track_col[4]      = { 0.078f, 0.071f, 0.098f, 0.80f };
        const float thumb_col_idle[4] = { 0.247f, 0.235f, 0.286f, 0.92f };
        const float thumb_col_hot[4]  = { 0.365f, 0.345f, 0.427f, 0.98f };
        const float thumb_col_drag[4] = { 0.486f, 0.463f, 0.569f, 1.00f };
        const bool dragging_this = (area_id != 0 && ctx->scrollbar_drag_id == area_id);
        const float *tcol = dragging_this ? thumb_col_drag
                                          : ((thumb_hovered || sb_hovered) ? thumb_col_hot : thumb_col_idle);

        HudDrawRoundedRect(ctx->host, sb_x, r.y, vis_w, r.h, 2.5f, track_col);
        HudDrawRoundedRect(ctx->host, sb_x, thumb_y, vis_w, thumb_h, 2.5f, tcol);
    }
}
