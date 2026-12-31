#ifndef HUD_DRAW2D_H
#define HUD_DRAW2D_H

#include "hud_coord.h"
#include "hud_host.h"

static constexpr int HUD_MAX_ROUNDED_VERTS = 36;
static constexpr int HUD_MAX_SCISSOR_DEPTH = 16;

// Align constants matching q_shared.h (ALIGN_LEFT_TOP..ALIGN_RIGHT_BOTTOM)
enum hud_text_align_t : std::uint8_t {
    HUD_ALIGN_LEFT_TOP      = 0,
    HUD_ALIGN_CENTER_TOP    = 1,
    HUD_ALIGN_RIGHT_TOP     = 2,
    HUD_ALIGN_LEFT_MIDDLE   = 3,
    HUD_ALIGN_CENTER_MIDDLE = 4,
    HUD_ALIGN_RIGHT_MIDDLE  = 5,
    HUD_ALIGN_LEFT_BOTTOM   = 6,
    HUD_ALIGN_CENTER_BOTTOM = 7,
    HUD_ALIGN_RIGHT_BOTTOM  = 8
};

void HudDrawRect(const hud_host_t *host, int x, int y, int w, int h, const float color[4]);

void HudDrawRoundedRect(const hud_host_t *host, int x, int y, int w, int h,
                        float radius_px, const float color[4]);

void HudDrawBorder(const hud_host_t *host, int x, int y, int w, int h,
                   int border_px, const float color[4]);

void HudDrawLine(const hud_host_t *host, float x1, float y1, float x2, float y2,
                 float thickness_px, const float color[4]);

void HudDrawProgressBar(const hud_host_t *host, int x, int y, int w, int h,
                        float value, float max_value,
                        const float bg_color[4], const float fill_color[4],
                        const float overstack_color[4],
                        bool vertical = false, bool segmented = false, int segments = 10,
                        int segment_gap_px = -1);

// Strips Quake ^0..^9 color codes (and unescapes ^^ -> ^) into dst.
void HudStripColorCodes(const char *src, char *dst, std::size_t cap);

void HudDrawText(const hud_host_t *host, int x, int y, int align, const char *str,
                 qfontface_s *font, const float color[4],
                 bool shadow = false, float shadow_offset_px = 1.0f,
                 const float shadow_color[4] = nullptr, int flags = 0);

void HudDrawIcon(const hud_host_t *host, int x, int y, int w, int h,
                 const shader_s *shader, const float color[4]);

void HudDrawSubIcon(const hud_host_t *host, int x, int y, int w, int h,
                    float s1, float t1, float s2, float t2,
                    const shader_s *shader, const float color[4]);

void HudDrawRotatedIcon(const hud_host_t *host, int x, int y, int w, int h,
                        float angle_deg, const shader_s *shader, const float color[4]);

// Scissor stack: queries active scissor via host->GetScissor, intersects with new rect,
// pushes prior rect onto fixed HUD_MAX_SCISSOR_DEPTH stack, and restores via host->SetScissor.
// Never calls RF_ResetScissor().
bool HudPushScissor(const hud_host_t *host, int x, int y, int w, int h);
void HudPopScissor(const hud_host_t *host);
void HudResetScissorStack(void);
int HudGetScissorStackDepth(void);

#endif // HUD_DRAW2D_H
