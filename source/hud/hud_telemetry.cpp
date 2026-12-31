#include "hud_telemetry.h"

#include <cstdio>
#include <cstring>

namespace {

void SetColor4(float dst[4], float r, float g, float b, float a)
{
    dst[0] = r;
    dst[1] = g;
    dst[2] = b;
    dst[3] = a;
}

void CopyStringSafe(char *dst, std::size_t cap, const char *src)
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

void PopulateWeaponDefaults(hud_telemetry_t *out, bool instagib, bool full_arsenal)
{
    // Matches weapondefs ammo_max / ammo_low values in gameshared
    static const int kAmmoMax[HUD_NUM_WEAPONS] = {
        0,   // HUD_WEAP_NONE
        1,   // HUD_WEAP_GUNBLADE
        100, // HUD_WEAP_MACHINEGUN
        20,  // HUD_WEAP_RIOTGUN
        20,  // HUD_WEAP_GRENADELAUNCHER
        20,  // HUD_WEAP_ROCKETLAUNCHER
        150, // HUD_WEAP_PLASMAGUN
        150, // HUD_WEAP_LASERGUN
        15,  // HUD_WEAP_ELECTROBOLT
        10   // HUD_WEAP_INSTAGUN
    };
    static const int kAmmoLow[HUD_NUM_WEAPONS] = {
        0, 0, 20, 5, 5, 5, 30, 30, 4, 3
    };
    static const int kStrongSample[HUD_NUM_WEAPONS] = {
        0, 1, 50, 10, 8, 12, 65, 90, 6, 1
    };
    static const int kWeakSample[HUD_NUM_WEAPONS] = {
        0, 0, 50, 10, 10, 10, 40, 50, 5, 0
    };

    for (int i = 1; i < HUD_NUM_WEAPONS; ++i) {
        hud_weapon_slot_t &slot = out->weapons[i];
        slot.ammo_max = kAmmoMax[i];
        slot.ammo_low = kAmmoLow[i];

        if (instagib) {
            slot.owned = (i == HUD_WEAP_INSTAGUN);
            slot.ammo_strong = (i == HUD_WEAP_INSTAGUN) ? 1 : 0;
            slot.ammo_weak = 0;
        } else if (full_arsenal) {
            slot.owned = (i != HUD_WEAP_INSTAGUN);
            slot.ammo_strong = (i != HUD_WEAP_INSTAGUN) ? kStrongSample[i] : 0;
            slot.ammo_weak = (i != HUD_WEAP_INSTAGUN) ? kWeakSample[i] : 0;
        } else {
            slot.owned = (i == HUD_WEAP_GUNBLADE || i == HUD_WEAP_ROCKETLAUNCHER || i == HUD_WEAP_ELECTROBOLT);
            slot.ammo_strong = slot.owned ? kStrongSample[i] : 0;
            slot.ammo_weak = slot.owned ? kWeakSample[i] : 0;
        }
    }
}

void SyncActiveWeaponFromSlot(hud_telemetry_t *out)
{
    if (out->weapon > HUD_WEAP_NONE && out->weapon < HUD_NUM_WEAPONS) {
        const hud_weapon_slot_t &slot = out->weapons[out->weapon];
        out->ammo = slot.ammo_strong;
        out->weak_ammo = slot.ammo_weak;
        out->ammo_low = slot.ammo_low;
        out->ammo_max = slot.ammo_max;
    } else {
        out->ammo = 0;
        out->weak_ammo = 0;
        out->ammo_low = 0;
        out->ammo_max = 0;
    }
}

} // namespace

void HudTelemetryInit(hud_telemetry_t *out)
{
    if (!out) {
        return;
    }

    std::memset(out, 0, sizeof(*out));

    out->match_state = HUD_MATCH_NONE;

    out->health = HUD_STAT_NOTSET;
    out->score = HUD_STAT_NOTSET;
    out->score_alpha = HUD_STAT_NOTSET;
    out->score_beta = HUD_STAT_NOTSET;
    out->race_time_self = HUD_STAT_NOTSET;
    out->race_time_best = HUD_STAT_NOTSET;
    out->race_time_record = HUD_STAT_NOTSET;
    out->race_time_alpha = HUD_STAT_NOTSET;
    out->race_time_beta = HUD_STAT_NOTSET;

    out->team = HUD_TEAM_SPECTATOR;
    out->real_team = HUD_TEAM_SPECTATOR;
    SetColor4(out->team_color, 1.0f, 1.0f, 1.0f, 1.0f);
    SetColor4(out->team_alpha_color, 1.0f, 1.0f, 1.0f, 1.0f);
    SetColor4(out->team_beta_color, 1.0f, 1.0f, 1.0f, 1.0f);

    out->instagun_charge = -1;

    out->crosshair_index = 1;
    out->crosshair_size = 24;
    SetColor4(out->crosshair_color, 1.0f, 1.0f, 1.0f, 1.0f);
    out->crosshair_strong_index = 0;
    out->crosshair_strong_size = 24;
    SetColor4(out->crosshair_strong_color, 1.0f, 1.0f, 1.0f, 1.0f);
    CopyStringSafe(out->crosshair_font, sizeof(out->crosshair_font), "Warsow Crosshairs");

    out->show_hud = 1;
    out->show_awards = 1;
    out->show_pickup = 1;
    out->show_pointed_player = 1;
    out->show_team_locations = 1;
    out->show_timer = 1;
    out->show_weapon_bar = 1;
    out->show_help = 1;
    out->show_teammates = 1;
    out->show_damage_numbers = 1;
    out->enable_voice = true;
    out->has_keyboard = true;
    out->help_message_age_ms = -1;
}

void HudTelemetryMakeMock(hud_telemetry_t *out, hud_mock_preset_t preset, unsigned int time_ms)
{
    if (!out) {
        return;
    }

    HudTelemetryInit(out);

    out->time_ms = time_ms;
    out->real_time_ms = time_ms;
    out->match_state = HUD_MATCH_PLAYTIME;
    out->clock_ms = 512000; // 08:32

    SetColor4(out->team_alpha_color, 0.90f, 0.22f, 0.22f, 1.0f);
    SetColor4(out->team_beta_color, 0.22f, 0.50f, 0.95f, 1.0f);
    SetColor4(out->team_color, 1.0f, 1.0f, 1.0f, 1.0f);
    CopyStringSafe(out->team_alpha_name, sizeof(out->team_alpha_name), "ALPHA");
    CopyStringSafe(out->team_beta_name, sizeof(out->team_beta_name), "BETA");

    out->crosshair_index = 1;
    out->crosshair_size = 24;
    SetColor4(out->crosshair_color, 1.0f, 1.0f, 1.0f, 1.0f);
    out->crosshair_strong_index = 2;
    out->crosshair_strong_size = 24;
    SetColor4(out->crosshair_strong_color, 0.2f, 0.9f, 1.0f, 1.0f);
    out->crosshair_is_strong = true;

    out->show_hud = 1;
    out->show_fps = 1;
    out->show_speed = 1;
    out->show_obituaries = 1;
    out->show_awards = 1;
    out->show_pickup = 1;
    out->show_pointed_player = 1;
    out->show_pressed_keys = 1;
    out->show_team_locations = 1;
    out->show_timer = 1;
    out->show_item_timers = 1;
    out->show_minimap = 1;
    out->show_weapon_bar = 1;
    out->show_help = 1;
    out->show_zoom_effect = 1;
    out->show_strafe = 1;
    out->show_teammates = 1;
    out->show_damage_numbers = 1;
    out->enable_voice = true;
    out->has_keyboard = true;
    out->layouts_flags = HUD_LAYOUT_TEAMTAB;

    out->fps = 250;
    out->speed = 540;
    out->speed_vertical = 0;
    out->accel = 240.0f;

    // 4 Item Timers
    out->num_item_timers = 4;
    out->item_timers[0].item_tag = HUD_ITEM_ARMOR_RA;
    out->item_timers[0].count_sec = 21;
    out->item_timers[0].team = 0;
    CopyStringSafe(out->item_timers[0].name, sizeof(out->item_timers[0].name), "RA");
    CopyStringSafe(out->item_timers[0].icon, sizeof(out->item_timers[0].icon), "gfx/hud/icons/armor/ra");
    CopyStringSafe(out->item_timers[0].location, sizeof(out->item_timers[0].location), "Red Armor");

    out->item_timers[1].item_tag = HUD_ITEM_ARMOR_YA;
    out->item_timers[1].count_sec = 14;
    out->item_timers[1].team = 0;
    CopyStringSafe(out->item_timers[1].name, sizeof(out->item_timers[1].name), "YA");
    CopyStringSafe(out->item_timers[1].icon, sizeof(out->item_timers[1].icon), "gfx/hud/icons/armor/ya");
    CopyStringSafe(out->item_timers[1].location, sizeof(out->item_timers[1].location), "Yellow Armor");

    out->item_timers[2].item_tag = HUD_ITEM_HEALTH_MEGA;
    out->item_timers[2].count_sec = 28;
    out->item_timers[2].team = HUD_TEAM_ALPHA;
    CopyStringSafe(out->item_timers[2].name, sizeof(out->item_timers[2].name), "Mega");
    CopyStringSafe(out->item_timers[2].icon, sizeof(out->item_timers[2].icon), "gfx/hud/icons/health/100");
    CopyStringSafe(out->item_timers[2].location, sizeof(out->item_timers[2].location), "Mega Health");

    out->item_timers[3].item_tag = HUD_ITEM_POWERUP_QUAD;
    out->item_timers[3].count_sec = 45;
    out->item_timers[3].team = HUD_TEAM_BETA;
    CopyStringSafe(out->item_timers[3].name, sizeof(out->item_timers[3].name), "Quad");
    CopyStringSafe(out->item_timers[3].icon, sizeof(out->item_timers[3].icon), "gfx/hud/icons/powerup/quad");
    CopyStringSafe(out->item_timers[3].location, sizeof(out->item_timers[3].location), "Quad");

    // 3 Obituaries
    out->num_obituaries = 3;
    out->obituaries[0].type = HUD_OBIT_NORMAL;
    out->obituaries[0].age_ms = 800;
    CopyStringSafe(out->obituaries[0].attacker, sizeof(out->obituaries[0].attacker), "AlphaLead");
    out->obituaries[0].attacker_team = HUD_TEAM_ALPHA;
    CopyStringSafe(out->obituaries[0].victim, sizeof(out->obituaries[0].victim), "BetaScout");
    out->obituaries[0].victim_team = HUD_TEAM_BETA;
    out->obituaries[0].mod = HUD_WEAP_ROCKETLAUNCHER;
    CopyStringSafe(out->obituaries[0].icon, sizeof(out->obituaries[0].icon), "gfx/hud/icons/weapon/rocket");

    out->obituaries[1].type = HUD_OBIT_NORMAL;
    out->obituaries[1].age_ms = 2100;
    CopyStringSafe(out->obituaries[1].attacker, sizeof(out->obituaries[1].attacker), "BetaSniper");
    out->obituaries[1].attacker_team = HUD_TEAM_BETA;
    CopyStringSafe(out->obituaries[1].victim, sizeof(out->obituaries[1].victim), "AlphaRusher");
    out->obituaries[1].victim_team = HUD_TEAM_ALPHA;
    out->obituaries[1].mod = HUD_WEAP_ELECTROBOLT;
    CopyStringSafe(out->obituaries[1].icon, sizeof(out->obituaries[1].icon), "gfx/hud/icons/weapon/electro");

    out->obituaries[2].type = HUD_OBIT_TEAM;
    out->obituaries[2].age_ms = 3500;
    CopyStringSafe(out->obituaries[2].attacker, sizeof(out->obituaries[2].attacker), "AlphaWing");
    out->obituaries[2].attacker_team = HUD_TEAM_ALPHA;
    CopyStringSafe(out->obituaries[2].victim, sizeof(out->obituaries[2].victim), "AlphaGuard");
    out->obituaries[2].victim_team = HUD_TEAM_ALPHA;
    out->obituaries[2].mod = HUD_WEAP_PLASMAGUN;
    CopyStringSafe(out->obituaries[2].icon, sizeof(out->obituaries[2].icon), "gfx/hud/icons/weapon/plasma");

    // 2 Active Voices
    out->num_voices = 2;
    CopyStringSafe(out->voices[0].name, sizeof(out->voices[0].name), "AlphaLead");
    CopyStringSafe(out->voices[0].clan, sizeof(out->voices[0].clan), "WF");
    out->voices[0].team = HUD_TEAM_ALPHA;
    out->voices[0].status = 0;
    out->voices[0].avatar_shader = nullptr;

    CopyStringSafe(out->voices[1].name, sizeof(out->voices[1].name), "BetaScout");
    out->voices[1].clan[0] = '\0';
    out->voices[1].team = HUD_TEAM_BETA;
    out->voices[1].status = 0;
    out->voices[1].avatar_shader = nullptr;

    // 2 Awards
    out->num_awards = 2;
    CopyStringSafe(out->awards[0].text, sizeof(out->awards[0].text), "Direct Rocket Hit!");
    out->awards[0].age_ms = 500;
    out->awards[0].alpha = 1.0f;
    CopyStringSafe(out->awards[1].text, sizeof(out->awards[1].text), "Quad Rampage!");
    out->awards[1].age_ms = 1800;
    out->awards[1].alpha = 1.0f;

    // Pointed Player
    out->pointed_active = true;
    out->pointed_is_teammate = true;
    CopyStringSafe(out->pointed_name, sizeof(out->pointed_name), "TeammateAlpha");
    out->pointed_team = HUD_TEAM_ALPHA;
    out->pointed_health = 120;
    out->pointed_armor = 75;
    out->pointed_alpha = 1.0f;
    out->pointed_distance = 320;
    out->pointed_weapon = HUD_WEAP_ROCKETLAUNCHER;

    // Team Info (3 teammates)
    out->num_team_info = 3;
    CopyStringSafe(out->team_info[0].name, sizeof(out->team_info[0].name), "AlphaLead");
    CopyStringSafe(out->team_info[0].location, sizeof(out->team_info[0].location), "Red Armor");
    out->team_info[0].health = 125;
    out->team_info[0].armor = 100;
    out->team_info[0].weapon = HUD_WEAP_ROCKETLAUNCHER;
    out->team_info[0].active = true;
    CopyStringSafe(out->team_info[0].vsay_icon, sizeof(out->team_info[0].vsay_icon), "gfx/hud/icons/vsay/needbackup");

    CopyStringSafe(out->team_info[1].name, sizeof(out->team_info[1].name), "AlphaWing");
    CopyStringSafe(out->team_info[1].location, sizeof(out->team_info[1].location), "Mega Health");
    out->team_info[1].health = 90;
    out->team_info[1].armor = 50;
    out->team_info[1].weapon = HUD_WEAP_LASERGUN;
    out->team_info[1].active = true;
    out->team_info[1].vsay_icon[0] = '\0';

    CopyStringSafe(out->team_info[2].name, sizeof(out->team_info[2].name), "AlphaGuard");
    CopyStringSafe(out->team_info[2].location, sizeof(out->team_info[2].location), "High Mid");
    out->team_info[2].health = 22;
    out->team_info[2].armor = 0;
    out->team_info[2].weapon = HUD_WEAP_ELECTROBOLT;
    out->team_info[2].active = true;
    out->team_info[2].vsay_icon[0] = '\0';

    // Team Status
    out->progress_self = 65;
    out->progress_other = -35;
    CopyStringSafe(out->image_self, sizeof(out->image_self), "gfx/hud/icons/powerup/quad");
    CopyStringSafe(out->image_other, sizeof(out->image_other), "gfx/hud/icons/powerup/warshell");
    CopyStringSafe(out->message_alpha, sizeof(out->message_alpha), "3");
    CopyStringSafe(out->message_beta, sizeof(out->message_beta), "2");

    // Strafe / Accel
    out->pmove_type = HUD_PM_NORMAL;
    out->strafe_vel_x = 520.0f;
    out->strafe_vel_y = 145.0f;
    out->strafe_move_angle = 12.0f;
    out->strafe_diff_angle = 32.5f;
    out->strafe_opt_angle = 28.0f;
    out->strafe_forward_move = 1.0f;
    out->strafe_side_move = 1.0f;

    // Keystate
    out->pressed_keys = static_cast<std::uint8_t>(
        (1u << HUD_KEY_FORWARD) | (1u << HUD_KEY_RIGHT) | (1u << HUD_KEY_JUMP));

    // Help / MOTD / Download
    CopyStringSafe(out->help_message, sizeof(out->help_message), "Press [SPACE] to dash");
    out->help_message_age_ms = 600;
    CopyStringSafe(out->motd, sizeof(out->motd), "Welcome to Warfork!");
    out->download_active = true;
    CopyStringSafe(out->download_name, sizeof(out->download_name), "maps/wfdm1.pk3");
    out->download_percent = 67.5f;
    out->download_speed = 512000;

    switch (preset) {
    case HUD_MOCK_SPEC:
        out->is_spectating = true;
        out->is_chasing = true;
        out->team_based = true;
        out->team = HUD_TEAM_ALPHA;
        out->real_team = HUD_TEAM_SPECTATOR;
        SetColor4(out->team_color, out->team_alpha_color[0], out->team_alpha_color[1],
                  out->team_alpha_color[2], out->team_alpha_color[3]);
        out->health = 100;
        out->armor = 75;
        out->armor_item = HUD_ITEM_ARMOR_YA;
        out->score = 8;
        out->score_alpha = 5;
        out->score_beta = 4;
        PopulateWeaponDefaults(out, false, true);
        out->weapon = HUD_WEAP_LASERGUN;
        out->pending_weapon = HUD_WEAP_LASERGUN;
        out->selected_weapon = HUD_WEAP_LASERGUN;
        SyncActiveWeaponFromSlot(out);
        out->gunblade_blast_ready = true;
        out->powerup_shell = 18;
        out->pickup_item = HUD_ITEM_HEALTH_MEGA;
        CopyStringSafe(out->pickup_name, sizeof(out->pickup_name), "Mega Health");
        CopyStringSafe(out->pickup_icon, sizeof(out->pickup_icon), "gfx/hud/icons/health/100");
        CopyStringSafe(out->chasing_name, sizeof(out->chasing_name), "PlayerOne");
        out->net_lagging = true;
        out->speed = 610;
        break;

    case HUD_MOCK_RACE:
        out->is_playing = true;
        out->race = true;
        out->individual_gametype = false;
        out->team = HUD_TEAM_PLAYERS;
        out->real_team = HUD_TEAM_PLAYERS;
        out->health = 100;
        out->armor = 0;
        out->armor_item = HUD_ITEM_NONE;
        out->score = 0;
        out->download_active = false;
        PopulateWeaponDefaults(out, false, true);
        out->weapon = HUD_WEAP_PLASMAGUN;
        out->pending_weapon = HUD_WEAP_PLASMAGUN;
        out->selected_weapon = HUD_WEAP_PLASMAGUN;
        SyncActiveWeaponFromSlot(out);
        out->clock_ms = 24800;
        out->race_time_self = 248;
        out->race_time_best = 241;
        out->race_time_record = 235;
        out->race_time_alpha = 250;
        out->race_time_beta = 262;
        out->speed = 1120;
        out->obituaries[2].type = HUD_OBIT_SUICIDE;
        CopyStringSafe(out->obituaries[2].victim, sizeof(out->obituaries[2].victim), "AlphaWing");
        out->obituaries[2].mod = HUD_WEAP_ROCKETLAUNCHER;
        CopyStringSafe(out->obituaries[2].icon, sizeof(out->obituaries[2].icon), "gfx/hud/icons/weapon/rocket");
        break;

    case HUD_MOCK_INSTAGIB:
        out->is_playing = true;
        out->instagib = true;
        out->team_based = true;
        out->team = HUD_TEAM_BETA;
        out->real_team = HUD_TEAM_BETA;
        SetColor4(out->team_color, out->team_beta_color[0], out->team_beta_color[1],
                  out->team_beta_color[2], out->team_beta_color[3]);
        out->health = 100;
        out->armor = 100;
        out->armor_item = HUD_ITEM_POWERUP_SHELL;
        out->score = 19;
        out->score_alpha = 14;
        out->score_beta = 19;
        out->num_item_timers = 0;
        out->powerup_quad = 0;
        out->powerup_regen = 0;
        PopulateWeaponDefaults(out, true, false);
        out->weapon = HUD_WEAP_INSTAGUN;
        out->pending_weapon = HUD_WEAP_INSTAGUN;
        out->selected_weapon = HUD_WEAP_INSTAGUN;
        SyncActiveWeaponFromSlot(out);
        out->instagun_charge = 1;
        out->powerup_shell = 12;
        out->pickup_item = HUD_ITEM_POWERUP_SHELL;
        CopyStringSafe(out->pickup_name, sizeof(out->pickup_name), "WarShell");
        CopyStringSafe(out->pickup_icon, sizeof(out->pickup_icon), "gfx/hud/icons/powerup/warshell");
        out->speed = 720;
        break;

    case HUD_MOCK_FFA:
        out->is_playing = true;
        out->team_based = false;
        out->individual_gametype = false;
        out->team = HUD_TEAM_PLAYERS;
        out->real_team = HUD_TEAM_PLAYERS;
        out->health = 110;
        out->armor = 75;
        out->armor_item = HUD_ITEM_ARMOR_YA;
        out->score = 12;
        out->score_alpha = HUD_STAT_NOTSET;
        out->score_beta = HUD_STAT_NOTSET;
        out->num_team_info = 0;
        out->pointed_is_teammate = false;
        out->pointed_team = HUD_TEAM_PLAYERS;
        out->pointed_health = 0;
        out->pointed_armor = 0;
        out->progress_self = 0;
        out->progress_other = 0;
        out->image_self[0] = '\0';
        out->image_other[0] = '\0';
        out->message_alpha[0] = '\0';
        out->message_beta[0] = '\0';
        out->obituaries[2].type = HUD_OBIT_NORMAL;
        out->download_active = false;
        PopulateWeaponDefaults(out, false, true);
        out->weapon = HUD_WEAP_ROCKETLAUNCHER;
        out->pending_weapon = HUD_WEAP_ROCKETLAUNCHER;
        out->selected_weapon = HUD_WEAP_ROCKETLAUNCHER;
        SyncActiveWeaponFromSlot(out);
        out->gunblade_blast_ready = true;
        out->powerup_quad = 12;
        out->pickup_item = HUD_ITEM_ARMOR_RA;
        CopyStringSafe(out->pickup_name, sizeof(out->pickup_name), "Red Armor");
        CopyStringSafe(out->pickup_icon, sizeof(out->pickup_icon), "gfx/hud/icons/armor/ra");
        break;

    case HUD_MOCK_DUEL:
        out->is_playing = true;
        out->team_based = true;
        out->individual_gametype = true;
        out->team = HUD_TEAM_ALPHA;
        out->real_team = HUD_TEAM_ALPHA;
        SetColor4(out->team_color, out->team_alpha_color[0], out->team_alpha_color[1],
                  out->team_alpha_color[2], out->team_alpha_color[3]);
        out->health = 100;
        out->armor = 100;
        out->armor_item = HUD_ITEM_ARMOR_RA;
        out->score = 7;
        out->score_alpha = 7;
        out->score_beta = 5;
        out->num_team_info = 0;
        out->pointed_is_teammate = false;
        out->pointed_team = HUD_TEAM_BETA;
        out->pointed_health = 0;
        out->pointed_armor = 0;
        out->progress_self = 0;
        out->progress_other = 0;
        out->image_self[0] = '\0';
        out->image_other[0] = '\0';
        out->message_alpha[0] = '\0';
        out->message_beta[0] = '\0';
        out->powerup_quad = 0;
        out->powerup_shell = 0;
        out->powerup_regen = 0;
        out->num_item_timers = 3; // RA, YA, Mega (no Quad in standard Duel)
        out->obituaries[2].type = HUD_OBIT_NORMAL;
        out->download_active = false;
        PopulateWeaponDefaults(out, false, true);
        out->weapon = HUD_WEAP_LASERGUN;
        out->pending_weapon = HUD_WEAP_LASERGUN;
        out->selected_weapon = HUD_WEAP_LASERGUN;
        SyncActiveWeaponFromSlot(out);
        out->gunblade_blast_ready = true;
        out->pickup_item = HUD_ITEM_ARMOR_YA;
        CopyStringSafe(out->pickup_name, sizeof(out->pickup_name), "Yellow Armor");
        CopyStringSafe(out->pickup_icon, sizeof(out->pickup_icon), "gfx/hud/icons/armor/ya");
        break;

    case HUD_MOCK_CA:
        out->is_playing = true;
        out->team_based = true;
        out->individual_gametype = false;
        out->team = HUD_TEAM_ALPHA;
        out->real_team = HUD_TEAM_ALPHA;
        SetColor4(out->team_color, out->team_alpha_color[0], out->team_alpha_color[1],
                  out->team_alpha_color[2], out->team_alpha_color[3]);
        out->health = 100;
        out->armor = 100;
        out->armor_item = HUD_ITEM_ARMOR_RA;
        out->score = 4;
        out->score_alpha = 4;
        out->score_beta = 3;
        out->num_item_timers = 0;
        out->powerup_quad = 0;
        out->powerup_shell = 0;
        out->powerup_regen = 0;
        out->pickup_item = 0;
        out->pickup_name[0] = '\0';
        out->pickup_icon[0] = '\0';
        out->progress_self = 0;
        out->progress_other = 0;
        out->image_self[0] = '\0';
        out->image_other[0] = '\0';
        out->download_active = false;
        PopulateWeaponDefaults(out, false, true);
        out->weapon = HUD_WEAP_ROCKETLAUNCHER;
        out->pending_weapon = HUD_WEAP_ROCKETLAUNCHER;
        out->selected_weapon = HUD_WEAP_ROCKETLAUNCHER;
        SyncActiveWeaponFromSlot(out);
        out->gunblade_blast_ready = true;
        break;

    case HUD_MOCK_TUTORIAL:
        out->is_playing = true;
        out->tutorial = true;
        out->team_based = false;
        out->individual_gametype = false;
        out->team = HUD_TEAM_PLAYERS;
        out->real_team = HUD_TEAM_PLAYERS;
        out->health = 100;
        out->armor = 50;
        out->armor_item = HUD_ITEM_ARMOR_GA;
        out->score = HUD_STAT_NOTSET;
        out->score_alpha = HUD_STAT_NOTSET;
        out->score_beta = HUD_STAT_NOTSET;
        out->num_item_timers = 0;
        out->num_obituaries = 0;
        out->num_team_info = 0;
        out->num_awards = 0;
        out->num_voices = 0;
        out->powerup_quad = 0;
        out->powerup_shell = 0;
        out->powerup_regen = 0;
        out->progress_self = 0;
        out->progress_other = 0;
        out->image_self[0] = '\0';
        out->image_other[0] = '\0';
        out->message_alpha[0] = '\0';
        out->message_beta[0] = '\0';
        out->download_active = false;
        out->pointed_active = false;
        out->help_message_age_ms = 200;
        PopulateWeaponDefaults(out, false, false);
        out->weapon = HUD_WEAP_ROCKETLAUNCHER;
        out->pending_weapon = HUD_WEAP_ROCKETLAUNCHER;
        out->selected_weapon = HUD_WEAP_ROCKETLAUNCHER;
        SyncActiveWeaponFromSlot(out);
        break;

    case HUD_MOCK_FREE_SPEC:
        out->is_spectating = true;
        out->is_chasing = false;
        out->is_playing = false;
        out->team_based = true;
        out->individual_gametype = false;
        out->team = HUD_TEAM_SPECTATOR;
        out->real_team = HUD_TEAM_SPECTATOR;
        out->health = HUD_STAT_NOTSET;
        out->armor = 0;
        out->armor_item = HUD_ITEM_NONE;
        out->weapon = HUD_WEAP_NONE;
        out->pending_weapon = HUD_WEAP_NONE;
        out->selected_weapon = HUD_WEAP_NONE;
        SyncActiveWeaponFromSlot(out);
        out->score = HUD_STAT_NOTSET;
        out->score_alpha = 5;
        out->score_beta = 4;
        out->speed = 420;
        out->download_active = false;
        out->pointed_active = false;
        out->chasing_name[0] = '\0';
        break;

    case HUD_MOCK_LOW_HP:
        out->is_playing = true;
        out->individual_gametype = true;
        out->team = HUD_TEAM_PLAYERS;
        out->real_team = HUD_TEAM_PLAYERS;
        out->health = 18;
        out->armor = 15;
        out->armor_item = HUD_ITEM_ARMOR_GA;
        out->score = 7;
        PopulateWeaponDefaults(out, false, false);
        out->weapons[HUD_WEAP_ELECTROBOLT].ammo_strong = 2;
        out->weapon = HUD_WEAP_ELECTROBOLT;
        out->pending_weapon = HUD_WEAP_ELECTROBOLT;
        out->selected_weapon = HUD_WEAP_ELECTROBOLT;
        SyncActiveWeaponFromSlot(out);
        out->gunblade_blast_ready = true;
        out->weapon_cross_alpha = 0.75f;
        out->stunned = 1;
        out->net_lagging = true;
        out->damage_dir[0] = 0.60f;
        out->damage_dir[2] = 0.25f;
        out->damage_dir[3] = 0.85f;
        out->pickup_item = HUD_ITEM_HEALTH_SMALL;
        CopyStringSafe(out->pickup_name, sizeof(out->pickup_name), "5 Health");
        CopyStringSafe(out->pickup_icon, sizeof(out->pickup_icon), "gfx/hud/icons/health/5");
        out->speed = 380;
        out->obituaries[2].type = HUD_OBIT_SUICIDE;
        CopyStringSafe(out->obituaries[2].victim, sizeof(out->obituaries[2].victim), "AlphaWing");
        out->obituaries[2].mod = HUD_WEAP_ROCKETLAUNCHER;
        CopyStringSafe(out->obituaries[2].icon, sizeof(out->obituaries[2].icon), "gfx/hud/icons/weapon/rocket");
        break;

    case HUD_MOCK_PLAYING:
    default:
        out->is_playing = true;
        out->team_based = true;
        out->team = HUD_TEAM_ALPHA;
        out->real_team = HUD_TEAM_ALPHA;
        SetColor4(out->team_color, out->team_alpha_color[0], out->team_alpha_color[1],
                  out->team_alpha_color[2], out->team_alpha_color[3]);
        out->health = 125;
        out->armor = 100;
        out->armor_item = HUD_ITEM_ARMOR_YA;
        out->score = 12;
        out->score_alpha = 5;
        out->score_beta = 3;
        PopulateWeaponDefaults(out, false, true);
        out->weapon = HUD_WEAP_ROCKETLAUNCHER;
        out->pending_weapon = HUD_WEAP_ROCKETLAUNCHER;
        out->selected_weapon = HUD_WEAP_ROCKETLAUNCHER;
        SyncActiveWeaponFromSlot(out);
        out->gunblade_blast_ready = true;
        out->powerup_quad = 14;
        out->powerup_regen = 9;
        out->pickup_item = HUD_ITEM_ARMOR_RA;
        CopyStringSafe(out->pickup_name, sizeof(out->pickup_name), "Red Armor");
        CopyStringSafe(out->pickup_icon, sizeof(out->pickup_icon), "gfx/hud/icons/armor/ra");
        out->damage_dir[1] = 0.35f;
        out->weapon_cross_alpha = 0.0f;
        break;
    }
}
