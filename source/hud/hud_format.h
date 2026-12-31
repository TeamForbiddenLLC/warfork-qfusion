#ifndef HUD_FORMAT_H
#define HUD_FORMAT_H

#include "hud_host.h"
#include "hud_profile.h"

#include <cstddef>

// Returns true iff the first non-whitespace, non-comment token (after optional UTF-8 BOM)
// is `hud` followed by whitespace, `"`, or `{`.
bool HudIsNativeFormat(const char *buffer, std::size_t len);

// Parses in-memory brace-block `.hud` profile into `out_profile` and calls HudResolveParents.
// Supports // and /* */ comments, "quoted strings", ; separators, hu/%/px suffixes,
// W:H aspect ratios (e.g. 16:9), and symbolic pickup_item tokens.
bool HudParseProfile(const char *buffer, std::size_t len, hud_profile_t *out_profile,
                     hud_log_fn log = nullptr, void *user = nullptr);

// Deterministic brace-block serializer. Omits widget fields equal to HudWidgetInitDefault(type).
// Emits symbolic item names when stat_id == HUD_STAT_PICKUP_ITEM.
// If out_len != nullptr, writes required byte length (excluding NUL).
// Returns false if buffer is null or out_cap <= required length.
bool HudFormatProfile(const hud_profile_t *profile, char *out_buf, std::size_t out_cap,
                      std::size_t *out_len = nullptr);

// Validates `name` for Save As: rejects empty, '/', '\', "..", chars outside [A-Za-z0-9_-],
// length > 54 (must fit "huds/<name>.hud" in MAX_QPATH=64), and built-in names
// (case-insensitive: "default", "spec", "adem", "classic", "default_touch").
// On success, writes "<name>.hud" to out_filename.
bool HudValidateSaveName(const char *name, char *out_filename, std::size_t out_cap,
                         hud_log_fn log = nullptr, void *user = nullptr);

// Symbolic item token mapping (HUD_ITEM_ARMOR_RA <-> "red_armor", etc.)
const char *HudItemTagToToken(std::int32_t item_tag);
bool HudItemTokenToTag(const char *token, std::int32_t *out_item_tag);

#endif // HUD_FORMAT_H
