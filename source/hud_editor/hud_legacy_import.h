#ifndef HUD_LEGACY_IMPORT_H
#define HUD_LEGACY_IMPORT_H

#include "hud_host.h"
#include "hud_profile.h"

#include <cstddef>

struct hud_legacy_import_report_t {
    int widgets_created;
    int commands_parsed;
    int commands_skipped;
    int includes_expanded;
    char summary[256];
};

// Converts a legacy Warfork/Warsow script-style `.hud` profile (e.g. "classic" or "36_YouTube")
// loaded via `host->FS_*` (recursively expanding `include` files from `huds/inc/` and `huds/`)
// into a native declarative `hud_profile_t`.
bool HudImportLegacyProfile(const hud_host_t *host,
                            const char *base_name,
                            hud_profile_t *out_profile,
                            hud_legacy_import_report_t *out_report = nullptr);

// Converts an already-loaded legacy `.hud` buffer (still uses `host->FS_*` if `include` is encountered).
bool HudImportLegacyBuffer(const hud_host_t *host,
                           const char *base_name,
                           const char *src, std::size_t src_len,
                           hud_profile_t *out_profile,
                           hud_legacy_import_report_t *out_report = nullptr);

#endif // HUD_LEGACY_IMPORT_H
