#ifndef HUD_PROFILE_H
#define HUD_PROFILE_H

#include "hud_coord.h"
#include "hud_host.h"
#include "hud_telemetry.h"

static constexpr int HUD_MAX_WIDGETS = 64;
static constexpr int HUD_MAX_RULES   = 12;

enum hud_widget_type_t : std::uint16_t {
    HUD_W_HEALTH = 0,
    HUD_W_ARMOR,
    HUD_W_AMMO,
    HUD_W_AMMO_WARNING,
    HUD_W_WEAPON_BAR,
    HUD_W_WEAPON_CROSS,
    HUD_W_CLOCK,
    HUD_W_SCORES_TEAM,
    HUD_W_SCORES_INDIVIDUAL,
    HUD_W_ITEM_TIMERS,
    HUD_W_POWERUPS,
    HUD_W_OBITUARIES,
    HUD_W_VOICES,
    HUD_W_CHAT,
    HUD_W_AWARDS,
    HUD_W_PICKUP,
    HUD_W_POINTED_PLAYER,
    HUD_W_TEAM_INFO,
    HUD_W_TEAM_STATUS,       // replaces team_image / team_message / team_progress
    HUD_W_SPEED,
    HUD_W_STRAFE,
    HUD_W_KEYSTATE,
    HUD_W_RACE_TIMERS,
    HUD_W_FPS,
    HUD_W_NET_ICON,
    HUD_W_CHASING,
    HUD_W_HELP_MESSAGE,
    HUD_W_DOWNLOAD,
    HUD_W_MINIMAP,
    HUD_W_DAMAGE_INDICATOR,
    HUD_W_STUNNED,
    HUD_W_CROSSHAIR,
    HUD_W_DAMAGE_NUMBERS,
    HUD_W_TEAMMATES,
    // Generic custom widgets
    HUD_W_CUSTOM_BOX,
    HUD_W_CUSTOM_BAR,
    HUD_W_CUSTOM_TEXT,
    HUD_W_CUSTOM_ICON,
    HUD_W_ZOOM,
    HUD_W_EFFECTIVE_HEALTH,
    HUD_W_COUNT
};

// Visibility bitmasks grouped by category:
//   - Viewer category   (playing | spectating | chasing):            positive flags OR-matched (0 = any)
//   - Gametype category (team | ffa | race | instagib | tutorial):   positive flags OR-matched (0 = any)
//   - State category    (warmup | postmatch | scoreboard | demo):    positive flags AND-matched
//   - Negated (!flag)   (any category):                              forbid mask (none may be set)
enum hud_vis_flags_t : std::uint32_t {
    HUD_VIS_PLAYING        = 1u << 0,
    HUD_VIS_SPECTATING     = 1u << 1,
    HUD_VIS_CHASING        = 1u << 2,
    HUD_VIS_VIEWER_MASK    = HUD_VIS_PLAYING | HUD_VIS_SPECTATING | HUD_VIS_CHASING,

    HUD_VIS_TEAM_MODE      = 1u << 3,
    HUD_VIS_FFA_MODE       = 1u << 4,
    HUD_VIS_RACE_MODE      = 1u << 5,
    HUD_VIS_INSTAGIB       = 1u << 6,
    HUD_VIS_TUTORIAL       = 1u << 7,
    HUD_VIS_GAMETYPE_MASK  = HUD_VIS_TEAM_MODE | HUD_VIS_FFA_MODE | HUD_VIS_RACE_MODE
                           | HUD_VIS_INSTAGIB | HUD_VIS_TUTORIAL,

    HUD_VIS_WARMUP         = 1u << 8,
    HUD_VIS_POSTMATCH      = 1u << 9,
    HUD_VIS_SCOREBOARD     = 1u << 10,
    HUD_VIS_DEMO           = 1u << 11,
    HUD_VIS_STATE_MASK     = HUD_VIS_WARMUP | HUD_VIS_POSTMATCH | HUD_VIS_SCOREBOARD | HUD_VIS_DEMO
};

enum hud_rule_op_t : std::uint8_t {
    RULE_LT = 0,
    RULE_LE = 1,
    RULE_GT = 2,
    RULE_GE = 3,
    RULE_EQ = 4,
    RULE_NE = 5
};

enum hud_rule_stat_t : std::int16_t {
    HUD_STAT_NONE = 0,
    HUD_STAT_HEALTH,
    HUD_STAT_ARMOR,
    HUD_STAT_AMMO,
    HUD_STAT_AMMO_LOW,       // 1 when ammo > 0 && ammo < ammo_low, else 0
    HUD_STAT_PICKUP_ITEM,    // telemetry.pickup_item when telemetry.show_pickup > 0, else 0
    HUD_STAT_SPEED,
    HUD_STAT_SCORE,
    HUD_STAT_EFFECTIVE_HEALTH,
    HUD_STAT_COUNT
};

// Matches qfontstyle_t in q_shared.h
enum hud_font_style_t : std::uint8_t {
    HUD_FONT_NORMAL      = 0,
    HUD_FONT_ITALIC      = 1 << 0,
    HUD_FONT_BOLD        = 1 << 1,
    HUD_FONT_BOLD_ITALIC = HUD_FONT_ITALIC | HUD_FONT_BOLD
};

enum hud_bar_mode_t : std::uint8_t {
    HUD_BAR_NONE       = 0,
    HUD_BAR_HORIZONTAL = 1,
    HUD_BAR_VERTICAL   = 2,
    HUD_BAR_SEGMENTED  = 3
};

struct hud_color_rule_t {
    hud_rule_stat_t stat_id;
    hud_rule_op_t op;
    float threshold;
    float fg_color[4];
    float bg_color[4];
    bool override_fg;
    bool override_bg;
    bool pulse;
};

struct hud_style_t {
    char font_family[64];
    float font_size;         // 1/360 units (e.g. 9.0f -> 27px @ 1080p)
    std::uint8_t font_style; // hud_font_style_t
    bool text_shadow;
    hud_dim_t shadow_offset; // e.g. 0.5hu or 1px
    float shadow_color[4];

    float fg_color[4];
    float accent_color[4];
    float bg_color[4];
    float border_color[4];
    hud_dim_t border_width;  // clamped >= 1px when > 0
    hud_dim_t corner_radius; // e.g. 2 or 0
    float padding_x;         // 1/360 units
    float padding_y;         // 1/360 units

    bool use_team_color;
    std::uint8_t bar_mode;   // hud_bar_mode_t
    std::uint8_t bar_segments; // segmented bar count (2..50; 0 treated as default 10)
    float bar_segment_gap;   // gap between bar segments in 1/360 units (default 0.5)
    std::uint8_t layout_dir; // 0=horizontal, 1=vertical
    std::uint8_t text_align; // 0=left, 1=center, 2=right
    std::uint8_t text_valign;// 0=middle (default), 1=top, 2=bottom
    float icon_size;         // 1/360 units (quantized once per list)
    float item_spacing;      // 1/360 units (quantized once per list)
    bool show_icon;
    bool show_label;
    bool show_bar;
    bool show_value;
    bool numeric_sprites;    // classic sbNums sprite digits vs TTF font

    std::uint8_t num_rules;
    hud_color_rule_t rules[HUD_MAX_RULES];
};

struct hud_widget_t {
    char id[48];
    char parent_id[48];
    std::int16_t parent_index; // resolved on load/edit (-1 = none)
    hud_widget_type_t type;
    bool enabled;
    bool locked;
    bool use_safe_area;
    bool inherit_vis;          // if true (`parent_vis 1`), hide when parent is hidden
    std::int16_t z_order;

    hud_anchor_h_t anchor_h;
    hud_anchor_v_t anchor_v;
    hud_anchor_h_t pivot_h;
    hud_anchor_v_t pivot_v;

    hud_dim_t x, y, w, h;

    std::uint32_t vis_viewer_any;
    std::uint32_t vis_gametype_any;
    std::uint32_t vis_state_all;
    std::uint32_t vis_forbid;
    hud_style_t style;

    std::int32_t param_int[4];
    float param_float[4];
    char param_str[128];

    // Runtime cached state (not serialized)
    struct qfontface_s *cached_font;
    int cached_font_px;
    std::uint32_t cached_font_epoch;
    std::uint64_t cached_font_key;
    int resolved_x, resolved_y, resolved_w, resolved_h;
    bool resolved_visible;
};

struct hud_profile_t {
    char name[64];
    char author[64];
    float scale;             // default 1.0f
    float safe_aspect_max;   // default 16.0f / 9.0f, 0 = full width
    float safe_margin;       // 1/360 units, default 6.0f
    float editor_grid_size;  // 1/360 units, default 2.0f

    int num_widgets;
    hud_widget_t widgets[HUD_MAX_WIDGETS];
    std::int16_t eval_order[HUD_MAX_WIDGETS]; // topological parent-before-child order
    std::int16_t draw_order[HUD_MAX_WIDGETS]; // stable ascending z_order
};

void HudWidgetInitDefault(hud_widget_t *w, hud_widget_type_t type);
void HudProfileInitEmpty(hud_profile_t *profile);
void HudProfileResetDefault(hud_profile_t *profile);

// Resolves parent_index, breaks cycles with warning, populates eval_order[] and draw_order[].
void HudResolveParents(hud_profile_t *profile, hud_log_fn log = nullptr, void *user = nullptr);

std::uint32_t HudComputeVisibilityMask(const hud_telemetry_t *telem);
bool HudEvalVisibility(const hud_widget_t *w, std::uint32_t active_vis_mask);

// Computes Warfork Effective Health (EHP) blending health & armor with 66% armor protection.
// Returns HUD_STAT_NOTSET when health is unset, 0 when health <= 0.
int HudComputeEffectiveHealth(const hud_telemetry_t *telem);

// Evaluates w->style.rules[] against telem. Initializes out_fg/out_bg from w->style.fg_color/bg_color
// and *out_pulse to false, then applies matching rules in order.
void HudEvalColorRules(const hud_widget_t *w, const hud_telemetry_t *telem,
                       float out_fg[4], float out_bg[4], bool *out_pulse);

const char *HudWidgetTypeToName(hud_widget_type_t type);
bool HudWidgetTypeFromName(const char *name, hud_widget_type_t *out_type);
const char *HudRuleStatToName(hud_rule_stat_t stat);
bool HudRuleStatFromName(const char *name, hud_rule_stat_t *out_stat);

#endif // HUD_PROFILE_H
