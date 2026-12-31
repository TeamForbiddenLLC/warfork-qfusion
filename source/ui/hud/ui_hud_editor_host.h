#ifndef __UI_HUD_EDITOR_HOST_H__
#define __UI_HUD_EDITOR_HOST_H__

#include "../../hud/hud_host.h"
#include "../../hud_editor/hud_editor.h"

namespace WSWUI
{

class UI_Main;

// Thin host adapter bridging source/ui (refImport, SCR_*, fsImport, Cvar_*, key_menu)
// to the standalone, lazy-allocated source/hud_editor library.
// Zero libRocket/PorkUI/AngelScript types leak into source/hud_editor/.
class UI_HudEditorHost
{
public:
	UI_HudEditorHost( void );
	~UI_HudEditorHost( void );

	bool isOpen( void ) const { return editor != nullptr; }
	bool isCloseRequested( void ) const;

	void open( UI_Main *ui, const char *hudName, int initialMouseX, int initialMouseY, bool isSpecSlot = false );
	void close( UI_Main *ui, bool restoreState );

	void mouseMove( int x, int y );
	void keyEvent( UI_Main *ui, int key, bool pressed );
	void charEvent( wchar_t c );
	void render( UI_Main *ui, int vidW, int vidH, unsigned int timeMs, bool inGame );

	void invalidateAssets( void );

private:
	void initHostCallbacks( void );
	static void onEditorSave( const char *savedName, bool equipAfterSave, void *user );

	hud_host_t host;
	hud_editor_t *editor;
	UI_Main *ownerUI;
	bool openedFromMenu;
	bool editingSpecSlot;
};

} // namespace WSWUI

#endif // __UI_HUD_EDITOR_HOST_H__
