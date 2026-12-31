#include "ui_precompiled.h"
#include "kernel/ui_common.h"
#include "kernel/ui_main.h"
#include "hud/ui_hud_editor_host.h"
#include "../../hud/hud_widgets.h"

#include "../qcommon/mod_fs.h"
#include "../cgame/ref.h"
#include "../gameshared/q_keycodes.h"
#include "../gameshared/q_comref.h"

#include <cstring>

// Compile-time verification that hud_editor_controls.h key/FS constants match gameshared
static_assert( HUD_ED_KEY_TAB == K_TAB, "HUD_ED_KEY_TAB mismatch" );
static_assert( HUD_ED_KEY_ENTER == K_ENTER, "HUD_ED_KEY_ENTER mismatch" );
static_assert( HUD_ED_KEY_ESCAPE == K_ESCAPE, "HUD_ED_KEY_ESCAPE mismatch" );
static_assert( HUD_ED_KEY_SPACE == K_SPACE, "HUD_ED_KEY_SPACE mismatch" );
static_assert( HUD_ED_KEY_BACKSPACE == K_BACKSPACE, "HUD_ED_KEY_BACKSPACE mismatch" );
static_assert( HUD_ED_KEY_UPARROW == K_UPARROW, "HUD_ED_KEY_UPARROW mismatch" );
static_assert( HUD_ED_KEY_DOWNARROW == K_DOWNARROW, "HUD_ED_KEY_DOWNARROW mismatch" );
static_assert( HUD_ED_KEY_LEFTARROW == K_LEFTARROW, "HUD_ED_KEY_LEFTARROW mismatch" );
static_assert( HUD_ED_KEY_RIGHTARROW == K_RIGHTARROW, "HUD_ED_KEY_RIGHTARROW mismatch" );
static_assert( HUD_ED_KEY_LALT == K_LALT, "HUD_ED_KEY_LALT mismatch" );
static_assert( HUD_ED_KEY_RALT == K_RALT, "HUD_ED_KEY_RALT mismatch" );
static_assert( HUD_ED_KEY_LCTRL == K_LCTRL, "HUD_ED_KEY_LCTRL mismatch" );
static_assert( HUD_ED_KEY_RCTRL == K_RCTRL, "HUD_ED_KEY_RCTRL mismatch" );
static_assert( HUD_ED_KEY_LSHIFT == K_LSHIFT, "HUD_ED_KEY_LSHIFT mismatch" );
static_assert( HUD_ED_KEY_RSHIFT == K_RSHIFT, "HUD_ED_KEY_RSHIFT mismatch" );
static_assert( HUD_ED_KEY_F1 == K_F1, "HUD_ED_KEY_F1 mismatch" );
static_assert( HUD_ED_KEY_F2 == K_F2, "HUD_ED_KEY_F2 mismatch" );
static_assert( HUD_ED_KEY_DEL == K_DEL, "HUD_ED_KEY_DEL mismatch" );
static_assert( HUD_ED_KEY_PGDN == K_PGDN, "HUD_ED_KEY_PGDN mismatch" );
static_assert( HUD_ED_KEY_PGUP == K_PGUP, "HUD_ED_KEY_PGUP mismatch" );
static_assert( HUD_ED_KEY_HOME == K_HOME, "HUD_ED_KEY_HOME mismatch" );
static_assert( HUD_ED_KEY_END == K_END, "HUD_ED_KEY_END mismatch" );
static_assert( HUD_ED_KEY_KP_HOME == KP_HOME, "HUD_ED_KEY_KP_HOME mismatch" );
static_assert( HUD_ED_KEY_KP_UPARROW == KP_UPARROW, "HUD_ED_KEY_KP_UPARROW mismatch" );
static_assert( HUD_ED_KEY_KP_PGUP == KP_PGUP, "HUD_ED_KEY_KP_PGUP mismatch" );
static_assert( HUD_ED_KEY_KP_LEFTARROW == KP_LEFTARROW, "HUD_ED_KEY_KP_LEFTARROW mismatch" );
static_assert( HUD_ED_KEY_KP_RIGHTARROW == KP_RIGHTARROW, "HUD_ED_KEY_KP_RIGHTARROW mismatch" );
static_assert( HUD_ED_KEY_KP_END == KP_END, "HUD_ED_KEY_KP_END mismatch" );
static_assert( HUD_ED_KEY_KP_DOWNARROW == KP_DOWNARROW, "HUD_ED_KEY_KP_DOWNARROW mismatch" );
static_assert( HUD_ED_KEY_KP_PGDN == KP_PGDN, "HUD_ED_KEY_KP_PGDN mismatch" );
static_assert( HUD_ED_KEY_KP_DEL == KP_DEL, "HUD_ED_KEY_KP_DEL mismatch" );
static_assert( HUD_ED_KEY_KP_ENTER == KP_ENTER, "HUD_ED_KEY_KP_ENTER mismatch" );
static_assert( HUD_ED_KEY_MOUSE1 == K_MOUSE1, "HUD_ED_KEY_MOUSE1 mismatch" );
static_assert( HUD_ED_KEY_MOUSE2 == K_MOUSE2, "HUD_ED_KEY_MOUSE2 mismatch" );
static_assert( HUD_ED_KEY_MOUSE3 == K_MOUSE3, "HUD_ED_KEY_MOUSE3 mismatch" );
static_assert( HUD_ED_KEY_MWHEELUP == K_MWHEELUP, "HUD_ED_KEY_MWHEELUP mismatch" );
static_assert( HUD_ED_KEY_MWHEELDOWN == K_MWHEELDOWN, "HUD_ED_KEY_MWHEELDOWN mismatch" );
static_assert( HUD_ED_KEY_MOUSE1DBLCLK == K_MOUSE1DBLCLK, "HUD_ED_KEY_MOUSE1DBLCLK mismatch" );

static_assert( HUD_ED_FS_READ == FS_READ, "HUD_ED_FS_READ mismatch" );
static_assert( HUD_ED_FS_WRITE == FS_WRITE, "HUD_ED_FS_WRITE mismatch" );

namespace WSWUI
{

namespace
{

static struct shader_s *s_uiHudWhiteShader = nullptr;

static struct shader_s *UI_HudHost_WhiteShader( void )
{
	if( !s_uiHudWhiteShader ) {
		s_uiHudWhiteShader = R_RegisterPic( "$whiteimage" );
	}
	return s_uiHudWhiteShader;
}

static void UI_HudHost_DrawStretchPic( int x, int y, int w, int h,
	float s1, float t1, float s2, float t2,
	const float *color, const shader_s *shader )
{
	RF_DrawStretchPic( x, y, w, h, s1, t1, s2, t2, color, shader );
}

static void UI_HudHost_DrawRotatedStretchPic( int x, int y, int w, int h,
	float s1, float t1, float s2, float t2,
	float angle, const float *color, const shader_s *shader )
{
	RF_DrawRotatedStretchPic( x, y, w, h, s1, t1, s2, t2, angle, color, shader );
}

static void UI_HudHost_DrawStretchPoly( const poly_s *poly, float x_offset, float y_offset )
{
	RF_DrawStretchPoly( poly, x_offset, y_offset );
}

static void UI_HudHost_DrawPoly2D( int numverts, const float ( *verts )[4], const float ( *stcoords )[2],
	const std::uint8_t ( *colors )[4], int numelems, const unsigned short *elems,
	const shader_s *shader )
{
	if( numverts <= 0 || !verts || numelems <= 0 || !elems ) {
		return;
	}

	poly_t poly;
	poly.numverts = numverts;
	poly.verts = reinterpret_cast<vec4_t *>( const_cast<float ( * )[4]>( verts ) );
	poly.normals = nullptr;
	poly.stcoords = reinterpret_cast<vec2_t *>( const_cast<float ( * )[2]>( stcoords ) );
	poly.colors = reinterpret_cast<byte_vec4_t *>( const_cast<std::uint8_t ( * )[4]>( colors ) );
	poly.numelems = numelems;
	poly.elems = const_cast<unsigned short *>( elems );
	poly.shader = const_cast<shader_s *>( shader ? shader : UI_HudHost_WhiteShader() );
	poly.fognum = 0;

	RF_DrawStretchPoly( &poly, 0.0f, 0.0f );
}

static void UI_HudHost_GetScissor( int *x, int *y, int *w, int *h )
{
	RF_GetScissor( x, y, w, h );
}

static void UI_HudHost_SetScissor( int x, int y, int w, int h )
{
	RF_SetScissor( x, y, w, h );
}

static shader_s *UI_HudHost_RegisterPic( const char *name )
{
	if( !name || !name[0] ) {
		return nullptr;
	}
	return R_RegisterPic( name );
}

static const char *UI_HudResolveFontFamily( const char *family )
{
	if( !family || !family[0] || !Q_stricmp( family, "default" ) || !Q_stricmp( family, "con_fontSystem" ) ) {
		const char *sysFam = trap::Cvar_String( "con_fontSystemFamily" );
		return ( sysFam && sysFam[0] ) ? sysFam : "Droid Sans";
	}
	if( !Q_stricmp( family, "con_fontSystemMono" ) ) {
		const char *monoFam = trap::Cvar_String( "con_fontSystemMonoFamily" );
		return ( monoFam && monoFam[0] ) ? monoFam : "Droid Sans Mono";
	}
	return family;
}

static qfontface_s *UI_HudHost_RegisterFont( const char *family, int style, unsigned int size )
{
	return UI_IMPORT.SCR_RegisterFont( UI_HudResolveFontFamily( family ), style, size );
}

static int UI_HudHost_DrawString( int x, int y, int align, const char *str,
	qfontface_s *font, float *color, int flags )
{
	return UI_IMPORT.SCR_DrawString( x, y, align, str, font, color, flags );
}

static std::size_t UI_HudHost_DrawStringWidth( int x, int y, int align, const char *str,
	std::size_t maxwidth, qfontface_s *font, float *color, int flags )
{
	return UI_IMPORT.SCR_DrawStringWidth( x, y, align, str, maxwidth, font, color, flags );
}

static void UI_HudHost_DrawClampString( int x, int y, const char *str,
	int xmin, int ymin, int xmax, int ymax,
	qfontface_s *font, float *color, int flags )
{
	UI_IMPORT.SCR_DrawClampString( x, y, str, xmin, ymin, xmax, ymax, font, color, flags );
}

static std::size_t UI_HudHost_FontHeight( qfontface_s *font )
{
	return UI_IMPORT.SCR_FontHeight( font );
}

static std::size_t UI_HudHost_StrWidth( const char *str, qfontface_s *font,
	std::size_t maxlen, int flags )
{
	return UI_IMPORT.SCR_strWidth( str, font, maxlen, flags );
}

static int UI_HudHost_FS_FOpenFile( const char *filename, int *filenum, int mode )
{
	return FS_FOpenFile( filename, filenum, mode );
}

static int UI_HudHost_FS_Read( void *buffer, std::size_t len, int file )
{
	return FS_Read( buffer, len, file );
}

static int UI_HudHost_FS_Write( const void *buffer, std::size_t len, int file )
{
	return FS_Write( buffer, len, file );
}

static void UI_HudHost_FS_FCloseFile( int file )
{
	FS_FCloseFile( file );
}

static int UI_HudHost_FS_GetFileList( const char *dir, const char *extension,
	char *buf, std::size_t bufsize, int start, int end )
{
	return FS_GetFileList( dir, extension, buf, bufsize, start, end );
}

static float UI_HudHost_CvarValue( const char *name )
{
	return trap::Cvar_Value( name );
}

static const char *UI_HudHost_CvarString( const char *name )
{
	return trap::Cvar_String( name );
}

static unsigned int UI_HudHost_Milliseconds( void )
{
	return trap::Milliseconds();
}

static void UI_HudHost_Log( const char *msg, void *user )
{
	(void)user;
	if( msg && msg[0] ) {
		Com_Printf( "[hud_editor] %s\n", msg );
	}
}

static bool UI_HudHost_GetClipboardText( char *out, std::size_t cap )
{
	if( !out || cap == 0 ) {
		return false;
	}
	out[0] = '\0';
	if( cap == 1 ) {
		return false;
	}

	char *data = trap::CL_GetClipboardData( false );
	if( !data ) {
		return false;
	}

	std::size_t n = 0;
	while( n + 1 < cap && data[n] != '\0' ) {
		out[n] = data[n];
		++n;
	}
	// Avoid splitting a multi-byte UTF-8 sequence when truncating
	if( data[n] != '\0' && ( static_cast<unsigned char>( data[n] ) & 0xC0 ) == 0x80 ) {
		while( n > 0 && ( static_cast<unsigned char>( out[n - 1] ) & 0xC0 ) == 0x80 ) {
			--n;
		}
		if( n > 0 && ( static_cast<unsigned char>( out[n - 1] ) & 0x80 ) != 0 ) {
			--n;
		}
	}
	out[n] = '\0';

	trap::CL_FreeClipboardData( data );
	return n > 0;
}

static bool UI_ExtractScreenshotCommand( const char *binding, char *outCmd, std::size_t outCap )
{
	if( !binding || !binding[0] || !outCmd || outCap < 16 ) {
		return false;
	}

	const char *p = binding;
	while( *p != '\0' ) {
		// Find end of current ';' delimited command segment (respecting double quotes)
		const char *segStart = p;
		bool inQuotes = false;
		while( *p != '\0' ) {
			if( *p == '"' ) {
				inQuotes = !inQuotes;
			} else if( *p == ';' && !inQuotes ) {
				break;
			}
			++p;
		}
		const char *segEnd = p;
		if( *p == ';' ) {
			++p;
		}

		// Trim leading whitespace
		while( segStart < segEnd && ( *segStart == ' ' || *segStart == '\t' || *segStart == '\r' || *segStart == '\n' ) ) {
			++segStart;
		}
		// Trim trailing whitespace
		while( segEnd > segStart && ( segEnd[-1] == ' ' || segEnd[-1] == '\t' || segEnd[-1] == '\r' || segEnd[-1] == '\n' ) ) {
			--segEnd;
		}
		if( segStart >= segEnd ) {
			continue;
		}

		// Extract first command token
		const char *tokEnd = segStart;
		while( tokEnd < segEnd && *tokEnd != ' ' && *tokEnd != '\t' && *tokEnd != '\r' && *tokEnd != '\n' ) {
			++tokEnd;
		}
		const std::size_t tokLen = static_cast<std::size_t>( tokEnd - segStart );
		if( tokLen == 10 && !Q_strnicmp( segStart, "screenshot", 10 ) ) {
			const std::size_t segLen = static_cast<std::size_t>( segEnd - segStart );
			if( segLen + 2 <= outCap ) {
				std::memcpy( outCmd, segStart, segLen );
				outCmd[segLen] = '\n';
				outCmd[segLen + 1] = '\0';
				return true;
			}
		}
	}

	return false;
}

} // namespace

UI_HudEditorHost::UI_HudEditorHost( void )
	: editor( nullptr ), ownerUI( nullptr ), openedFromMenu( false ), editingSpecSlot( false )
{
	initHostCallbacks();
}

UI_HudEditorHost::~UI_HudEditorHost( void )
{
	if( editor ) {
		HudEditor_Destroy( editor );
		editor = nullptr;
	}
	trap::Cvar_ForceSet( "hud_editor_active", "0" );
}

void UI_HudEditorHost::initHostCallbacks( void )
{
	std::memset( &host, 0, sizeof( host ) );
	host.user = this;
	host.DrawStretchPic = UI_HudHost_DrawStretchPic;
	host.DrawRotatedStretchPic = UI_HudHost_DrawRotatedStretchPic;
	host.DrawStretchPoly = UI_HudHost_DrawStretchPoly;
	host.DrawPoly2D = UI_HudHost_DrawPoly2D;
	host.GetScissor = UI_HudHost_GetScissor;
	host.SetScissor = UI_HudHost_SetScissor;
	host.RegisterPic = UI_HudHost_RegisterPic;
	host.WhiteShader = UI_HudHost_WhiteShader;
	host.RegisterFont = UI_HudHost_RegisterFont;
	host.RegisterSpecialFont = nullptr;
	host.DrawString = UI_HudHost_DrawString;
	host.DrawStringWidth = UI_HudHost_DrawStringWidth;
	host.DrawClampString = UI_HudHost_DrawClampString;
	host.DrawRawChar = nullptr;
	host.FontHeight = UI_HudHost_FontHeight;
	host.StrWidth = UI_HudHost_StrWidth;
	host.FS_FOpenFile = UI_HudHost_FS_FOpenFile;
	host.FS_Read = UI_HudHost_FS_Read;
	host.FS_Write = UI_HudHost_FS_Write;
	host.FS_FCloseFile = UI_HudHost_FS_FCloseFile;
	host.FS_GetFileList = UI_HudHost_FS_GetFileList;
	host.CvarValue = UI_HudHost_CvarValue;
	host.CvarString = UI_HudHost_CvarString;
	host.Milliseconds = UI_HudHost_Milliseconds;
	host.Log = UI_HudHost_Log;
	host.GetClipboardText = UI_HudHost_GetClipboardText;
	host.DrawNativeWidget = nullptr;
}

bool UI_HudEditorHost::isCloseRequested( void ) const
{
	return editor && HudEditor_IsCloseRequested( editor );
}

void UI_HudEditorHost::open( UI_Main *ui, const char *hudName, int initialMouseX, int initialMouseY, bool isSpecSlot )
{
	if( !ui ) {
		return;
	}
	if( editor ) {
		if( HudEditor_IsDirty( editor ) ) {
			trap::CL_SetKeyDest( key_menu );
			if( ui->getRocket() ) {
				ui->getRocket()->hideCursor( UI_CONTEXT_MAIN, RocketModule::HIDECURSOR_REFRESH, 0 );
			}
			HudEditor_NotifyUnsavedWarning( editor, "Save or discard current changes before switching HUD" );
			return;
		}
		HudEditor_Destroy( editor );
		editor = nullptr;
	}

	ownerUI = ui;
	openedFromMenu = ui->isMenuVisible();
	editingSpecSlot = isSpecSlot;

	const char *targetHud = hudName;
	if( !targetHud || !targetHud[0] || !std::strcmp( targetHud, "-" ) ) {
		targetHud = trap::Cvar_String( isSpecSlot ? "cg_specHUD" : "cg_clientHUD" );
	}
	if( !targetHud || !targetHud[0] ) {
		targetHud = isSpecSlot ? "spec" : "default";
	}

	const bool inGame = ( ui->getRefreshState().clientState == CA_ACTIVE );
	const bool inLiveMatch = inGame && !ui->getDemoInfo()->getPlaying();

	trap::Cvar_Get( "hud_editor_active", "0", 0 );
	trap::Cvar_ForceSet( "hud_editor_active", "1" );

	editor = HudEditor_Create( &host, targetHud, inLiveMatch, onEditorSave, this, isSpecSlot );
	if( !editor ) {
		trap::Cvar_ForceSet( "hud_editor_active", "0" );
		return;
	}

	HudEditor_MouseMove( editor, initialMouseX, initialMouseY );
	trap::CL_SetKeyDest( key_menu );
	if( ui->getRocket() ) {
		ui->getRocket()->hideCursor( UI_CONTEXT_MAIN, RocketModule::HIDECURSOR_REFRESH, 0 );
	}
}

void UI_HudEditorHost::close( UI_Main *ui, bool restoreState )
{
	const bool wasOpen = ( editor != nullptr );
	if( editor ) {
		HudEditor_Destroy( editor );
		editor = nullptr;
	}

	trap::Cvar_ForceSet( "hud_editor_active", "0" );

	if( !wasOpen || !restoreState || !ui ) {
		return;
	}

	if( openedFromMenu || ui->getRefreshState().clientState != CA_ACTIVE ) {
		ui->refreshHudsList();
		if( !ui->isMenuVisible() ) {
			ui->showUI( true );
		} else {
			trap::CL_SetKeyDest( key_menu );
		}
	} else {
		ui->showUI( false );
	}
}

void UI_HudEditorHost::mouseMove( int x, int y )
{
	if( editor ) {
		HudEditor_MouseMove( editor, x, y );
	}
}

void UI_HudEditorHost::keyEvent( UI_Main *ui, int key, bool pressed )
{
	if( !editor ) {
		return;
	}
	if( pressed ) {
		const bool isReserved = ( key == K_ESCAPE ||
			key == K_MOUSE1 || key == K_MOUSE2 || key == K_MOUSE3 ||
			key == K_MOUSE1DBLCLK || key == K_MWHEELUP || key == K_MWHEELDOWN );
		if( !isReserved ) {
			const bool isFunctionKey = ( key >= K_F1 && key <= K_F15 );
			if( isFunctionKey || !HudEditor_IsTextInputFocused( editor ) ) {
				const char *binding = trap::Key_GetBindingBuf( key );
				char cmd[256];
				if( UI_ExtractScreenshotCommand( binding, cmd, sizeof( cmd ) ) ) {
					trap::Cmd_ExecuteText( EXEC_APPEND, cmd );
					return;
				}
			}
		}
	}
	if( !HudEditor_KeyEvent( editor, key, pressed ) ) {
		close( ui, true );
	}
}

void UI_HudEditorHost::charEvent( wchar_t c )
{
	if( editor ) {
		HudEditor_CharEvent( editor, c );
	}
}

void UI_HudEditorHost::render( UI_Main *ui, int vidW, int vidH, unsigned int timeMs, bool inGame )
{
	if( !editor ) {
		return;
	}
	if( !trap::Key_IsDown( K_LCTRL ) && !trap::Key_IsDown( K_RCTRL ) ) {
		HudEditor_KeyEvent( editor, K_LCTRL, false );
	}
	if( !trap::Key_IsDown( K_LALT ) && !trap::Key_IsDown( K_RALT ) ) {
		HudEditor_KeyEvent( editor, K_LALT, false );
	}
	if( !trap::Key_IsDown( K_LSHIFT ) && !trap::Key_IsDown( K_RSHIFT ) ) {
		HudEditor_KeyEvent( editor, K_LSHIFT, false );
	}
	if( !trap::Key_IsDown( K_SPACE ) ) {
		HudEditor_KeyEvent( editor, K_SPACE, false );
	}
	if( !trap::Key_IsDown( K_MOUSE1 ) ) {
		HudEditor_KeyEvent( editor, K_MOUSE1, false );
	}
	if( !trap::Key_IsDown( K_MOUSE2 ) ) {
		HudEditor_KeyEvent( editor, K_MOUSE2, false );
	}
	if( !trap::Key_IsDown( K_MOUSE3 ) ) {
		HudEditor_KeyEvent( editor, K_MOUSE3, false );
	}
	RF_SetScissor( 0, 0, vidW, vidH );
	HudEditor_Render( editor, vidW, vidH, timeMs, inGame );
	if( HudEditor_IsCloseRequested( editor ) ) {
		close( ui, true );
	}
}

void UI_HudEditorHost::invalidateAssets( void )
{
	s_uiHudWhiteShader = nullptr;
	HudInvalidateShaderCache();
	if( editor ) {
		HudEditor_InvalidateFonts( editor );
	}
}

void UI_HudEditorHost::onEditorSave( const char *savedName, bool equipAfterSave, void *user )
{
	UI_HudEditorHost *self = static_cast<UI_HudEditorHost *>( user );
	if( !self || !self->ownerUI ) {
		return;
	}

	if( equipAfterSave && savedName && savedName[0] != '\0' ) {
		trap::Cvar_Set( self->editingSpecSlot ? "cg_specHUD" : "cg_clientHUD", savedName );
	}

	self->ownerUI->refreshHudsList();
	if( self->ownerUI->getRefreshState().clientState == CA_ACTIVE ) {
		trap::Cmd_ExecuteText( EXEC_APPEND, "hud_reload\n" );
	}
}

} // namespace WSWUI
