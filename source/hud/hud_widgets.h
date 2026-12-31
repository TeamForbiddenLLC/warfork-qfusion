#ifndef HUD_WIDGETS_H
#define HUD_WIDGETS_H

#include "hud_coord.h"
#include "hud_host.h"
#include "hud_profile.h"
#include "hud_telemetry.h"

// Extension hook for Milestone 3a's hud_widgets_info.cpp (returns true if handled).
// Keeping this as a registration hook lets Milestone 2 compile and link cleanly
// without hud_widgets_info.cpp.
typedef bool (*hud_draw_info_widget_fn)(const hud_host_t *host, hud_widget_t *w,
                                        const hud_viewport_t *vp, const hud_telemetry_t *telem);

void HudSetInfoWidgetRenderer(hud_draw_info_widget_fn fn);

// Built-in renderer for Milestone 3a info, utility, native-hook, and custom widgets
// (implemented in hud_widgets_info.cpp). Wired as the default in HudRenderProfile
// unless overridden via HudSetInfoWidgetRenderer(non_null_fn).
// Must return true for all 24 Milestone 3a widget types (including when gated off
// by CVars/state or after invoking host->DrawNativeWidget), and false only for
// core (< HUD_W_ITEM_TIMERS / core-handled) or unknown widget types.
bool HudDrawInfoWidget(const hud_host_t *host, hud_widget_t *w,
                       const hud_viewport_t *vp, const hud_telemetry_t *telem);

// Resolves all widget rects and visibility in profile->eval_order[].
// Hidden parents still have their rects resolved so child layouts stay stable;
// children with inherit_vis == true are hidden when their parent is hidden.
void HudLayoutProfile(hud_profile_t *profile, const hud_viewport_t *vp, const hud_telemetry_t *telem);

// Renders a single widget using the supplied telemetry (caller checks visibility).
void HudRenderWidget(const hud_host_t *host, hud_widget_t *w,
                     const hud_viewport_t *vp, const hud_telemetry_t *telem);

// Renders all resolved-visible widgets in profile->draw_order[].
void HudRenderProfile(const hud_host_t *host, hud_profile_t *profile,
                      const hud_viewport_t *vp, const hud_telemetry_t *telem);

// Convenience: HudLayoutProfile + HudRenderProfile.
void HudDrawFrame(const hud_host_t *host, hud_profile_t *profile,
                  const hud_viewport_t *vp, const hud_telemetry_t *telem);

// Clears cached_font / cached_font_px across all widgets (e.g. on vid_restart / profile reload).
void HudInvalidateFontCache(hud_profile_t *profile);

// Clears static shader caches across core and info widgets (e.g. on R_EndRegistration / vid_restart / CG_HudInit / CG_HudShutdown).
void HudInvalidateShaderCache(void);
void HudInvalidateInfoShaderCache(void);

// Quantizes w->style.font_size via HudScaleFontPx and returns cached font if px matches,
// otherwise registers and caches on w->cached_font / w->cached_font_px.
qfontface_s *HudAcquireWidgetFont(const hud_host_t *host, hud_widget_t *w,
                                  const hud_viewport_t *vp, bool special_font = false);

#endif // HUD_WIDGETS_H
