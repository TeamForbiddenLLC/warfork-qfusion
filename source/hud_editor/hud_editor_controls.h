#ifndef HUD_EDITOR_CONTROLS_H
#define HUD_EDITOR_CONTROLS_H

#include "hud_coord.h"
#include "hud_draw2d.h"
#include "hud_host.h"

#include <cstddef>
#include <cstdint>

// Self-contained key constants matching source/gameshared/q_keycodes.h
// (verified via static_assert in source/ui/hud/ui_hud_editor_host.cpp)
enum hud_ed_key_t : int {
    HUD_ED_KEY_TAB          = 9,
    HUD_ED_KEY_ENTER        = 13,
    HUD_ED_KEY_ESCAPE       = 27,
    HUD_ED_KEY_SPACE        = 32,
    HUD_ED_KEY_BACKSPACE    = 127,

    HUD_ED_KEY_UPARROW      = 131,
    HUD_ED_KEY_DOWNARROW    = 132,
    HUD_ED_KEY_LEFTARROW    = 133,
    HUD_ED_KEY_RIGHTARROW   = 134,

    HUD_ED_KEY_LALT         = 135,
    HUD_ED_KEY_RALT         = 136,
    HUD_ED_KEY_LCTRL        = 137,
    HUD_ED_KEY_RCTRL        = 138,
    HUD_ED_KEY_LSHIFT       = 139,
    HUD_ED_KEY_RSHIFT       = 140,

    HUD_ED_KEY_F1           = 141,
    HUD_ED_KEY_F2           = 142,

    HUD_ED_KEY_DEL          = 157,
    HUD_ED_KEY_PGDN         = 158,
    HUD_ED_KEY_PGUP         = 159,
    HUD_ED_KEY_HOME         = 160,
    HUD_ED_KEY_END          = 161,
    HUD_ED_KEY_KP_HOME      = 169,
    HUD_ED_KEY_KP_UPARROW   = 170,
    HUD_ED_KEY_KP_PGUP      = 171,
    HUD_ED_KEY_KP_LEFTARROW = 173,
    HUD_ED_KEY_KP_RIGHTARROW = 175,
    HUD_ED_KEY_KP_END       = 177,
    HUD_ED_KEY_KP_DOWNARROW = 178,
    HUD_ED_KEY_KP_PGDN      = 179,
    HUD_ED_KEY_KP_DEL       = 181,
    HUD_ED_KEY_KP_ENTER     = 182,

    HUD_ED_KEY_MOUSE1       = 200,
    HUD_ED_KEY_MOUSE2       = 201,
    HUD_ED_KEY_MOUSE3       = 202,

    HUD_ED_KEY_MWHEELUP     = 225,
    HUD_ED_KEY_MWHEELDOWN   = 226,
    HUD_ED_KEY_MOUSE1DBLCLK = 227
};

// Self-contained FS mode constants matching source/gameshared/q_shared.h
enum hud_ed_fs_mode_t : int {
    HUD_ED_FS_READ  = 0,
    HUD_ED_FS_WRITE = 1
};

static constexpr int HUD_UI_MAX_TYPED_CHARS    = 32;
static constexpr int HUD_UI_MAX_KEY_EVENTS     = 16;
static constexpr int HUD_UI_MAX_DROPDOWN_ITEMS = 96;

struct hud_ui_key_event_t {
    int key;
    bool ctrl;
    bool shift;
};

struct hud_ui_dropdown_popup_t {
    bool open;
    std::uint32_t id;
    hud_rect_t anchor_rect;
    hud_rect_t popup_rect;
    const char *items[HUD_UI_MAX_DROPDOWN_ITEMS];
    char item_storage[HUD_UI_MAX_DROPDOWN_ITEMS][64];
    int count;
    int selected;
    int hovered_index;
    int scroll;
    bool scrollbar_dragging;
    int scrollbar_drag_offset_y;
    int chosen_index;
    std::uint32_t chosen_id;
};

struct hud_ui_color_popup_t {
    bool open;
    std::uint32_t id;
    hud_rect_t anchor_rect;
    hud_rect_t popup_rect;
    float rgba[4];
    float initial_rgba[4]; // "Before" snapshot for Before/After revert & Cancel
    float *target_rgba;    // Synchronous pointer to caller's 4-float color buffer while open
    float hue;             // [0..360)
    float sat;             // [0..1]
    float val;             // [0..1]
    float alpha;           // [0..1]
    char hex_buf[16];      // "#RRGGBBAA" editable hex buffer
    bool dragging_sv;
    bool dragging_hue;
    bool dragging_alpha;
    bool changed_this_frame;
    bool finished_this_frame;
    std::uint32_t finished_id;
};

struct hud_ui_ctx_t {
    const hud_host_t *host;
    qfontface_s *font;
    qfontface_s *font_bold;
    int font_h;
    int vid_w;
    int vid_h;
    float ui_scale;
    unsigned int time_ms;

    // Frame input state
    int mouse_x;
    int mouse_y;
    int prev_mouse_x;
    int prev_mouse_y;
    bool mouse_down;
    bool mouse_pressed;
    bool mouse_released;
    bool mouse_dblclick;
    bool rmouse_down;
    bool rmouse_pressed;
    int wheel_delta;

    bool shift_down;
    bool ctrl_down;
    bool alt_down;

    int last_key;
    hud_ui_key_event_t key_events[HUD_UI_MAX_KEY_EVENTS];
    int num_key_events;
    char typed_chars[HUD_UI_MAX_TYPED_CHARS];
    int num_typed_chars;

    // Persistent interaction state
    std::uint32_t hot_id;
    std::uint32_t active_id;
    std::uint32_t focus_text_id;
    char edit_buf[128];
    int edit_cursor;
    int edit_scroll_x;
    bool edit_select_all;
    char edit_backup[128];
    bool focus_text_alive;
    bool pending_text_focus;
    int drag_start_x;
    float drag_start_val;
    bool drag_moved;
    bool hover_drag_float;

    // Deferred popups (rendered in HudUiEndFrame outside scissor stacks)
    hud_ui_dropdown_popup_t dropdown;
    hud_ui_color_popup_t color_picker;
    bool popup_internal;

    // Nested scroll isolation & interactive scrollbar state
    std::uint32_t scroll_id_stack[4];
    int scroll_depth;
    bool wheel_consumed;
    std::uint32_t scrollbar_drag_id;
    int scrollbar_drag_offset_y;

    // Hover tooltip (rendered in HudUiEndFrame above chrome, below popups)
    char tooltip_text[160];
    bool tooltip_active;

    // Frame interaction flags
    bool pointer_over_ui;
    bool any_control_interacted;
};

void HudUiInit(hud_ui_ctx_t *ctx, const hud_host_t *host);
void HudUiBeginFrame(hud_ui_ctx_t *ctx, int vid_w, int vid_h, unsigned int time_ms,
                     qfontface_s *font, qfontface_s *font_bold);
void HudUiEndFrame(hud_ui_ctx_t *ctx);

void HudUiClosePopups(hud_ui_ctx_t *ctx);
bool HudUiHasOpenPopup(const hud_ui_ctx_t *ctx);
bool HudUiHasTextFocus(const hud_ui_ctx_t *ctx);
void HudUiPushKeyEvent(hud_ui_ctx_t *ctx, int key, bool ctrl, bool shift);

bool HudUiPointInRect(int px, int py, const hud_rect_t &r);
std::uint32_t HudUiHashId(const char *str);
std::uint32_t HudUiHashIdIdx(const char *str, int idx);

enum hud_ui_icon_t : std::uint8_t {
    HUD_UI_ICON_CHEVRON_DOWN = 0,
    HUD_UI_ICON_CHEVRON_RIGHT,
    HUD_UI_ICON_EYE_OPEN,
    HUD_UI_ICON_EYE_CLOSED,
    HUD_UI_ICON_LOCK_CLOSED,
    HUD_UI_ICON_LOCK_OPEN,
    HUD_UI_ICON_UNDO,
    HUD_UI_ICON_REDO,
    HUD_UI_ICON_TRASH,
    HUD_UI_ICON_DUPLICATE,
    HUD_UI_ICON_UP,
    HUD_UI_ICON_DOWN,
    HUD_UI_ICON_HELP
};

typedef float (*hud_ui_unit_convert_fn)(float value, hud_unit_t from_unit,
                                        hud_unit_t to_unit, void *user);

void HudUiDrawMicroIcon(const hud_host_t *host, hud_ui_icon_t icon,
                        const hud_rect_t &r, const float color[4]);
void HudUiDrawChromeBox(const hud_host_t *host, const hud_rect_t &r,
                        float radius_px, const float bg[4], const float border[4]);

void HudRgbToHsv(float r, float g, float b, float *out_h, float *out_s, float *out_v);
void HudHsvToRgb(float h, float s, float v, float *out_r, float *out_g, float *out_b);

void HudUiSetTooltip(hud_ui_ctx_t *ctx, const char *text);

void HudUiFocusTextInput(hud_ui_ctx_t *ctx, std::uint32_t id,
                         const char *initial_text, bool select_all = true);

bool HudUiButton(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                 const char *label, bool active_highlight = false, bool enabled = true);

bool HudUiIconButton(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                     hud_ui_icon_t icon, bool active_highlight = false, bool enabled = true);

bool HudUiCheckbox(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                   const char *label, bool *val);

bool HudUiSliderFloat(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                      const char *label, float *val, float min_v, float max_v,
                      float step, const char *fmt,
                      bool *out_dragging = nullptr, bool *out_finished = nullptr);

bool HudUiDragFloat(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                    const char *label, float *val, float speed, float min_v, float max_v,
                    const char *fmt, bool *out_dragging = nullptr, bool *out_finished = nullptr);

bool HudUiDimField(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                   const char *label, hud_dim_t *dim, float min_v, float max_v,
                   bool *out_dragging = nullptr, bool *out_finished = nullptr,
                   hud_ui_unit_convert_fn convert_fn = nullptr, void *convert_user = nullptr);

bool HudUiDropdown(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                   const char *label, int *selected, const char *const *items, int count,
                   const char *fixed_label = nullptr);

bool HudUiTextInput(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                    const char *label, char *buf, std::size_t buf_cap,
                    bool *out_committed = nullptr, bool *out_enter_pressed = nullptr);

bool HudUiColorSwatch(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                      const char *label, float rgba[4], bool *out_finished = nullptr);

bool HudUiSectionHeader(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                        const char *title, bool *expanded);

bool HudUiBeginScrollArea(hud_ui_ctx_t *ctx, std::uint32_t id, const hud_rect_t &r,
                          float *scroll_y, float content_h);
void HudUiEndScrollArea(hud_ui_ctx_t *ctx, const hud_rect_t &r,
                        float *scroll_y, float content_h);

#endif // HUD_EDITOR_CONTROLS_H
