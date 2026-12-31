#ifndef HUD_HOST_H
#define HUD_HOST_H

#include <cstddef>
#include <cstdint>

struct shader_s;
struct qfontface_s;
struct poly_s;
struct hud_widget_t;
struct hud_viewport_t;

// Note on vec4_t compatibility:
// source/gameshared/q_math.h defines `typedef float vec_t; typedef vec_t vec4_t[4];`.
// In C/C++ parameter lists, `vec4_t` decays to `float *` and `const vec4_t` decays
// to `const float *`. `hud_host.h` uses `float *` / `const float *` directly so
// source/hud/ needs neither q_math.h nor cgame/ref.h, while matching CGAME_IMPORT
// and UI_IMPORT function pointer types identically.

typedef void (*hud_log_fn)(const char *msg, void *user);

// Optional hook for cgame-specific world/chat widgets
// (HUD_W_MINIMAP, HUD_W_DAMAGE_NUMBERS, HUD_W_TEAMMATES, HUD_W_CHAT).
// When NULL (editor / standalone / unit tests), hud_widgets renders clean mock placeholders.
typedef bool (*hud_draw_native_widget_fn)(const hud_widget_t *w, const hud_viewport_t *vp, void *user);

struct hud_host_t {
    void *user;

    // 2D rendering (maps directly to ref_import_s in both cgame and ui)
    void (*DrawStretchPic)(int x, int y, int w, int h, float s1, float t1, float s2, float t2,
                           const float *color, const shader_s *shader);
    void (*DrawRotatedStretchPic)(int x, int y, int w, int h, float s1, float t1, float s2, float t2,
                                  float angle, const float *color, const shader_s *shader);
    void (*DrawStretchPoly)(const poly_s *poly, float x_offset, float y_offset);
    // Decoupled poly submission (avoids requiring struct poly_s definition inside source/hud/)
    void (*DrawPoly2D)(int numverts, const float (*verts)[4], const float (*stcoords)[2],
                       const std::uint8_t (*colors)[4], int numelems, const unsigned short *elems,
                       const shader_s *shader);
    void (*GetScissor)(int *x, int *y, int *w, int *h);
    void (*SetScissor)(int x, int y, int w, int h);
    shader_s *(*RegisterPic)(const char *name);
    shader_s *(*WhiteShader)(void);

    // FreeType fonts (maps directly to SCR_* imports in both cgame and ui)
    qfontface_s *(*RegisterFont)(const char *family, int style, unsigned int size);
    // Optional (nullable): maps to SCR_RegisterSpecialFont in cgame; falls back to RegisterFont if NULL
    qfontface_s *(*RegisterSpecialFont)(const char *family, int style, unsigned int size);
    int (*DrawString)(int x, int y, int align, const char *str, qfontface_s *font, float *color, int flags);
    std::size_t (*DrawStringWidth)(int x, int y, int align, const char *str, std::size_t maxwidth,
                                   qfontface_s *font, float *color, int flags);
    void (*DrawClampString)(int x, int y, const char *str, int xmin, int ymin, int xmax, int ymax,
                            qfontface_s *font, float *color, int flags);
    // Optional (nullable): maps to SCR_DrawRawChar in cgame (used by crosshair glyph font)
    void (*DrawRawChar)(int x, int y, wchar_t num, qfontface_s *font, float *color);
    std::size_t (*FontHeight)(qfontface_s *font);
    std::size_t (*StrWidth)(const char *str, qfontface_s *font, std::size_t maxlen, int flags);

    // Filesystem (maps directly to fs_import_s in both cgame and ui)
    int (*FS_FOpenFile)(const char *filename, int *filenum, int mode);
    int (*FS_Read)(void *buffer, std::size_t len, int file);
    int (*FS_Write)(const void *buffer, std::size_t len, int file);
    void (*FS_FCloseFile)(int file);
    int (*FS_GetFileList)(const char *dir, const char *extension, char *buf, std::size_t bufsize, int start, int end);

    // CVars, timing, logging
    float (*CvarValue)(const char *name);
    const char *(*CvarString)(const char *name);
    unsigned int (*Milliseconds)(void);
    hud_log_fn Log;

    // Optional (nullable): copies UTF-8/ASCII clipboard text into `out` (NUL-terminated,
    // truncated to cap - 1). Returns true if non-empty text was written.
    bool (*GetClipboardText)(char *out, std::size_t cap);

    // Optional native cgame widget hook (NULL in ui editor / tests)
    hud_draw_native_widget_fn DrawNativeWidget;
};

#endif // HUD_HOST_H
