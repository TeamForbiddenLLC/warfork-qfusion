#ifndef HUD_EDITOR_H
#define HUD_EDITOR_H

#include "hud_editor_controls.h"
#include "hud_host.h"
#include "hud_profile.h"

#include <cstddef>

struct hud_editor_t;

// Optional callback invoked when the editor saves a profile (Save / Save As).
// `saved_name` is the profile base name without ".hud" (e.g. "my_custom_hud").
// `equip_after_save`: false on plain Save (preserves current cg_clientHUD/cg_specHUD when editing
// another profile), or checkbox value (default true) on SaveAs.
typedef void (*hud_editor_on_save_fn)(const char *saved_name, bool equip_after_save, void *user);

static constexpr int HUD_EDITOR_MAX_UNDO = 64;

// Strictly lazy-allocated: heap-allocates hud_editor_t (including 64-step undo ring buffer).
hud_editor_t *HudEditor_Create(const hud_host_t *host,
                               const char *initial_hud_name,
                               bool in_live_match,
                               hud_editor_on_save_fn on_save = nullptr,
                               void *on_save_user = nullptr,
                               bool is_spec_slot = false);

// Completely frees all memory allocated by HudEditor_Create. Safe on nullptr.
void HudEditor_Destroy(hud_editor_t *ed);

void HudEditor_MouseMove(hud_editor_t *ed, int x, int y);

// Returns false when requesting editor close (e.g. Escape when no popup/modal/text focus active).
bool HudEditor_KeyEvent(hud_editor_t *ed, int key, bool down);

void HudEditor_CharEvent(hud_editor_t *ed, wchar_t ch);

void HudEditor_Render(hud_editor_t *ed, int vid_w, int vid_h, unsigned int time_ms, bool in_game);

// Query & testing helpers
bool HudEditor_IsCloseRequested(const hud_editor_t *ed);
bool HudEditor_IsDirty(const hud_editor_t *ed);
const char *HudEditor_GetProfileName(const hud_editor_t *ed);
const hud_profile_t *HudEditor_GetProfile(const hud_editor_t *ed);
hud_profile_t *HudEditor_GetMutableProfile(hud_editor_t *ed);
bool HudEditor_IsLoadedAsTemplate(const hud_editor_t *ed);
bool HudEditor_IsSpecSlot(const hud_editor_t *ed);
bool HudEditor_IsFitMode(const hud_editor_t *ed);
void HudEditor_SetFitMode(hud_editor_t *ed, bool fit_mode);
hud_mock_preset_t HudEditor_GetMockPreset(const hud_editor_t *ed);
void HudEditor_SetMockPreset(hud_editor_t *ed, hud_mock_preset_t preset);
bool HudEditor_GetDirtyConfirmOpen(const hud_editor_t *ed);
bool HudEditor_GetSaveAsOpen(const hud_editor_t *ed);
bool HudEditor_GetLegacyImportModalOpen(const hud_editor_t *ed);
bool HudEditor_IsTextInputFocused(const hud_editor_t *ed);
bool HudEditor_ConvertCurrentLegacy(hud_editor_t *ed, char *out_summary = nullptr, std::size_t out_cap = 0);
void HudEditor_ScreenToCanvas(const hud_editor_t *ed, float sx, float sy,
                              float *out_cx, float *out_cy);
void HudEditor_CanvasToScreen(const hud_editor_t *ed, float cx, float cy,
                              float *out_sx, float *out_sy);
bool HudEditor_ConvertWidgetDimUnit(hud_editor_t *ed, int widget_idx,
                                    bool is_x_axis, bool is_size, hud_unit_t new_unit);
bool HudEditor_SetWidgetAnchorPivotSafeArea(hud_editor_t *ed, int widget_idx,
                                            hud_anchor_h_t ah, hud_anchor_v_t av,
                                            hud_anchor_h_t ph, hud_anchor_v_t pv,
                                            bool use_safe_area, bool preserve_screen_pos);
bool HudEditor_SetWidgetParent(hud_editor_t *ed, int widget_idx,
                               const char *new_parent_id, bool preserve_screen_pos);

// 64-step undo/redo ring buffer API
void HudEditor_PushUndoSnapshot(hud_editor_t *ed);
bool HudEditor_CanUndo(const hud_editor_t *ed);
bool HudEditor_CanRedo(const hud_editor_t *ed);
bool HudEditor_Undo(hud_editor_t *ed);
bool HudEditor_Redo(hud_editor_t *ed);
int  HudEditor_GetUndoCount(const hud_editor_t *ed);
int  HudEditor_GetRedoCount(const hud_editor_t *ed);

// Persistence helpers
bool HudEditor_Save(hud_editor_t *ed, char *err_buf = nullptr, std::size_t err_cap = 0);
bool HudEditor_SaveAs(hud_editor_t *ed, const char *new_name,
                      char *err_buf = nullptr, std::size_t err_cap = 0,
                      bool equip_after_save = true);
bool HudEditor_Revert(hud_editor_t *ed);
void HudEditor_ResetDefault(hud_editor_t *ed);
void HudEditor_InvalidateFonts(hud_editor_t *ed);

void HudEditor_NotifyUnsavedWarning(hud_editor_t *ed, const char *msg);
bool HudEditor_FlushColorPicker(hud_editor_t *ed);

#endif // HUD_EDITOR_H
