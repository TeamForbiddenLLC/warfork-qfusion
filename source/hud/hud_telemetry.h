#ifndef HUD_TELEMETRY_H
#define HUD_TELEMETRY_H

#include <cstdint>

static constexpr int HUD_STAT_NOTSET = -9999; // matches STAT_NOTSET in gs_public.h
static constexpr int HUD_NUM_WEAPONS = 10;    // WEAP_NONE(0)..WEAP_INSTAGUN(9) == WEAP_TOTAL

static constexpr int HUD_MAX_ITEM_TIMERS = 8;  // matches MAX_ITEM_TIMERS in cg_ents.cpp
static constexpr int HUD_MAX_OBITUARIES  = 8;  // recent active feed window (<= 5000ms)
static constexpr int HUD_MAX_VOICES      = 8;  // active speaking clients
static constexpr int HUD_MAX_AWARDS      = 3;  // matches MAX_AWARD_LINES in cg_local.h
static constexpr int HUD_MAX_TEAM_INFO   = 8;  // teammate status lines

// Canonical item tags matching source/gameshared/gs_public.h
enum hud_item_tag_t : std::int32_t {
    HUD_ITEM_NONE          = 0,
    HUD_ITEM_ARMOR_GA      = 28, // ARMOR_GA
    HUD_ITEM_ARMOR_YA      = 29, // ARMOR_YA
    HUD_ITEM_ARMOR_RA      = 30, // ARMOR_RA
    HUD_ITEM_ARMOR_SHARD   = 31, // ARMOR_SHARD
    HUD_ITEM_HEALTH_SMALL  = 32, // HEALTH_SMALL
    HUD_ITEM_HEALTH_MEDIUM = 33, // HEALTH_MEDIUM
    HUD_ITEM_HEALTH_LARGE  = 34, // HEALTH_LARGE
    HUD_ITEM_HEALTH_MEGA   = 35, // HEALTH_MEGA
    HUD_ITEM_HEALTH_ULTRA  = 36, // HEALTH_ULTRA
    HUD_ITEM_POWERUP_QUAD  = 37, // POWERUP_QUAD
    HUD_ITEM_POWERUP_SHELL = 38, // POWERUP_SHELL
    HUD_ITEM_POWERUP_REGEN = 39  // POWERUP_REGEN
};

// Weapon tags matching gs_public.h weapon_tag_t
enum hud_weapon_tag_t : std::int32_t {
    HUD_WEAP_NONE            = 0,
    HUD_WEAP_GUNBLADE        = 1,
    HUD_WEAP_MACHINEGUN      = 2,
    HUD_WEAP_RIOTGUN         = 3,
    HUD_WEAP_GRENADELAUNCHER = 4,
    HUD_WEAP_ROCKETLAUNCHER  = 5,
    HUD_WEAP_PLASMAGUN       = 6,
    HUD_WEAP_LASERGUN        = 7,
    HUD_WEAP_ELECTROBOLT     = 8,
    HUD_WEAP_INSTAGUN        = 9
};

enum hud_team_t : std::int32_t {
    HUD_TEAM_SPECTATOR = 0,
    HUD_TEAM_PLAYERS   = 1,
    HUD_TEAM_ALPHA     = 2,
    HUD_TEAM_BETA      = 3
};

enum hud_match_state_t : std::int32_t {
    HUD_MATCH_NONE      = 0,
    HUD_MATCH_WARMUP    = 1,
    HUD_MATCH_COUNTDOWN = 2,
    HUD_MATCH_PLAYTIME  = 3,
    HUD_MATCH_POSTMATCH = 4,
    HUD_MATCH_WAITEXIT  = 5
};

enum hud_mock_preset_t : std::uint8_t {
    HUD_MOCK_PLAYING   = 0,
    HUD_MOCK_SPEC      = 1,
    HUD_MOCK_RACE      = 2,
    HUD_MOCK_INSTAGIB  = 3,
    HUD_MOCK_LOW_HP    = 4,
    HUD_MOCK_FFA       = 5,
    HUD_MOCK_DUEL      = 6,
    HUD_MOCK_CA        = 7,
    HUD_MOCK_TUTORIAL  = 8,
    HUD_MOCK_FREE_SPEC = 9,
    HUD_MOCK_COUNT
};

// Matches STAT_LAYOUT_* bitmask in gs_public.h
enum hud_layout_flags_t : std::uint32_t {
    HUD_LAYOUT_SPECDEAD       = 1u << 0,
    HUD_LAYOUT_INSTANTRESPAWN = 1u << 1,
    HUD_LAYOUT_SCOREBOARD     = 1u << 2,
    HUD_LAYOUT_TEAMTAB        = 1u << 3
};

// Matches obituary_type_t in cg_hud.cpp
enum hud_obituary_type_t : std::uint8_t {
    HUD_OBIT_NONE     = 0,
    HUD_OBIT_NORMAL   = 1,
    HUD_OBIT_TEAM     = 2,
    HUD_OBIT_SUICIDE  = 3,
    HUD_OBIT_ACCIDENT = 4
};

// Matches pmtype_t in q_comref.h
enum hud_pmove_type_t : std::int32_t {
    HUD_PM_NORMAL    = 0,
    HUD_PM_SPECTATOR = 1,
    HUD_PM_GIB       = 2,
    HUD_PM_FREEZE    = 3,
    HUD_PM_CHASECAM  = 4
};

// Matches KEYICON_* bits in q_comref.h (pressed_keys bitmask: 1u << idx)
enum hud_keyicon_t : std::uint8_t {
    HUD_KEY_FORWARD  = 0,
    HUD_KEY_BACKWARD = 1,
    HUD_KEY_LEFT     = 2,
    HUD_KEY_RIGHT    = 3,
    HUD_KEY_FIRE     = 4,
    HUD_KEY_JUMP     = 5,
    HUD_KEY_CROUCH   = 6,
    HUD_KEY_SPECIAL  = 7,
    HUD_KEY_COUNT    = 8
};

struct hud_weapon_slot_t {
    bool owned;
    int ammo_strong;
    int ammo_weak;
    int ammo_low;
    int ammo_max;
};

struct hud_item_timer_t {
    std::int32_t item_tag;  // hud_item_tag_t or weapon/item tag
    int count_sec;          // cent->ent.frame (0 = spawned/available, >0 = seconds left)
    int team;               // hud_team_t (0 = neutral, HUD_TEAM_ALPHA, HUD_TEAM_BETA)
    char name[48];          // item shortname/name (e.g. "RA", "Mega")
    char icon[64];          // shader path (e.g. "gfx/hud/icons/armor/ra")
    char location[64];      // CS_LOCATIONS + modelindex2 (optional)
};

struct hud_obituary_t {
    std::uint8_t type;      // hud_obituary_type_t
    int age_ms;             // cg.time - obr->time (valid in [0..5000])
    char attacker[64];      // color-stripped attacker name
    int attacker_team;      // hud_team_t
    char victim[64];        // color-stripped victim name
    int victim_team;        // hud_team_t
    std::int32_t mod;       // MOD_* from gs_public.h
    char icon[64];          // weapon/MOD shader path (e.g. "gfx/hud/icons/weapon/rocket")
};

struct hud_voice_t {
    char name[64];          // client name
    char clan[32];          // optional clan tag (empty if none)
    int team;               // hud_team_t
    int status;             // 0 = active speaking
    const struct shader_s *avatar_shader; // nullable client->avatar pointer (POD, 0-init safe)
};

struct hud_award_t {
    char text[128];         // translated award text (matches MAX_CONFIGSTRING_CHARS/award_lines)
    int age_ms;             // cg.time - cg.award_times[i] (valid in [0..5000])
    float alpha;            // [0..1] fade/visibility factor
};

struct hud_team_member_info_t {
    char name[64];
    char location[64];
    int health;
    int armor;
    int weapon;             // hud_weapon_tag_t (0 if unknown)
    bool active;            // true if valid teammate entry
    char vsay_icon[64];     // shader path from cgs.media.shaderVSayIcon[]->name, or ""
};

struct hud_telemetry_t {
    // Timing
    unsigned int time_ms;
    unsigned int real_time_ms;
    int clock_ms;               // computed match/race clock in ms
    int next_respawn;           // STAT_NEXT_RESPAWN

    // Viewer & Match flags (inputs to HudComputeVisibilityMask)
    int match_state;            // hud_match_state_t (cgs.demoTutorial ? HUD_MATCH_NONE : GS_MatchState())
    bool is_playing;
    bool is_spectating;         // free-spec (not chasing)
    bool is_chasing;            // chasing another player (POVnum != playerNum + 1)
    bool team_based;
    bool individual_gametype;
    bool race;
    bool instagib;
    bool tutorial;
    bool warmup;
    bool postmatch;
    bool scoreboard_shown;
    bool demo_playing;
    bool overtime;
    bool paused;

    // Player stats
    int health;                 // STAT_HEALTH (may be HUD_STAT_NOTSET)
    int armor;                  // STAT_ARMOR
    int armor_item;             // GS_Armor_TagForCount(armor)
    int score;                  // STAT_SCORE
    int team;                   // hud_team_t (STAT_TEAM)
    int real_team;              // hud_team_t (STAT_REALTEAM)
    int score_alpha;            // STAT_TEAM_ALPHA_SCORE (or HUD_STAT_NOTSET)
    int score_beta;             // STAT_TEAM_BETA_SCORE (or HUD_STAT_NOTSET)
    float team_color[4];
    float team_alpha_color[4];
    float team_beta_color[4];

    // Active weapon & ammo
    int weapon;                 // active weapon (STAT_WEAPON)
    int pending_weapon;         // STAT_PENDING_WEAPON
    int selected_weapon;        // predicted weapon selection for weapon bar/cross
    std::uint8_t weapon_state;  // WEAPON_STATE_*
    int weapon_time;            // STAT_WEAPON_TIME
    int ammo;                   // strong ammo count (or active firedef ammo)
    int weak_ammo;              // weak ammo count
    int ammo_low;               // low ammo threshold
    int ammo_max;               // GS_FiredefForPlayerState(ps, weapon)->ammo_max
    bool gunblade_blast_ready;  // strong gunblade charge ready
    int instagun_charge;        // 0..2 when charging, -1 otherwise

    hud_weapon_slot_t weapons[HUD_NUM_WEAPONS]; // indexed by hud_weapon_tag_t (1..9)
    std::uint32_t last_cross_weapons;
    float weapon_cross_alpha;   // [0..1] fade from cg_hud_weaponcrosstime

    // Powerups (seconds remaining; 0 = inactive)
    int powerup_quad;
    int powerup_shell;
    int powerup_regen;

    // Pickup (raw STAT_PICKUP_ITEM; HUD_STAT_PICKUP_ITEM rule gates via show_pickup > 0)
    int pickup_item;
    char pickup_name[64];
    char pickup_icon[64];

    // Status overlays
    int stunned;                // PM_STAT_STUN
    float damage_dir[4];        // 0=top, 1=right, 2=bottom, 3=left in [0..1]

    // Crosshair
    int crosshair_index;        // cg_crosshair
    int crosshair_size;         // cg_crosshair_size
    float crosshair_color[4];
    int crosshair_strong_index; // cg_crosshair_strong
    int crosshair_strong_size;  // cg_crosshair_strong_size
    float crosshair_strong_color[4];
    bool crosshair_is_strong;
    char crosshair_font[64];    // cg_crosshair_font

    // Legacy CVar visibility/behavior toggles
    int show_hud;               // cg_showHUD
    int show_fps;               // cg_showFPS
    int show_speed;             // cg_showSpeed
    int show_obituaries;        // cg_showObituaries
    int show_awards;            // cg_showAwards
    int show_pickup;            // cg_showPickup (gates HUD_W_PICKUP & HUD_STAT_PICKUP_ITEM)
    int show_pointed_player;    // cg_showPointedPlayer
    int show_pressed_keys;      // cg_showPressedKeys
    int show_team_locations;    // cg_showTeamLocations
    int show_timer;             // cg_showTimer
    int show_item_timers;       // cg_showItemTimers
    int show_minimap;           // cg_showMiniMap
    int show_weapon_bar;        // cg_weaponlist
    int show_help;              // cg_showhelp
    int show_zoom_effect;       // cg_showZoomEffect
    int show_strafe;            // cg_strafeHUD
    int chat_mode;              // con_messageMode

    // Fields for Milestone 3a info/utility widgets (populated cleanly now as POD)
    int fps;
    int speed;
    int speed_vertical;
    float accel;
    int drowning;
    bool zoomed;
    bool net_lagging;
    std::uint8_t pressed_keys;
    bool download_active;
    float download_percent;
    char chasing_name[64];
    int race_time_self;         // STAT_TIME_SELF (tenths of sec or HUD_STAT_NOTSET)
    int race_time_best;
    int race_time_record;

    // Additional CVar / input / layout flags for Milestone 3a
    int show_teammates;         // cg_showTeamMates
    int show_damage_numbers;    // cg_damageNumbers
    bool enable_voice;          // cl_enablevoice[0] == '1'
    bool demo_tutorial;         // cgs.demoTutorial
    bool has_keyboard;          // (trap_IN_SupportedDevices() & IN_DEVICE_KEYBOARD) != 0
    bool has_softkeyboard;      // (trap_IN_SupportedDevices() & IN_DEVICE_SOFTKEYBOARD) != 0
    std::uint32_t layouts_flags;// ps->stats[STAT_LAYOUTS] (HUD_LAYOUT_*)

    // Item timers
    int num_item_timers;
    hud_item_timer_t item_timers[HUD_MAX_ITEM_TIMERS];

    // Obituaries (oldest-to-newest among active entries <= 5000ms)
    int num_obituaries;
    hud_obituary_t obituaries[HUD_MAX_OBITUARIES];

    // Active voices
    int num_voices;
    hud_voice_t voices[HUD_MAX_VOICES];

    // Awards (oldest-to-newest among active entries <= 5000ms)
    int num_awards;
    hud_award_t awards[HUD_MAX_AWARDS];

    // Pointed player (from CG_UpdatePointedNum / STAT_POINTED_PLAYER / STAT_POINTED_TEAMPLAYER)
    bool pointed_active;
    bool pointed_is_teammate;
    char pointed_name[64];
    int pointed_team;           // hud_team_t
    int pointed_health;         // 0..200 (0 if unavailable/enemy)
    int pointed_armor;          // 0..150 (0 if unavailable/enemy)
    float pointed_alpha;        // [0..1] 150ms fade
    int pointed_distance;       // 0 if unknown
    int pointed_weapon;         // hud_weapon_tag_t (0 if unknown)

    // Team info / locations
    int num_team_info;
    hud_team_member_info_t team_info[HUD_MAX_TEAM_INFO];

    // Team status (STAT_IMAGE_*, STAT_PROGRESS_*, STAT_MESSAGE_*)
    int progress_self;          // [-100..100], 0 = inactive
    int progress_other;         // [-100..100], 0 = inactive
    int progress_alpha;         // [-100..100], 0 = inactive
    int progress_beta;          // [-100..100], 0 = inactive
    char image_self[64];        // cgs.configStrings[CS_IMAGES + STAT_IMAGE_SELF]
    char image_other[64];
    char image_alpha[64];
    char image_beta[64];
    char message_self[128];     // cgs.configStrings[STAT_MESSAGE_SELF]
    char message_other[128];
    char message_alpha[128];
    char message_beta[128];

    // Strafe / dot-strafer metrics (cg_hud.cpp CG_GetRaceVars & CG_GetAccel)
    int pmove_type;             // hud_pmove_type_t (cg.frame.playerState.pmove.pm_type)
    float strafe_vel_x;         // ps->pmove.velocity[0]
    float strafe_vel_y;         // ps->pmove.velocity[1]
    float strafe_move_angle;    // degrees [-180..180] horizontal move yaw
    float strafe_diff_angle;    // degrees [-180..180] view-move angle (flipped around +/-180 if backward)
    float strafe_opt_angle;     // degrees >= 0 optimal strafing angle
    float strafe_forward_move;  // [-1..1] normalized wish forward
    float strafe_side_move;     // [-1..1] normalized wish side

    // Race team timers (already has race_time_self, race_time_best, race_time_record)
    int race_time_alpha;        // STAT_TIME_ALPHA (tenths of sec or HUD_STAT_NOTSET)
    int race_time_beta;         // STAT_TIME_BETA (tenths of sec or HUD_STAT_NOTSET)

    // Help message & MOTD
    char help_message[512];     // cg.helpmessage or cg.matchmessage when show_help || tutorial
    int help_message_age_ms;    // cg.time - cg.helpmessage_time (when helpmessage active; -1 if matchmessage)
    char motd[256];             // cg.motd when active

    // Download details
    char download_name[64];     // cl_download_name
    int download_bytes;         // 0 if unknown
    int download_speed;         // bytes/sec, 0 if unknown
    char download_from[64];     // optional source/url, "" if unknown

    // Team display names (stripped of color tokens, from CS_TEAM_ALPHA_NAME / CS_TEAM_BETA_NAME)
    char team_alpha_name[64];
    char team_beta_name[64];
};

void HudTelemetryInit(hud_telemetry_t *out); // sets match_state = HUD_MATCH_NONE
void HudTelemetryMakeMock(hud_telemetry_t *out, hud_mock_preset_t preset, unsigned int time_ms = 12345); // sets match_state = HUD_MATCH_PLAYTIME

#endif // HUD_TELEMETRY_H
