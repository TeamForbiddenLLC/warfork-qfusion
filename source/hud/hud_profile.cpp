#include "hud_profile.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {

void HudLogf(hud_log_fn log, void *user, const char *fmt, ...)
{
    if (!log || !fmt) {
        return;
    }
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    buf[sizeof(buf) - 1] = '\0';
    log(buf, user);
}

void HudCopyStr(char *dst, std::size_t dst_cap, const char *src)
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

bool HudStrIEq(const char *a, const char *b)
{
    if (!a || !b) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        const unsigned char ca = (unsigned char)*a;
        const unsigned char cb = (unsigned char)*b;
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

void HudSetColor(float dst[4], float r, float g, float b, float a)
{
    dst[0] = r;
    dst[1] = g;
    dst[2] = b;
    dst[3] = a;
}

void HudCopyColor(float dst[4], const float src[4])
{
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = src[3];
}

void HudAddRule(hud_widget_t *w, hud_rule_stat_t stat_id, hud_rule_op_t op, float threshold,
                bool override_fg, const float fg[4],
                bool override_bg, const float bg[4],
                bool pulse)
{
    if (!w || w->style.num_rules >= HUD_MAX_RULES) {
        return;
    }
    hud_color_rule_t &r = w->style.rules[w->style.num_rules++];
    std::memset(&r, 0, sizeof(r));
    r.stat_id = stat_id;
    r.op = op;
    r.threshold = threshold;
    r.override_fg = override_fg;
    if (override_fg && fg) {
        HudCopyColor(r.fg_color, fg);
    }
    r.override_bg = override_bg;
    if (override_bg && bg) {
        HudCopyColor(r.bg_color, bg);
    }
    r.pulse = pulse;
}

struct hud_widget_type_entry_t {
    hud_widget_type_t type;
    const char *name;
};

const hud_widget_type_entry_t kWidgetTypes[] = {
    { HUD_W_HEALTH,            "health" },
    { HUD_W_ARMOR,             "armor" },
    { HUD_W_AMMO,              "ammo" },
    { HUD_W_AMMO_WARNING,      "ammo_warning" },
    { HUD_W_WEAPON_BAR,        "weapon_bar" },
    { HUD_W_WEAPON_CROSS,      "weapon_cross" },
    { HUD_W_CLOCK,             "clock" },
    { HUD_W_SCORES_TEAM,       "scores_team" },
    { HUD_W_SCORES_INDIVIDUAL, "scores_individual" },
    { HUD_W_ITEM_TIMERS,       "item_timers" },
    { HUD_W_POWERUPS,          "powerups" },
    { HUD_W_OBITUARIES,        "obituaries" },
    { HUD_W_VOICES,            "voices" },
    { HUD_W_CHAT,              "chat" },
    { HUD_W_AWARDS,            "awards" },
    { HUD_W_PICKUP,            "pickup" },
    { HUD_W_POINTED_PLAYER,    "pointed_player" },
    { HUD_W_TEAM_INFO,         "team_info" },
    { HUD_W_TEAM_STATUS,       "team_status" },
    { HUD_W_SPEED,             "speed" },
    { HUD_W_STRAFE,            "strafe" },
    { HUD_W_KEYSTATE,          "keystate" },
    { HUD_W_RACE_TIMERS,       "race_timers" },
    { HUD_W_FPS,               "fps" },
    { HUD_W_NET_ICON,          "net_icon" },
    { HUD_W_CHASING,           "chasing" },
    { HUD_W_HELP_MESSAGE,      "help_message" },
    { HUD_W_DOWNLOAD,          "download" },
    { HUD_W_MINIMAP,           "minimap" },
    { HUD_W_DAMAGE_INDICATOR,  "damage_indicator" },
    { HUD_W_STUNNED,           "stunned" },
    { HUD_W_CROSSHAIR,         "crosshair" },
    { HUD_W_DAMAGE_NUMBERS,    "damage_numbers" },
    { HUD_W_TEAMMATES,         "teammates" },
    { HUD_W_CUSTOM_BOX,        "custom_box" },
    { HUD_W_CUSTOM_BAR,        "custom_bar" },
    { HUD_W_CUSTOM_TEXT,       "custom_text" },
    { HUD_W_CUSTOM_ICON,       "custom_icon" },
    { HUD_W_ZOOM,              "zoom" },
    { HUD_W_EFFECTIVE_HEALTH,  "effective_health" },
};

struct hud_rule_stat_entry_t {
    hud_rule_stat_t stat;
    const char *name;
};

const hud_rule_stat_entry_t kRuleStats[] = {
    { HUD_STAT_NONE,             "none" },
    { HUD_STAT_HEALTH,           "health" },
    { HUD_STAT_ARMOR,            "armor" },
    { HUD_STAT_AMMO,             "ammo" },
    { HUD_STAT_AMMO_LOW,         "ammo_low" },
    { HUD_STAT_PICKUP_ITEM,      "pickup_item" },
    { HUD_STAT_SPEED,            "speed" },
    { HUD_STAT_SCORE,            "score" },
    { HUD_STAT_EFFECTIVE_HEALTH, "effective_health" },
};

} // namespace

void HudWidgetInitDefault(hud_widget_t *w, hud_widget_type_t type)
{
    if (!w) {
        return;
    }

    std::memset(w, 0, sizeof(*w));
    w->parent_index = -1;
    w->type = (type < HUD_W_COUNT) ? type : HUD_W_HEALTH;
    w->enabled = true;
    w->locked = false;
    w->use_safe_area = true;
    w->inherit_vis = false;
    w->z_order = 0;

    w->anchor_h = HUD_ANCHOR_LEFT;
    w->anchor_v = HUD_ANCHOR_TOP;
    w->pivot_h = HUD_ANCHOR_LEFT;
    w->pivot_v = HUD_ANCHOR_TOP;

    w->x = HudDimHu(0.0f);
    w->y = HudDimHu(0.0f);
    w->w = HudDimHu(0.0f);
    w->h = HudDimHu(0.0f);

    HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "default");
    w->style.font_size = 9.0f;
    w->style.font_style = HUD_FONT_NORMAL;
    w->style.text_shadow = false;
    w->style.shadow_offset = HudDimPx(1.0f);
    HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 1.0f);

    HudSetColor(w->style.fg_color, 1.0f, 1.0f, 1.0f, 1.0f);
    HudSetColor(w->style.accent_color, 1.0f, 1.0f, 1.0f, 1.0f);
    HudSetColor(w->style.bg_color, 0.0f, 0.0f, 0.0f, 0.0f);
    HudSetColor(w->style.border_color, 0.0f, 0.0f, 0.0f, 0.0f);
    w->style.border_width = HudDimPx(0.0f);
    w->style.corner_radius = HudDimHu(0.0f);
    w->style.padding_x = 0.0f;
    w->style.padding_y = 0.0f;

    w->style.use_team_color = false;
    w->style.bar_mode = HUD_BAR_NONE;
    w->style.bar_segments = 10;
    w->style.bar_segment_gap = 0.5f;
    w->style.layout_dir = 0;
    w->style.text_align = 0;
    w->style.icon_size = 16.0f;
    w->style.item_spacing = 2.0f;
    w->style.show_icon = true;
    w->style.show_label = false;
    w->style.show_bar = false;
    w->style.show_value = true;
    w->style.numeric_sprites = false;
    w->style.num_rules = 0;
}

void HudProfileInitEmpty(hud_profile_t *profile)
{
    if (!profile) {
        return;
    }

    std::memset(profile, 0, sizeof(*profile));
    profile->scale = 1.0f;
    profile->safe_aspect_max = 16.0f / 9.0f;
    profile->safe_margin = 6.0f;
    profile->editor_grid_size = 2.0f;
    profile->num_widgets = 0;

    for (int i = 0; i < HUD_MAX_WIDGETS; ++i) {
        profile->eval_order[i] = -1;
        profile->draw_order[i] = -1;
    }
}

void HudProfileResetDefault(hud_profile_t *profile)
{
    if (!profile) {
        return;
    }

    HudProfileInitEmpty(profile);
    HudCopyStr(profile->name, sizeof(profile->name), "Warfork Default");
    HudCopyStr(profile->author, sizeof(profile->author), "Warfork Team");

    auto add_widget = [&](const char *id, hud_widget_type_t type) -> hud_widget_t * {
        if (profile->num_widgets >= HUD_MAX_WIDGETS) {
            return nullptr;
        }
        hud_widget_t *w = &profile->widgets[profile->num_widgets++];
        HudWidgetInitDefault(w, type);
        HudCopyStr(w->id, sizeof(w->id), id);
        return w;
    };

    const float c_cyan[4]    = { 0.25f, 0.85f, 1.0f, 1.0f };
    const float c_red_hp[4]  = { 1.0f, 0.25f, 0.25f, 1.0f };
    const float c_low_am[4]  = { 1.0f, 0.6f, 0.6f, 1.0f };
    const float c_red[4]     = { 1.0f, 0.0f, 0.0f, 1.0f };
    const float c_yellow[4]  = { 1.0f, 1.0f, 0.0f, 1.0f };
    const float c_green[4]   = { 0.0f, 1.0f, 0.0f, 1.0f };
    const float c_magenta[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
    const float c_orange[4]  = { 1.0f, 0.5f, 0.0f, 1.0f };
    const float c_aqua[4]    = { 0.0f, 1.0f, 1.0f, 1.0f };

    // 1. Health
    if (hud_widget_t *w = add_widget("health", HUD_W_HEALTH)) {
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(6.0f);
        w->y = HudDimHu(-6.0f);
        w->w = HudDimHu(80.0f);
        w->h = HudDimHu(16.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_RACE_MODE;
        w->style.font_size = 10.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        HudSetColor(w->style.accent_color, 0.25f, 0.85f, 1.0f, 1.0f);
        HudSetColor(w->style.bg_color, 0.05f, 0.06f, 0.09f, 0.65f);
        w->style.border_width = HudDimPx(1.0f);
        HudSetColor(w->style.border_color, 1.0f, 1.0f, 1.0f, 0.12f);
        w->style.corner_radius = HudDimHu(2.0f);
        w->style.bar_mode = HUD_BAR_HORIZONTAL;
        w->style.show_icon = true;
        w->style.show_bar = true;
        w->style.show_value = true;
        HudAddRule(w, HUD_STAT_HEALTH, RULE_LE, 25.0f, true, c_red_hp, false, nullptr, true);
        HudAddRule(w, HUD_STAT_HEALTH, RULE_GT, 100.0f, true, c_cyan, false, nullptr, false);
    }

    // 2. Armor (parented above health)
    if (hud_widget_t *w = add_widget("armor", HUD_W_ARMOR)) {
        HudCopyStr(w->parent_id, sizeof(w->parent_id), "health");
        w->inherit_vis = true;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(-3.0f);
        w->w = HudDimHu(80.0f);
        w->h = HudDimHu(12.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_RACE_MODE;
        w->style.font_size = 8.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        HudSetColor(w->style.accent_color, 0.25f, 0.85f, 1.0f, 1.0f);
        HudSetColor(w->style.bg_color, 0.05f, 0.06f, 0.09f, 0.65f);
        w->style.border_width = HudDimPx(1.0f);
        HudSetColor(w->style.border_color, 1.0f, 1.0f, 1.0f, 0.12f);
        w->style.corner_radius = HudDimHu(2.0f);
        w->style.bar_mode = HUD_BAR_HORIZONTAL;
        w->style.show_icon = true;
        w->style.show_bar = true;
        w->style.show_value = true;
    }

    // 3. Ammo
    if (hud_widget_t *w = add_widget("ammo", HUD_W_AMMO)) {
        w->anchor_h = HUD_ANCHOR_RIGHT;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_RIGHT;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(-6.0f);
        w->y = HudDimHu(-6.0f);
        w->w = HudDimHu(64.0f);
        w->h = HudDimHu(20.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_RACE_MODE;
        w->style.font_size = 10.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        HudSetColor(w->style.accent_color, 0.25f, 0.85f, 1.0f, 1.0f);
        HudSetColor(w->style.bg_color, 0.05f, 0.06f, 0.09f, 0.65f);
        w->style.border_width = HudDimPx(1.0f);
        HudSetColor(w->style.border_color, 1.0f, 1.0f, 1.0f, 0.12f);
        w->style.corner_radius = HudDimHu(2.0f);
        w->style.bar_mode = HUD_BAR_HORIZONTAL;
        w->style.show_icon = true;
        w->style.show_bar = true;
        w->style.show_value = true;
        HudAddRule(w, HUD_STAT_AMMO_LOW, RULE_EQ, 1.0f, true, c_low_am, false, nullptr, false);
    }

    // 4. Ammo Warning
    if (hud_widget_t *w = add_widget("ammo_warning", HUD_W_AMMO_WARNING)) {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(-42.0f);
        w->w = HudDimHu(96.0f);
        w->h = HudDimHu(12.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_INSTAGIB | HUD_VIS_RACE_MODE;
        w->style.font_size = 8.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        w->style.text_align = 1;
        HudSetColor(w->style.fg_color, 1.0f, 0.35f, 0.25f, 1.0f);
    }

    // 5. Weapon Bar
    if (hud_widget_t *w = add_widget("weapon_bar", HUD_W_WEAPON_BAR)) {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(-6.0f);
        w->w = HudDimHu(160.0f);
        w->h = HudDimHu(18.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_INSTAGIB | HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL;
        w->style.layout_dir = 0;
        w->style.icon_size = 15.0f;
        w->style.item_spacing = 2.0f;
        w->style.font_size = 5.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
    }

    // 6. Weapon Cross
    if (hud_widget_t *w = add_widget("weapon_cross", HUD_W_WEAPON_CROSS)) {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_MIDDLE;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(0.0f);
        w->w = HudDimHu(80.0f);
        w->h = HudDimHu(80.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_INSTAGIB | HUD_VIS_RACE_MODE;
        w->style.icon_size = 14.0f;
        w->style.item_spacing = 2.0f;
        w->style.font_size = 6.0f;
        w->style.font_style = HUD_FONT_BOLD;
    }

    // 7. Clock (with 6 symbolic pickup_item rules)
    if (hud_widget_t *w = add_widget("clock", HUD_W_CLOCK)) {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(4.0f);
        w->w = HudDimHu(54.0f);
        w->h = HudDimHu(16.0f);
        w->vis_forbid = HUD_VIS_TUTORIAL;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "Virtue");
        w->style.font_size = 12.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        w->style.text_align = 1;
        w->style.show_label = true;
        HudAddRule(w, HUD_STAT_PICKUP_ITEM, RULE_EQ, (float)HUD_ITEM_ARMOR_RA,      true, c_red,     false, nullptr, false);
        HudAddRule(w, HUD_STAT_PICKUP_ITEM, RULE_EQ, (float)HUD_ITEM_ARMOR_YA,      true, c_yellow,  false, nullptr, false);
        HudAddRule(w, HUD_STAT_PICKUP_ITEM, RULE_EQ, (float)HUD_ITEM_ARMOR_GA,      true, c_green,   false, nullptr, false);
        HudAddRule(w, HUD_STAT_PICKUP_ITEM, RULE_EQ, (float)HUD_ITEM_HEALTH_MEGA,   true, c_magenta, false, nullptr, false);
        HudAddRule(w, HUD_STAT_PICKUP_ITEM, RULE_EQ, (float)HUD_ITEM_POWERUP_QUAD,  true, c_orange,  false, nullptr, false);
        HudAddRule(w, HUD_STAT_PICKUP_ITEM, RULE_EQ, (float)HUD_ITEM_POWERUP_SHELL, true, c_aqua,    false, nullptr, false);
    }

    // 8. Team Scores
    if (hud_widget_t *w = add_widget("scores_team", HUD_W_SCORES_TEAM)) {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(2.0f);
        w->w = HudDimHu(180.0f);
        w->h = HudDimHu(16.0f);
        w->vis_gametype_any = HUD_VIS_TEAM_MODE;
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL;
        w->style.font_size = 10.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        w->style.use_team_color = true;
        w->style.item_spacing = 72.0f;
    }

    // 9. Individual Score
    if (hud_widget_t *w = add_widget("scores_individual", HUD_W_SCORES_INDIVIDUAL)) {
        w->anchor_h = HUD_ANCHOR_RIGHT;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_RIGHT;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(-6.0f);
        w->y = HudDimHu(-32.0f);
        w->w = HudDimHu(72.0f);
        w->h = HudDimHu(14.0f);
        w->vis_gametype_any = HUD_VIS_FFA_MODE;
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL;
        w->style.font_size = 8.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        w->style.show_label = true;
    }

    // 10. Powerups
    if (hud_widget_t *w = add_widget("powerups", HUD_W_POWERUPS)) {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(-64.0f);
        w->w = HudDimHu(72.0f);
        w->h = HudDimHu(20.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL;
        w->style.icon_size = 18.0f;
        w->style.item_spacing = 3.0f;
        w->style.font_size = 8.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
    }

    // 11. Pickup Notice
    if (hud_widget_t *w = add_widget("pickup", HUD_W_PICKUP)) {
        w->anchor_h = HUD_ANCHOR_RIGHT;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_RIGHT;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(-6.0f);
        w->y = HudDimHu(-52.0f);
        w->w = HudDimHu(96.0f);
        w->h = HudDimHu(14.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL;
        w->style.font_size = 7.0f;
        w->style.text_shadow = true;
        w->style.show_icon = true;
        w->style.show_label = true;
    }

    // 12. Stunned
    if (hud_widget_t *w = add_widget("stunned", HUD_W_STUNNED)) {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_MIDDLE;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(-48.0f);
        w->w = HudDimHu(80.0f);
        w->h = HudDimHu(14.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_RACE_MODE;
        w->style.font_size = 10.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        w->style.text_align = 1;
        HudSetColor(w->style.fg_color, 1.0f, 0.2f, 0.2f, 1.0f);
    }

    // 13. Damage Indicator
    if (hud_widget_t *w = add_widget("damage_indicator", HUD_W_DAMAGE_INDICATOR)) {
        w->use_safe_area = false;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_MIDDLE;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(0.0f);
        w->w = HudDimPct(100.0f);
        w->h = HudDimPct(100.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
    }

    // 14. Crosshair
    if (hud_widget_t *w = add_widget("crosshair", HUD_W_CROSSHAIR)) {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_MIDDLE;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(0.0f);
        w->w = HudDimHu(24.0f);
        w->h = HudDimHu(24.0f);
        w->z_order = 10;
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
    }

    // 15. Item Timers
    if (hud_widget_t *w = add_widget("item_timers", HUD_W_ITEM_TIMERS)) {
        w->z_order = 10;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(5.0f);
        w->y = HudDimHu(132.0f);
        w->w = HudDimHu(48.0f);
        w->h = HudDimHu(144.0f);
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL | HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 8.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        w->style.icon_size = 14.4f;
        w->style.item_spacing = 3.6f;
        w->style.show_icon = true;
        w->style.show_value = true;
        w->style.numeric_sprites = true;
    }

    // 16. Obituaries
    if (hud_widget_t *w = add_widget("obituaries", HUD_W_OBITUARIES)) {
        w->z_order = 5;
        w->anchor_h = HUD_ANCHOR_RIGHT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_RIGHT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(-3.0f);
        w->y = HudDimHu(18.0f);
        w->w = HudDimHu(180.0f);
        w->h = HudDimHu(72.0f);
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL | HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "Virtue");
        w->style.font_size = 7.2f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        w->style.text_align = 2;
        w->style.icon_size = 9.6f;
        w->style.item_spacing = 2.0f;
        w->style.show_icon = true;
    }

    // 17. Voices
    if (hud_widget_t *w = add_widget("voices", HUD_W_VOICES)) {
        w->z_order = 10;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_MIDDLE;
        w->x = HudDimHu(6.0f);
        w->y = HudDimHu(0.0f);
        w->w = HudDimHu(150.0f);
        w->h = HudDimHu(72.0f);
        w->vis_forbid = HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 7.2f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        w->style.icon_size = 10.8f;
        w->style.item_spacing = 2.0f;
        w->style.show_icon = true;
    }

    // 18. Chat
    if (hud_widget_t *w = add_widget("chat", HUD_W_CHAT)) {
        w->z_order = 20;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(6.0f);
        w->y = HudDimHu(-72.0f);
        w->w = HudDimHu(360.0f);
        w->h = HudDimHu(78.0f);
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 7.2f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        HudSetColor(w->style.bg_color, 0.0f, 0.0f, 0.0f, 0.75f);
        w->style.padding_x = 4.2f;
        w->style.padding_y = 3.6f;
        HudCopyStr(w->param_str, sizeof(w->param_str), "gfx/2d/chat1");
    }

    // 19. Awards
    if (hud_widget_t *w = add_widget("awards", HUD_W_AWARDS)) {
        w->z_order = 25;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(66.0f);
        w->w = HudDimHu(240.0f);
        w->h = HudDimHu(36.0f);
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "Hemi Head");
        w->style.font_size = 12.0f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        w->style.text_align = 1;
    }

    // 20. Pointed Player
    if (hud_widget_t *w = add_widget("pointed_player", HUD_W_POINTED_PLAYER)) {
        w->z_order = 15;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_MIDDLE;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(20.0f);
        w->w = HudDimHu(120.0f);
        w->h = HudDimHu(22.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 7.2f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        w->style.text_align = 1;
        w->style.bar_mode = HUD_BAR_HORIZONTAL;
        w->style.show_bar = true;
    }

    // 21. Team Info
    if (hud_widget_t *w = add_widget("team_info", HUD_W_TEAM_INFO)) {
        w->z_order = 10;
        w->anchor_h = HUD_ANCHOR_RIGHT;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_RIGHT;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(-3.0f);
        w->y = HudDimHu(-64.0f);
        w->w = HudDimHu(180.0f);
        w->h = HudDimHu(96.0f);
        w->vis_gametype_any = HUD_VIS_TEAM_MODE;
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL | HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 8.2f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        HudSetColor(w->style.fg_color, 1.0f, 1.0f, 1.0f, 0.9f);
        w->style.text_align = 2;
        w->style.show_icon = true;
        w->style.show_value = true;
    }

    // 22. Team Status
    if (hud_widget_t *w = add_widget("team_status", HUD_W_TEAM_STATUS)) {
        w->z_order = 12;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(22.0f);
        w->w = HudDimHu(240.0f);
        w->h = HudDimHu(28.0f);
        w->vis_gametype_any = HUD_VIS_TEAM_MODE;
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL | HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 7.2f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        w->style.text_align = 1;
        w->style.show_icon = true;
        w->style.show_bar = true;
        w->style.show_value = true;
    }

    // 23. Speed
    if (hud_widget_t *w = add_widget("speed", HUD_W_SPEED)) {
        w->z_order = 10;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(-1.2f);
        w->w = HudDimHu(48.0f);
        w->h = HudDimHu(7.2f);
        w->vis_forbid = HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 8.0f;
        w->style.font_style = HUD_FONT_BOLD;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        w->style.text_align = 1;
        w->style.show_value = true;
        w->style.numeric_sprites = true;
    }

    // 24. Strafe
    if (hud_widget_t *w = add_widget("strafe", HUD_W_STRAFE)) {
        w->use_safe_area = false;
        w->z_order = 15;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimPx(0.0f);
        w->y = HudDimPx(0.0f);
        w->w = HudDimPct(100.0f);
        w->h = HudDimPct(100.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING;
        w->vis_forbid = HUD_VIS_POSTMATCH;
        w->param_int[0] = 1;
    }

    // 25. Keystate
    if (hud_widget_t *w = add_widget("keystate", HUD_W_KEYSTATE)) {
        w->z_order = 10;
        w->anchor_h = HUD_ANCHOR_RIGHT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_RIGHT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(-24.0f);
        w->y = HudDimHu(139.2f);
        w->w = HudDimHu(58.0f);
        w->h = HudDimHu(78.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_SCOREBOARD | HUD_VIS_POSTMATCH;
        w->style.icon_size = 18.0f;
        w->style.item_spacing = 1.0f;
        w->style.show_icon = true;
    }

    // 26. Race Timers
    if (hud_widget_t *w = add_widget("race_timers", HUD_W_RACE_TIMERS)) {
        w->z_order = 12;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(-66.0f);
        w->w = HudDimHu(280.0f);
        w->h = HudDimHu(28.0f);
        w->vis_gametype_any = HUD_VIS_RACE_MODE;
        w->vis_forbid = HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 7.2f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        w->style.text_align = 1;
        w->style.show_label = true;
        w->style.show_value = true;
    }

    // 27. FPS
    if (hud_widget_t *w = add_widget("fps", HUD_W_FPS)) {
        w->z_order = 10;
        w->anchor_h = HUD_ANCHOR_RIGHT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_RIGHT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(-1.2f);
        w->y = HudDimHu(1.2f);
        w->w = HudDimHu(48.0f);
        w->h = HudDimHu(7.2f);
        w->vis_forbid = HUD_VIS_POSTMATCH;
        w->style.text_align = 2;
        w->style.show_value = true;
        w->style.numeric_sprites = true;
    }

    // 28. Net Icon
    if (hud_widget_t *w = add_widget("net_icon", HUD_W_NET_ICON)) {
        w->z_order = 20;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_MIDDLE;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(90.0f);
        w->w = HudDimHu(28.8f);
        w->h = HudDimHu(28.8f);
        w->vis_forbid = HUD_VIS_DEMO | HUD_VIS_POSTMATCH;
        w->style.show_icon = true;
    }

    // 29. Chasing
    if (hud_widget_t *w = add_widget("chasing", HUD_W_CHASING)) {
        w->z_order = 15;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_BOTTOM;
        w->x = HudDimHu(5.0f);
        w->y = HudDimHu(-47.0f);
        w->w = HudDimHu(140.0f);
        w->h = HudDimHu(16.0f);
        w->vis_viewer_any = HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 12.0f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        HudSetColor(w->style.accent_color, 0.8f, 0.7f, 0.3f, 0.8f);
        w->style.icon_size = 14.4f;
        w->style.show_icon = true;
    }

    // 30. Help Message
    if (hud_widget_t *w = add_widget("help_message", HUD_W_HELP_MESSAGE)) {
        w->z_order = 25;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(54.0f);
        w->w = HudDimHu(360.0f);
        w->h = HudDimHu(64.0f);
        w->vis_forbid = HUD_VIS_SCOREBOARD | HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 8.0f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        HudSetColor(w->style.fg_color, 1.0f, 1.0f, 1.0f, 0.65f);
        w->style.text_align = 1;
    }

    // 31. Download
    if (hud_widget_t *w = add_widget("download", HUD_W_DOWNLOAD)) {
        w->z_order = 30;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_MIDDLE;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(90.0f);
        w->w = HudDimHu(128.0f);
        w->h = HudDimHu(17.0f);
        w->vis_forbid = HUD_VIS_POSTMATCH;
        HudCopyStr(w->style.font_family, sizeof(w->style.font_family), "con_fontSystem");
        w->style.font_size = 7.2f;
        w->style.text_shadow = true;
        w->style.shadow_offset = HudDimHu(0.6f);
        HudSetColor(w->style.shadow_color, 0.0f, 0.0f, 0.0f, 0.85f);
        HudSetColor(w->style.accent_color, 1.0f, 0.5f, 0.0f, 1.0f);
        HudSetColor(w->style.bg_color, 1.0f, 0.5f, 0.0f, 0.35f);
        w->style.bar_mode = HUD_BAR_HORIZONTAL;
        w->style.show_bar = true;
        w->style.show_label = true;
        w->style.show_value = true;
    }

    // 32. Minimap
    if (hud_widget_t *w = add_widget("minimap", HUD_W_MINIMAP)) {
        w->z_order = 5;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(1.0f);
        w->y = HudDimHu(1.0f);
        w->w = HudDimHu(132.0f);
        w->h = HudDimHu(132.0f);
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL | HUD_VIS_SCOREBOARD | HUD_VIS_POSTMATCH;
        HudSetColor(w->style.fg_color, 0.8f, 0.8f, 0.8f, 1.0f);
        w->param_int[0] = 1;
        w->param_int[1] = 0;
    }

    // 33. Damage Numbers
    if (hud_widget_t *w = add_widget("damage_numbers", HUD_W_DAMAGE_NUMBERS)) {
        w->use_safe_area = false;
        w->z_order = -9;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimPx(0.0f);
        w->y = HudDimPx(0.0f);
        w->w = HudDimPct(100.0f);
        w->h = HudDimPct(100.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_POSTMATCH;
    }

    // 34. Teammates
    if (hud_widget_t *w = add_widget("teammates", HUD_W_TEAMMATES)) {
        w->use_safe_area = false;
        w->z_order = -8;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimPx(0.0f);
        w->y = HudDimPx(0.0f);
        w->w = HudDimPct(100.0f);
        w->h = HudDimPct(100.0f);
        w->vis_gametype_any = HUD_VIS_TEAM_MODE;
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL | HUD_VIS_SCOREBOARD | HUD_VIS_POSTMATCH;
    }

    // 35. Scoreboard Dim
    if (hud_widget_t *w = add_widget("scoreboard_dim", HUD_W_CUSTOM_BOX)) {
        w->use_safe_area = false;
        w->z_order = -20;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimPx(0.0f);
        w->y = HudDimPx(0.0f);
        w->w = HudDimPct(100.0f);
        w->h = HudDimPct(100.0f);
        w->vis_state_all = HUD_VIS_SCOREBOARD;
        HudSetColor(w->style.bg_color, 0.0f, 0.0f, 0.0f, 0.3f);
    }

    // 36. Top Bar
    if (hud_widget_t *w = add_widget("top_bar", HUD_W_CUSTOM_ICON)) {
        w->use_safe_area = true;
        w->z_order = -5;
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_CENTER;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimHu(0.0f);
        w->y = HudDimHu(0.0f);
        w->w = HudDimHu(237.0f);
        w->h = HudDimHu(24.0f);
        w->vis_gametype_any = HUD_VIS_TEAM_MODE;
        w->vis_forbid = HUD_VIS_RACE_MODE | HUD_VIS_TUTORIAL | HUD_VIS_POSTMATCH;
        HudSetColor(w->style.fg_color, 1.0f, 1.0f, 1.0f, 0.25f);
        w->style.use_team_color = true;
        HudCopyStr(w->param_str, sizeof(w->param_str), "gfx/hud/default/top_bar");
    }

    // 37. Zoom Overlay
    if (hud_widget_t *w = add_widget("zoom", HUD_W_ZOOM)) {
        w->use_safe_area = false;
        w->z_order = -25;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h = HUD_ANCHOR_LEFT;
        w->pivot_v = HUD_ANCHOR_TOP;
        w->x = HudDimPx(0.0f);
        w->y = HudDimPx(0.0f);
        w->w = HudDimPct(100.0f);
        w->h = HudDimPct(100.0f);
        w->vis_viewer_any = HUD_VIS_PLAYING | HUD_VIS_CHASING;
        w->vis_forbid = HUD_VIS_POSTMATCH;
        HudSetColor(w->style.fg_color, 0.0f, 1.0f, 1.0f, 1.0f);
    }

    HudResolveParents(profile);
}

void HudResolveParents(hud_profile_t *profile, hud_log_fn log, void *user)
{
    if (!profile) {
        return;
    }

    if (profile->num_widgets < 0) {
        profile->num_widgets = 0;
    } else if (profile->num_widgets > HUD_MAX_WIDGETS) {
        profile->num_widgets = HUD_MAX_WIDGETS;
    }

    const int n = profile->num_widgets;

    // 1. Resolve parent_id -> parent_index (reject self-parenting)
    for (int i = 0; i < n; ++i) {
        hud_widget_t &w = profile->widgets[i];
        w.parent_index = -1;
        if (w.parent_id[0] == '\0') {
            continue;
        }
        int found = -1;
        for (int j = 0; j < n; ++j) {
            if (profile->widgets[j].id[0] != '\0' &&
                std::strcmp(profile->widgets[j].id, w.parent_id) == 0) {
                found = j;
                break;
            }
        }
        if (found == i) {
            HudLogf(log, user, "HUD: widget '%s' cannot parent to itself; detaching", w.id);
            w.parent_id[0] = '\0';
            w.parent_index = -1;
        } else if (found < 0) {
            HudLogf(log, user, "HUD: widget '%s' references unknown parent '%s'; detaching",
                    w.id, w.parent_id);
            w.parent_index = -1;
        } else {
            w.parent_index = (std::int16_t)found;
        }
    }

    // 2. Detect and break parent cycles (0 = unvisited, 1 = visiting, 2 = done)
    std::uint8_t state[HUD_MAX_WIDGETS];
    std::memset(state, 0, sizeof(state));

    for (int i = 0; i < n; ++i) {
        if (state[i] != 0) {
            continue;
        }
        int chain[HUD_MAX_WIDGETS];
        int chain_len = 0;
        int cur = i;
        while (cur >= 0 && cur < n && state[cur] == 0) {
            state[cur] = 1;
            chain[chain_len++] = cur;
            const int p = profile->widgets[cur].parent_index;
            if (p >= 0 && p < n && state[p] == 1) {
                HudLogf(log, user,
                        "HUD: cycle detected at widget '%s' -> '%s'; breaking parent link",
                        profile->widgets[cur].id, profile->widgets[p].id);
                profile->widgets[cur].parent_index = -1;
                profile->widgets[cur].parent_id[0] = '\0';
                break;
            }
            cur = p;
        }
        for (int k = 0; k < chain_len; ++k) {
            state[chain[k]] = 2;
        }
    }

    // 3. Build topological eval_order[] (parents before children, deterministic declaration tie-break)
    bool placed[HUD_MAX_WIDGETS];
    std::memset(placed, 0, sizeof(placed));
    int eval_count = 0;

    while (eval_count < n) {
        bool progress = false;
        for (int i = 0; i < n; ++i) {
            if (placed[i]) {
                continue;
            }
            const int p = profile->widgets[i].parent_index;
            if (p < 0 || p >= n || placed[p]) {
                profile->eval_order[eval_count++] = (std::int16_t)i;
                placed[i] = true;
                progress = true;
            }
        }
        if (!progress) {
            // Defensive fallback (should be unreachable after cycle breaking)
            for (int i = 0; i < n; ++i) {
                if (!placed[i]) {
                    profile->eval_order[eval_count++] = (std::int16_t)i;
                    placed[i] = true;
                }
            }
            break;
        }
    }

    // 4. Build draw_order[] sorted ascending by z_order (stable by declaration index)
    for (int i = 0; i < n; ++i) {
        profile->draw_order[i] = (std::int16_t)i;
    }
    for (int i = 1; i < n; ++i) {
        const std::int16_t key = profile->draw_order[i];
        const std::int16_t key_z = profile->widgets[key].z_order;
        int j = i - 1;
        while (j >= 0 && profile->widgets[profile->draw_order[j]].z_order > key_z) {
            profile->draw_order[j + 1] = profile->draw_order[j];
            --j;
        }
        profile->draw_order[j + 1] = key;
    }

    for (int i = n; i < HUD_MAX_WIDGETS; ++i) {
        profile->eval_order[i] = -1;
        profile->draw_order[i] = -1;
    }
}

std::uint32_t HudComputeVisibilityMask(const hud_telemetry_t *telem)
{
    if (!telem) {
        return 0u;
    }

    std::uint32_t mask = 0u;
    if (telem->is_playing)          mask |= HUD_VIS_PLAYING;
    if (telem->is_spectating)       mask |= HUD_VIS_SPECTATING;
    if (telem->is_chasing)          mask |= HUD_VIS_CHASING;

    if (telem->team_based)          mask |= HUD_VIS_TEAM_MODE;
    if (telem->individual_gametype || (!telem->team_based && !telem->race && !telem->tutorial)) {
        mask |= HUD_VIS_FFA_MODE;
    }
    if (telem->race)                mask |= HUD_VIS_RACE_MODE;
    if (telem->instagib)            mask |= HUD_VIS_INSTAGIB;
    if (telem->tutorial)            mask |= HUD_VIS_TUTORIAL;

    if (telem->warmup)              mask |= HUD_VIS_WARMUP;
    if (telem->postmatch)           mask |= HUD_VIS_POSTMATCH;
    if (telem->scoreboard_shown)    mask |= HUD_VIS_SCOREBOARD;
    if (telem->demo_playing)        mask |= HUD_VIS_DEMO;

    return mask;
}

bool HudEvalVisibility(const hud_widget_t *w, std::uint32_t active_vis_mask)
{
    if (!w || !w->enabled) {
        return false;
    }

    const std::uint32_t viewer_any = w->vis_viewer_any & HUD_VIS_VIEWER_MASK;
    if (viewer_any != 0u && (active_vis_mask & viewer_any) == 0u) {
        return false;
    }

    const std::uint32_t gametype_any = w->vis_gametype_any & HUD_VIS_GAMETYPE_MASK;
    if (gametype_any != 0u && (active_vis_mask & gametype_any) == 0u) {
        return false;
    }

    const std::uint32_t state_all = w->vis_state_all & HUD_VIS_STATE_MASK;
    if (state_all != 0u && (active_vis_mask & state_all) != state_all) {
        return false;
    }

    if ((active_vis_mask & w->vis_forbid) != 0u) {
        return false;
    }

    return true;
}

int HudComputeEffectiveHealth(const hud_telemetry_t *telem)
{
    if (!telem || telem->health == HUD_STAT_NOTSET) {
        return HUD_STAT_NOTSET;
    }
    if (telem->health <= 0) {
        return 0;
    }
    if (telem->instagib || telem->armor <= 0) {
        return telem->health;
    }

    // Matches Warfork G_CheckArmor (ARMOR_PROTECTION = 0.66, ARMOR_DEGRADATION = 0.66):
    //   EHP = min(H + (p/d)*A, H / (1 - p)) = min(H + A, H / 0.34)
    static const float kArmorProtection  = 0.66f;
    static const float kArmorDegradation = 0.66f;
    const float h = static_cast<float>(telem->health);
    const float a = static_cast<float>(telem->armor);
    const float ehp_armor = h + (kArmorProtection / kArmorDegradation) * a;
    const float ehp_hp    = h / (1.0f - kArmorProtection);
    const float ehp       = (ehp_armor < ehp_hp) ? ehp_armor : ehp_hp;
    return HudSafeRoundInt(ehp);
}

void HudEvalColorRules(const hud_widget_t *w, const hud_telemetry_t *telem,
                       float out_fg[4], float out_bg[4], bool *out_pulse)
{
    if (!w) {
        if (out_pulse) {
            *out_pulse = false;
        }
        return;
    }

    if (out_fg) {
        HudCopyColor(out_fg, w->style.fg_color);
    }
    if (out_bg) {
        HudCopyColor(out_bg, w->style.bg_color);
    }
    if (out_pulse) {
        *out_pulse = false;
    }

    if (!telem) {
        return;
    }

    const int n = (w->style.num_rules < HUD_MAX_RULES) ? (int)w->style.num_rules : HUD_MAX_RULES;
    for (int i = 0; i < n; ++i) {
        const hud_color_rule_t &r = w->style.rules[i];
        if (!std::isfinite(r.threshold)) {
            continue;
        }

        float val = 0.0f;
        bool valid_stat = true;
        switch (r.stat_id) {
        case HUD_STAT_HEALTH:
            val = (float)telem->health;
            break;
        case HUD_STAT_ARMOR:
            val = (float)telem->armor;
            break;
        case HUD_STAT_AMMO:
            val = (float)telem->ammo;
            break;
        case HUD_STAT_AMMO_LOW:
            val = (telem->ammo > 0 && telem->ammo < telem->ammo_low) ? 1.0f : 0.0f;
            break;
        case HUD_STAT_PICKUP_ITEM:
            val = (telem->show_pickup > 0) ? (float)telem->pickup_item : 0.0f;
            break;
        case HUD_STAT_SPEED:
            val = (float)telem->speed;
            break;
        case HUD_STAT_SCORE:
            val = (float)telem->score;
            break;
        case HUD_STAT_EFFECTIVE_HEALTH: {
            const int ehp = HudComputeEffectiveHealth(telem);
            if (ehp == HUD_STAT_NOTSET) {
                valid_stat = false;
            } else {
                val = (float)ehp;
            }
            break;
        }
        case HUD_STAT_NONE:
        default:
            valid_stat = false;
            break;
        }

        if (!valid_stat || !std::isfinite(val)) {
            continue;
        }

        const bool eq = std::fabs(val - r.threshold) <= 1e-5f;
        bool matched = false;
        switch (r.op) {
        case RULE_LT:
            matched = (val < r.threshold);
            break;
        case RULE_LE:
            matched = (val <= r.threshold);
            break;
        case RULE_GT:
            matched = (val > r.threshold);
            break;
        case RULE_GE:
            matched = (val >= r.threshold);
            break;
        case RULE_EQ:
            matched = eq;
            break;
        case RULE_NE:
            matched = !eq;
            break;
        default:
            matched = false;
            break;
        }

        if (matched) {
            if (r.override_fg && out_fg) {
                HudCopyColor(out_fg, r.fg_color);
            }
            if (r.override_bg && out_bg) {
                HudCopyColor(out_bg, r.bg_color);
            }
            if (r.pulse && out_pulse) {
                *out_pulse = true;
            }
        }
    }
}

const char *HudWidgetTypeToName(hud_widget_type_t type)
{
    for (std::size_t i = 0; i < sizeof(kWidgetTypes) / sizeof(kWidgetTypes[0]); ++i) {
        if (kWidgetTypes[i].type == type) {
            return kWidgetTypes[i].name;
        }
    }
    return "unknown";
}

bool HudWidgetTypeFromName(const char *name, hud_widget_type_t *out_type)
{
    if (!name) {
        return false;
    }
    for (std::size_t i = 0; i < sizeof(kWidgetTypes) / sizeof(kWidgetTypes[0]); ++i) {
        if (HudStrIEq(kWidgetTypes[i].name, name)) {
            if (out_type) {
                *out_type = kWidgetTypes[i].type;
            }
            return true;
        }
    }
    return false;
}

const char *HudRuleStatToName(hud_rule_stat_t stat)
{
    for (std::size_t i = 0; i < sizeof(kRuleStats) / sizeof(kRuleStats[0]); ++i) {
        if (kRuleStats[i].stat == stat) {
            return kRuleStats[i].name;
        }
    }
    return "none";
}

bool HudRuleStatFromName(const char *name, hud_rule_stat_t *out_stat)
{
    if (!name) {
        return false;
    }
    for (std::size_t i = 0; i < sizeof(kRuleStats) / sizeof(kRuleStats[0]); ++i) {
        if (HudStrIEq(kRuleStats[i].name, name)) {
            if (out_stat) {
                *out_stat = kRuleStats[i].stat;
            }
            return true;
        }
    }
    return false;
}
