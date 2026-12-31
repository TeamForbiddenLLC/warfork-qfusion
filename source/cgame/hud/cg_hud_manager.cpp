#include "cg_hud_manager.h"

#include "../cg_local.h"
#include "../../qcommon/mod_fs.h"

#include "../../hud/hud_coord.h"
#include "../../hud/hud_draw2d.h"
#include "../../hud/hud_format.h"
#include "../../hud/hud_host.h"
#include "../../hud/hud_profile.h"
#include "../../hud/hud_telemetry.h"
#include "../../hud/hud_widgets.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Compile-time verification that source/hud/ canonical constants match gameshared enums
static_assert( HUD_STAT_NOTSET == STAT_NOTSET, "HUD_STAT_NOTSET mismatch with STAT_NOTSET" );
static_assert( HUD_NUM_WEAPONS == WEAP_TOTAL, "HUD_NUM_WEAPONS mismatch with WEAP_TOTAL" );

static_assert( HUD_ITEM_NONE == 0, "HUD_ITEM_NONE mismatch" );
static_assert( HUD_ITEM_ARMOR_GA == ARMOR_GA, "HUD_ITEM_ARMOR_GA mismatch with ARMOR_GA" );
static_assert( HUD_ITEM_ARMOR_YA == ARMOR_YA, "HUD_ITEM_ARMOR_YA mismatch with ARMOR_YA" );
static_assert( HUD_ITEM_ARMOR_RA == ARMOR_RA, "HUD_ITEM_ARMOR_RA mismatch with ARMOR_RA" );
static_assert( HUD_ITEM_ARMOR_SHARD == ARMOR_SHARD, "HUD_ITEM_ARMOR_SHARD mismatch with ARMOR_SHARD" );
static_assert( HUD_ITEM_HEALTH_SMALL == HEALTH_SMALL, "HUD_ITEM_HEALTH_SMALL mismatch with HEALTH_SMALL" );
static_assert( HUD_ITEM_HEALTH_MEDIUM == HEALTH_MEDIUM, "HUD_ITEM_HEALTH_MEDIUM mismatch with HEALTH_MEDIUM" );
static_assert( HUD_ITEM_HEALTH_LARGE == HEALTH_LARGE, "HUD_ITEM_HEALTH_LARGE mismatch with HEALTH_LARGE" );
static_assert( HUD_ITEM_HEALTH_MEGA == HEALTH_MEGA, "HUD_ITEM_HEALTH_MEGA mismatch with HEALTH_MEGA" );
static_assert( HUD_ITEM_HEALTH_ULTRA == HEALTH_ULTRA, "HUD_ITEM_HEALTH_ULTRA mismatch with HEALTH_ULTRA" );
static_assert( HUD_ITEM_POWERUP_QUAD == POWERUP_QUAD, "HUD_ITEM_POWERUP_QUAD mismatch with POWERUP_QUAD" );
static_assert( HUD_ITEM_POWERUP_SHELL == POWERUP_SHELL, "HUD_ITEM_POWERUP_SHELL mismatch with POWERUP_SHELL" );
static_assert( HUD_ITEM_POWERUP_REGEN == POWERUP_REGEN, "HUD_ITEM_POWERUP_REGEN mismatch with POWERUP_REGEN" );

static_assert( HUD_WEAP_NONE == WEAP_NONE, "HUD_WEAP_NONE mismatch" );
static_assert( HUD_WEAP_GUNBLADE == WEAP_GUNBLADE, "HUD_WEAP_GUNBLADE mismatch" );
static_assert( HUD_WEAP_MACHINEGUN == WEAP_MACHINEGUN, "HUD_WEAP_MACHINEGUN mismatch" );
static_assert( HUD_WEAP_RIOTGUN == WEAP_RIOTGUN, "HUD_WEAP_RIOTGUN mismatch" );
static_assert( HUD_WEAP_GRENADELAUNCHER == WEAP_GRENADELAUNCHER, "HUD_WEAP_GRENADELAUNCHER mismatch" );
static_assert( HUD_WEAP_ROCKETLAUNCHER == WEAP_ROCKETLAUNCHER, "HUD_WEAP_ROCKETLAUNCHER mismatch" );
static_assert( HUD_WEAP_PLASMAGUN == WEAP_PLASMAGUN, "HUD_WEAP_PLASMAGUN mismatch" );
static_assert( HUD_WEAP_LASERGUN == WEAP_LASERGUN, "HUD_WEAP_LASERGUN mismatch" );
static_assert( HUD_WEAP_ELECTROBOLT == WEAP_ELECTROBOLT, "HUD_WEAP_ELECTROBOLT mismatch" );
static_assert( HUD_WEAP_INSTAGUN == WEAP_INSTAGUN, "HUD_WEAP_INSTAGUN mismatch" );

static_assert( HUD_TEAM_SPECTATOR == TEAM_SPECTATOR, "HUD_TEAM_SPECTATOR mismatch" );
static_assert( HUD_TEAM_PLAYERS == TEAM_PLAYERS, "HUD_TEAM_PLAYERS mismatch" );
static_assert( HUD_TEAM_ALPHA == TEAM_ALPHA, "HUD_TEAM_ALPHA mismatch" );
static_assert( HUD_TEAM_BETA == TEAM_BETA, "HUD_TEAM_BETA mismatch" );

static_assert( HUD_MATCH_NONE == MATCH_STATE_NONE, "HUD_MATCH_NONE mismatch" );
static_assert( HUD_MATCH_WARMUP == MATCH_STATE_WARMUP, "HUD_MATCH_WARMUP mismatch" );
static_assert( HUD_MATCH_COUNTDOWN == MATCH_STATE_COUNTDOWN, "HUD_MATCH_COUNTDOWN mismatch" );
static_assert( HUD_MATCH_PLAYTIME == MATCH_STATE_PLAYTIME, "HUD_MATCH_PLAYTIME mismatch" );
static_assert( HUD_MATCH_POSTMATCH == MATCH_STATE_POSTMATCH, "HUD_MATCH_POSTMATCH mismatch" );
static_assert( HUD_MATCH_WAITEXIT == MATCH_STATE_WAITEXIT, "HUD_MATCH_WAITEXIT mismatch" );

static_assert( HUD_FONT_NORMAL == QFONT_STYLE_NONE, "HUD_FONT_NORMAL mismatch" );
static_assert( HUD_FONT_ITALIC == QFONT_STYLE_ITALIC, "HUD_FONT_ITALIC mismatch" );
static_assert( HUD_FONT_BOLD == QFONT_STYLE_BOLD, "HUD_FONT_BOLD mismatch" );
static_assert( HUD_FONT_BOLD_ITALIC == ( QFONT_STYLE_ITALIC | QFONT_STYLE_BOLD ), "HUD_FONT_BOLD_ITALIC mismatch" );

static_assert( HUD_ALIGN_LEFT_TOP == ALIGN_LEFT_TOP, "HUD_ALIGN_LEFT_TOP mismatch" );
static_assert( HUD_ALIGN_CENTER_TOP == ALIGN_CENTER_TOP, "HUD_ALIGN_CENTER_TOP mismatch" );
static_assert( HUD_ALIGN_RIGHT_TOP == ALIGN_RIGHT_TOP, "HUD_ALIGN_RIGHT_TOP mismatch" );
static_assert( HUD_ALIGN_LEFT_MIDDLE == ALIGN_LEFT_MIDDLE, "HUD_ALIGN_LEFT_MIDDLE mismatch" );
static_assert( HUD_ALIGN_CENTER_MIDDLE == ALIGN_CENTER_MIDDLE, "HUD_ALIGN_CENTER_MIDDLE mismatch" );
static_assert( HUD_ALIGN_RIGHT_MIDDLE == ALIGN_RIGHT_MIDDLE, "HUD_ALIGN_RIGHT_MIDDLE mismatch" );
static_assert( HUD_ALIGN_LEFT_BOTTOM == ALIGN_LEFT_BOTTOM, "HUD_ALIGN_LEFT_BOTTOM mismatch" );
static_assert( HUD_ALIGN_CENTER_BOTTOM == ALIGN_CENTER_BOTTOM, "HUD_ALIGN_CENTER_BOTTOM mismatch" );
static_assert( HUD_ALIGN_RIGHT_BOTTOM == ALIGN_RIGHT_BOTTOM, "HUD_ALIGN_RIGHT_BOTTOM mismatch" );

static_assert( HUD_MAX_AWARDS == MAX_AWARD_LINES, "HUD_MAX_AWARDS mismatch with MAX_AWARD_LINES" );

static_assert( HUD_LAYOUT_SPECDEAD == STAT_LAYOUT_SPECDEAD, "HUD_LAYOUT_SPECDEAD mismatch" );
static_assert( HUD_LAYOUT_INSTANTRESPAWN == STAT_LAYOUT_INSTANTRESPAWN, "HUD_LAYOUT_INSTANTRESPAWN mismatch" );
static_assert( HUD_LAYOUT_SCOREBOARD == STAT_LAYOUT_SCOREBOARD, "HUD_LAYOUT_SCOREBOARD mismatch" );
static_assert( HUD_LAYOUT_TEAMTAB == STAT_LAYOUT_TEAMTAB, "HUD_LAYOUT_TEAMTAB mismatch" );

static_assert( HUD_PM_NORMAL == PM_NORMAL, "HUD_PM_NORMAL mismatch" );
static_assert( HUD_PM_SPECTATOR == PM_SPECTATOR, "HUD_PM_SPECTATOR mismatch" );
static_assert( HUD_PM_GIB == PM_GIB, "HUD_PM_GIB mismatch" );
static_assert( HUD_PM_FREEZE == PM_FREEZE, "HUD_PM_FREEZE mismatch" );
static_assert( HUD_PM_CHASECAM == PM_CHASECAM, "HUD_PM_CHASECAM mismatch" );

static_assert( HUD_KEY_FORWARD == KEYICON_FORWARD, "HUD_KEY_FORWARD mismatch" );
static_assert( HUD_KEY_BACKWARD == KEYICON_BACKWARD, "HUD_KEY_BACKWARD mismatch" );
static_assert( HUD_KEY_LEFT == KEYICON_LEFT, "HUD_KEY_LEFT mismatch" );
static_assert( HUD_KEY_RIGHT == KEYICON_RIGHT, "HUD_KEY_RIGHT mismatch" );
static_assert( HUD_KEY_FIRE == KEYICON_FIRE, "HUD_KEY_FIRE mismatch" );
static_assert( HUD_KEY_JUMP == KEYICON_JUMP, "HUD_KEY_JUMP mismatch" );
static_assert( HUD_KEY_CROUCH == KEYICON_CROUCH, "HUD_KEY_CROUCH mismatch" );
static_assert( HUD_KEY_SPECIAL == KEYICON_SPECIAL, "HUD_KEY_SPECIAL mismatch" );
static_assert( HUD_KEY_COUNT == KEYICON_TOTAL, "HUD_KEY_COUNT mismatch" );

// Extern cvars defined in cg_screen.cpp
extern cvar_t *cg_clientHUD;
extern cvar_t *cg_specHUD;
extern cvar_t *cg_debugHUD;
extern cvar_t *cg_showHUD;
extern cvar_t *cg_weaponlist;
extern cvar_t *cg_showSpeed;
extern cvar_t *cg_showPickup;
extern cvar_t *cg_showTimer;
extern cvar_t *cg_showPointedPlayer;
extern cvar_t *cg_showPressedKeys;
extern cvar_t *cg_showTeamLocations;
extern cvar_t *cg_showPlayerNames;
extern cvar_t *cg_showTeamMates;
extern cvar_t *cg_crosshair;
extern cvar_t *cg_crosshair_size;
extern cvar_t *cg_crosshair_color;
extern cvar_t *cg_crosshair_font;
extern cvar_t *cg_crosshair_strong;
extern cvar_t *cg_crosshair_strong_size;
extern cvar_t *cg_crosshair_strong_color;
extern cvar_t *cg_crosshair_damage_color;
extern float scr_damagetime_off;

static cvar_t *cg_hudScale = nullptr;
static cvar_t *cg_hudSafeAspect = nullptr;
static cvar_t *cg_hudLegacy = nullptr;
static cvar_t *hud_editor_active = nullptr;

static cvar_t *s_con_messageMode = nullptr;
static cvar_t *s_cl_download_name = nullptr;
static cvar_t *s_cl_download_percent = nullptr;
static cvar_t *s_cl_enablevoice = nullptr;

static char s_chat_bg_tex_name[128] = "";
static struct shader_s *s_chat_bg_shader = nullptr;
static bool s_chat_bg_shader_valid = false;

static void CG_HudInvalidateChatBgCache( void )
{
	s_chat_bg_tex_name[0] = '\0';
	s_chat_bg_shader = nullptr;
	s_chat_bg_shader_valid = false;
}

// Fixed static buffer for loading .hud files without per-frame or dynamic heap allocations
static const std::size_t CG_HUD_FILE_BUF_SIZE = 128u * 1024u;
static char s_hud_file_buf[CG_HUD_FILE_BUF_SIZE];

static hud_profile_t s_hud_profile;
static hud_telemetry_t s_hud_telemetry;
static hud_host_t s_hud_host;
static bool s_hud_initialized = false;
static bool s_native_active = false;
static bool s_chat_drawn_this_frame = false;

//=============================================================================
// Host Adapter Wrappers
//=============================================================================

static void CG_HudHost_DrawStretchPic( int x, int y, int w, int h,
	float s1, float t1, float s2, float t2,
	const float *color, const shader_s *shader )
{
	RF_DrawStretchPic( x, y, w, h, s1, t1, s2, t2, color, shader );
}

static void CG_HudHost_DrawRotatedStretchPic( int x, int y, int w, int h,
	float s1, float t1, float s2, float t2,
	float angle, const float *color, const shader_s *shader )
{
	RF_DrawRotatedStretchPic( x, y, w, h, s1, t1, s2, t2, angle, color, shader );
}

static void CG_HudHost_DrawStretchPoly( const poly_s *poly, float x_offset, float y_offset )
{
	RF_DrawStretchPoly( poly, x_offset, y_offset );
}

static void CG_HudHost_DrawPoly2D( int numverts, const float ( *verts )[4], const float ( *stcoords )[2],
	const std::uint8_t ( *colors )[4], int numelems, const unsigned short *elems,
	const shader_s *shader )
{
	if( numverts <= 0 || !verts || numelems <= 0 || !elems )
		return;

	poly_t poly;
	poly.numverts = numverts;
	poly.verts = reinterpret_cast<vec4_t *>( const_cast<float ( * )[4]>( verts ) );
	poly.normals = nullptr;
	poly.stcoords = reinterpret_cast<vec2_t *>( const_cast<float ( * )[2]>( stcoords ) );
	poly.colors = reinterpret_cast<byte_vec4_t *>( const_cast<std::uint8_t ( * )[4]>( colors ) );
	poly.numelems = numelems;
	poly.elems = const_cast<unsigned short *>( elems );
	poly.shader = const_cast<shader_s *>( shader ? shader : cgs.shaderWhite );
	poly.fognum = 0;

	RF_DrawStretchPoly( &poly, 0.0f, 0.0f );
}

static void CG_HudHost_GetScissor( int *x, int *y, int *w, int *h )
{
	RF_GetScissor( x, y, w, h );
}

static void CG_HudHost_SetScissor( int x, int y, int w, int h )
{
	RF_SetScissor( x, y, w, h );
}

static shader_s *CG_HudHost_RegisterPic( const char *name )
{
	if( !name || !name[0] )
		return nullptr;
	return R_RegisterPic( name );
}

static shader_s *CG_HudHost_WhiteShader( void )
{
	return cgs.shaderWhite;
}

static const char *CG_HudResolveFontFamily( const char *family )
{
	if( !family || !family[0] || !Q_stricmp( family, "con_fontSystem" ) )
		return cgs.fontSystemFamily;
	if( !Q_stricmp( family, "con_fontSystemMono" ) )
		return cgs.fontSystemMonoFamily;
	return family;
}

static qfontface_s *CG_HudHost_RegisterFont( const char *family, int style, unsigned int size )
{
	return trap_SCR_RegisterFont( CG_HudResolveFontFamily( family ), style, size );
}

static qfontface_s *CG_HudHost_RegisterSpecialFont( const char *family, int style, unsigned int size )
{
	return trap_SCR_RegisterSpecialFont( CG_HudResolveFontFamily( family ), style, size );
}

static int CG_HudHost_DrawString( int x, int y, int align, const char *str, qfontface_s *font, float *color, int flags )
{
	return CGAME_IMPORT.SCR_DrawString( x, y, align, str, font, color, flags );
}

static std::size_t CG_HudHost_DrawStringWidth( int x, int y, int align, const char *str, std::size_t maxwidth,
	qfontface_s *font, float *color, int flags )
{
	return CGAME_IMPORT.SCR_DrawStringWidth( x, y, align, str, maxwidth, font, color, flags );
}

static void CG_HudHost_DrawClampString( int x, int y, const char *str, int xmin, int ymin, int xmax, int ymax,
	qfontface_s *font, float *color, int flags )
{
	CGAME_IMPORT.SCR_DrawClampString( x, y, str, xmin, ymin, xmax, ymax, font, color, flags );
}

static void CG_HudHost_DrawRawChar( int x, int y, wchar_t num, qfontface_s *font, float *color )
{
	trap_SCR_DrawRawChar( x, y, num, font, color );
}

static std::size_t CG_HudHost_FontHeight( qfontface_s *font )
{
	return CGAME_IMPORT.SCR_FontHeight( font );
}

static std::size_t CG_HudHost_StrWidth( const char *str, qfontface_s *font, std::size_t maxlen, int flags )
{
	return CGAME_IMPORT.SCR_strWidth( str, font, maxlen, flags );
}

static int CG_HudHost_FS_FOpenFile( const char *filename, int *filenum, int mode )
{
	return FS_FOpenFile( filename, filenum, mode );
}

static int CG_HudHost_FS_Read( void *buffer, std::size_t len, int file )
{
	return FS_Read( buffer, len, file );
}

static int CG_HudHost_FS_Write( const void *buffer, std::size_t len, int file )
{
	return FS_Write( buffer, len, file );
}

static void CG_HudHost_FS_FCloseFile( int file )
{
	FS_FCloseFile( file );
}

static int CG_HudHost_FS_GetFileList( const char *dir, const char *extension, char *buf, std::size_t bufsize, int start, int end )
{
	return FS_GetFileList( dir, extension, buf, bufsize, start, end );
}

static float CG_HudHost_CvarValue( const char *name )
{
	return trap_Cvar_Value( name );
}

static const char *CG_HudHost_CvarString( const char *name )
{
	return trap_Cvar_String( name );
}

static unsigned int CG_HudHost_Milliseconds( void )
{
	return trap_Milliseconds();
}

static void CG_HudHost_Log( const char *msg, void *user )
{
	(void)user;
	if( msg && msg[0] )
		CG_Printf( "%s\n", msg );
}

static bool CG_HudHost_DrawNativeWidget( const hud_widget_t *w, const hud_viewport_t *vp, void *user )
{
	(void)user;
	if( !w || !vp )
		return false;

	switch( w->type )
	{
	case HUD_W_CHAT:
		{
			int pad_x = HudSafeRoundInt( w->style.padding_x * vp->unit_px );
			int pad_y = HudSafeRoundInt( w->style.padding_y * vp->unit_px );
			if( pad_x < 0 ) pad_x = 0;
			if( pad_y < 0 ) pad_y = 0;

			if( w->resolved_w <= 0 || w->resolved_h <= 0 ||
				w->resolved_w - pad_x * 2 <= 0 || w->resolved_h - pad_y * 2 <= 0 )
			{
				return true;
			}

			s_chat_drawn_this_frame = true;

			qfontface_s *font = HudAcquireWidgetFont( &s_hud_host, const_cast<hud_widget_t *>( w ), vp, false );
			if( !font )
				font = cgs.fontSystemSmall;
			const int font_px = w->cached_font_px > 0 ? w->cached_font_px : (int)trap_SCR_FontHeight( font );

			vec4_t back_color;
			if( s_hud_telemetry.chat_mode > 0 )
			{
				Vector4Copy( w->style.bg_color, back_color );
				if( back_color[3] <= 0.0f )
					Vector4Set( back_color, 0.0f, 0.0f, 0.0f, 1.0f );
			}
			else
			{
				Vector4Set( back_color, 0.0f, 0.0f, 0.0f, 0.0f );
			}

			const char *bg_tex = ( w->param_str[0] != '\0' ) ? w->param_str : "gfx/2d/chat1";
			if( !s_chat_bg_shader_valid || std::strcmp( s_chat_bg_tex_name, bg_tex ) != 0 )
			{
				Q_strncpyz( s_chat_bg_tex_name, bg_tex, sizeof( s_chat_bg_tex_name ) );
				s_chat_bg_shader = R_RegisterPic( bg_tex );
				s_chat_bg_shader_valid = true;
			}
			struct shader_s *back_shader = s_chat_bg_shader;
			char font_name[64];
			Q_strncpyz( font_name, CG_HudResolveFontFamily( w->style.font_family ), sizeof( font_name ) );

			CG_DrawChat( &cg.chat,
				w->resolved_x, w->resolved_y,
				font_name, font, font_px,
				w->resolved_w, w->resolved_h,
				pad_x, pad_y,
				back_color, back_shader );
			return true;
		}

	case HUD_W_MINIMAP:
		{
			if( CG_IsScoreboardShown() )
				return true;
			vec4_t color;
			Vector4Copy( w->style.fg_color, color );
			CG_DrawMiniMap( w->resolved_x, w->resolved_y, w->resolved_w, w->resolved_h,
				w->param_int[0] != 0, w->param_int[1] != 0, ALIGN_LEFT_TOP, color );
			return true;
		}

	case HUD_W_DAMAGE_NUMBERS:
		CG_DrawDamageNumbers();
		return true;

	case HUD_W_TEAMMATES:
		CG_DrawTeamMates();
		return true;

	default:
		return false;
	}
}

static void CG_HudInitHost( void )
{
	std::memset( &s_hud_host, 0, sizeof( s_hud_host ) );
	s_hud_host.user = nullptr;
	s_hud_host.DrawStretchPic = CG_HudHost_DrawStretchPic;
	s_hud_host.DrawRotatedStretchPic = CG_HudHost_DrawRotatedStretchPic;
	s_hud_host.DrawStretchPoly = CG_HudHost_DrawStretchPoly;
	s_hud_host.DrawPoly2D = CG_HudHost_DrawPoly2D;
	s_hud_host.GetScissor = CG_HudHost_GetScissor;
	s_hud_host.SetScissor = CG_HudHost_SetScissor;
	s_hud_host.RegisterPic = CG_HudHost_RegisterPic;
	s_hud_host.WhiteShader = CG_HudHost_WhiteShader;
	s_hud_host.RegisterFont = CG_HudHost_RegisterFont;
	s_hud_host.RegisterSpecialFont = CG_HudHost_RegisterSpecialFont;
	s_hud_host.DrawString = CG_HudHost_DrawString;
	s_hud_host.DrawStringWidth = CG_HudHost_DrawStringWidth;
	s_hud_host.DrawClampString = CG_HudHost_DrawClampString;
	s_hud_host.DrawRawChar = CG_HudHost_DrawRawChar;
	s_hud_host.FontHeight = CG_HudHost_FontHeight;
	s_hud_host.StrWidth = CG_HudHost_StrWidth;
	s_hud_host.FS_FOpenFile = CG_HudHost_FS_FOpenFile;
	s_hud_host.FS_Read = CG_HudHost_FS_Read;
	s_hud_host.FS_Write = CG_HudHost_FS_Write;
	s_hud_host.FS_FCloseFile = CG_HudHost_FS_FCloseFile;
	s_hud_host.FS_GetFileList = CG_HudHost_FS_GetFileList;
	s_hud_host.CvarValue = CG_HudHost_CvarValue;
	s_hud_host.CvarString = CG_HudHost_CvarString;
	s_hud_host.Milliseconds = CG_HudHost_Milliseconds;
	s_hud_host.Log = CG_HudHost_Log;
	s_hud_host.DrawNativeWidget = CG_HudHost_DrawNativeWidget;
}

//=============================================================================
// File Loading & Format Routing
//=============================================================================

static void CG_HudNormalizePath( const char *name, char *out_path, std::size_t out_cap )
{
	if( !name || !name[0] )
	{
		Q_strncpyz( out_path, "huds/default.hud", out_cap );
		return;
	}

	if( !Q_strnicmp( name, "huds/", 5 ) )
		Q_strncpyz( out_path, name, out_cap );
	else
		Q_snprintfz( out_path, out_cap, "huds/%s", name );

	COM_DefaultExtension( out_path, ".hud", out_cap );
}

static bool CG_HudReadFileIntoStaticBuffer( const char *path, std::size_t *out_len )
{
	int f = 0;
	const int len = FS_FOpenFile( path, &f, FS_READ );
	if( len < 0 )
		return false;

	if( len == 0 )
	{
		FS_FCloseFile( f );
		return false;
	}

	if( static_cast<std::size_t>( len ) >= CG_HUD_FILE_BUF_SIZE )
	{
		FS_FCloseFile( f );
		CG_Printf( "HUD: '%s' exceeds static buffer size (%u bytes)\n",
			path, static_cast<unsigned>( CG_HUD_FILE_BUF_SIZE - 1u ) );
		return false;
	}

	const int read_bytes = FS_Read( s_hud_file_buf, static_cast<std::size_t>( len ), f );
	FS_FCloseFile( f );
	if( read_bytes <= 0 )
		return false;

	s_hud_file_buf[read_bytes] = '\0';
	if( out_len )
		*out_len = static_cast<std::size_t>( read_bytes );
	return true;
}

static void CG_HudLoadLegacyFallback( bool is_spec, const char *touch_default )
{
	const char *base_legacy = touch_default ? touch_default : "huds/legacy/default.hud";
	CG_LoadLegacyStatusBarFile( base_legacy );

	if( is_spec )
	{
		if( FS_FOpenFile( "huds/legacy/spec.hud", nullptr, FS_READ ) > 0 )
		{
			CG_LoadLegacyStatusBarFile( "huds/legacy/spec.hud" );
		}
		else
		{
			std::size_t spec_len = 0;
			if( CG_HudReadFileIntoStaticBuffer( "huds/spec.hud", &spec_len ) &&
				!HudIsNativeFormat( s_hud_file_buf, spec_len ) )
			{
				CG_LoadLegacyStatusBarFile( "huds/spec.hud" );
			}
		}
	}

	s_native_active = false;
}

static void CG_HudLoadLegacyWithBaseline( const char *path, const char *baseline_path )
{
	if( baseline_path && baseline_path[0] && Q_stricmp( path, baseline_path ) != 0 )
		CG_LoadLegacyStatusBarFile( baseline_path );
	CG_LoadLegacyStatusBarFile( path );
	s_native_active = false;
}

void CG_HudReloadActive( void )
{
	CG_HudInvalidateChatBgCache();
	HudInvalidateShaderCache();

	const bool is_spec = ISREALSPECTATOR();
	cvar_t *hud = is_spec ? cg_specHUD : cg_clientHUD;
	const bool has_touch = ( trap_IN_SupportedDevices() & IN_DEVICE_TOUCHSCREEN ) != 0;
	const char *default_hud = has_touch ? "default_touch" : "default";
	const char *legacy_baseline = has_touch ? "huds/default_touch.hud" : "huds/legacy/default.hud";
	const bool force_legacy = ( cg_hudLegacy && cg_hudLegacy->integer != 0 );

	if( !hud )
		return;

	char selected_name[MAX_QPATH];
	if( hud->string[0] )
	{
		Q_strncpyz( selected_name, hud->string, sizeof( selected_name ) );
	}
	else
	{
		Q_strncpyz( selected_name, default_hud, sizeof( selected_name ) );
		trap_Cvar_Set( hud->name, default_hud );
	}
	hud->modified = false;
	if( cg_hudLegacy )
		cg_hudLegacy->modified = false;

	char path[MAX_QPATH];
	CG_HudNormalizePath( selected_name, path, sizeof( path ) );

	std::size_t file_len = 0;
	if( !CG_HudReadFileIntoStaticBuffer( path, &file_len ) )
	{
		CG_Printf( "HUD: Could not open '%s', falling back to default\n", path );
		if( force_legacy )
		{
			CG_HudLoadLegacyFallback( is_spec, has_touch ? "huds/default_touch.hud" : nullptr );
			return;
		}
		if( Q_stricmp( path, "huds/default.hud" ) != 0 &&
			CG_HudReadFileIntoStaticBuffer( "huds/default.hud", &file_len ) )
		{
			Q_strncpyz( path, "huds/default.hud", sizeof( path ) );
		}
		else
		{
			CG_HudLoadLegacyFallback( is_spec, has_touch ? "huds/default_touch.hud" : nullptr );
			return;
		}
	}

	const bool is_native = HudIsNativeFormat( s_hud_file_buf, file_len );

	if( force_legacy )
	{
		if( is_native )
		{
			const char *rel = !Q_strnicmp( path, "huds/", 5 ) ? ( path + 5 ) : path;
			if( rel[0] != '\0' && Q_strnicmp( rel, "legacy/", 7 ) != 0 )
			{
				char archived_legacy[MAX_QPATH];
				Q_snprintfz( archived_legacy, sizeof( archived_legacy ), "huds/legacy/%s", rel );
				std::size_t archived_len = 0;
				if( CG_HudReadFileIntoStaticBuffer( archived_legacy, &archived_len ) &&
					!HudIsNativeFormat( s_hud_file_buf, archived_len ) )
				{
					if( cg_debugHUD && cg_debugHUD->integer )
						CG_Printf( "HUD: cg_hudLegacy enabled; loading archived legacy HUD '%s'\n", archived_legacy );
					CG_HudLoadLegacyWithBaseline( archived_legacy, legacy_baseline );
					return;
				}
			}

			CG_Printf( "HUD: cg_hudLegacy is enabled, but '%s' uses native syntax; falling back to legacy HUD\n", path );
			CG_HudLoadLegacyFallback( is_spec, has_touch ? "huds/default_touch.hud" : nullptr );
		}
		else
		{
			if( cg_debugHUD && cg_debugHUD->integer )
				CG_Printf( "HUD: Loading legacy HUD '%s'\n", path );
			CG_HudLoadLegacyWithBaseline( path, legacy_baseline );
		}
		return;
	}

	if( is_native )
	{
		if( cg_debugHUD && cg_debugHUD->integer )
			CG_Printf( "HUD: Loading native HUD '%s'\n", path );

		if( HudParseProfile( s_hud_file_buf, file_len, &s_hud_profile, CG_HudHost_Log, nullptr ) )
		{
			HudInvalidateFontCache( &s_hud_profile );
			s_native_active = true;
		}
		else
		{
			CG_Printf( "HUD: Failed to parse native HUD '%s'; falling back to legacy HUD\n", path );
			CG_HudLoadLegacyFallback( is_spec, has_touch ? "huds/default_touch.hud" : nullptr );
		}
	}
	else
	{
		if( cg_debugHUD && cg_debugHUD->integer )
			CG_Printf( "HUD: Loading legacy HUD '%s'\n", path );
		CG_HudLoadLegacyWithBaseline( path, legacy_baseline );
	}
}

void CG_HudCheckChanges( void )
{
	if( cg.specStateChanged )
	{
		if( cg_specHUD )
			cg_specHUD->modified = true;
		if( cg_clientHUD )
			cg_clientHUD->modified = true;
		cg.specStateChanged = false;
	}

	cvar_t *hud = ISREALSPECTATOR() ? cg_specHUD : cg_clientHUD;
	if( ( hud && hud->modified ) || ( cg_hudLegacy && cg_hudLegacy->modified ) )
	{
		CG_HudReloadActive();
	}
}

bool CG_HudIsNativeActive( void )
{
	return s_native_active;
}

//=============================================================================
// Telemetry & Viewport Population
//=============================================================================

static float CG_HudParseScale( void )
{
	float scale = s_hud_profile.scale;
	if( !std::isfinite( scale ) || scale <= 0.0f )
		scale = 1.0f;

	if( cg_hudScale )
	{
		float cvar_scale = cg_hudScale->value;
		if( std::isfinite( cvar_scale ) && cvar_scale > 0.0f )
		{
			if( cvar_scale > 4.0f )
				cvar_scale = 4.0f;
			scale *= cvar_scale;
		}
	}
	return scale;
}

static float CG_HudParseSafeAspect( float profile_default )
{
	const float fallback = ( std::isfinite( profile_default ) && profile_default >= 0.0f )
		? profile_default
		: ( 16.0f / 9.0f );

	if( !cg_hudSafeAspect || !cg_hudSafeAspect->string || !cg_hudSafeAspect->string[0] )
		return fallback;

	const char *str = cg_hudSafeAspect->string;
	while( *str == ' ' || *str == '\t' )
		++str;
	if( !*str )
		return fallback;

	const char *colon = std::strchr( str, ':' );
	if( colon )
	{
		char *end_w = nullptr;
		char *end_h = nullptr;
		const float w = std::strtof( str, &end_w );
		const float h = std::strtof( colon + 1, &end_h );
		if( end_w != str && end_h != ( colon + 1 ) &&
			std::isfinite( w ) && std::isfinite( h ) && w > 0.0f && h > 0.0f )
		{
			return w / h;
		}
		return fallback;
	}

	char *end_v = nullptr;
	const float val = std::strtof( str, &end_v );
	if( end_v != str && std::isfinite( val ) && val >= 0.0f )
		return val;

	return fallback;
}

static int CG_HudComputeFPS( void )
{
	static const int FPSSAMPLESCOUNT = 32;
	static const int FPSSAMPLESMASK = FPSSAMPLESCOUNT - 1;
	static int fps = 0;
	static double oldtime = 0.0;
	static int oldframecount = 0;
	static float frameTimes[FPSSAMPLESCOUNT];

	if( cg_showFPS && cg_showFPS->integer == 1 )
	{
		int avg = RF_GetAverageFramerate();
		if( avg < 1 )
			avg = 1;
		return avg;
	}

	frameTimes[cg.frameCount & FPSSAMPLESMASK] = cg.realFrameTime;

	if( cg_showFPS && cg_showFPS->integer == 2 )
	{
		float avg_time = 0.0f;
		for( int i = 0; i < FPSSAMPLESCOUNT; ++i )
			avg_time += frameTimes[( cg.frameCount - i ) & FPSSAMPLESMASK];
		avg_time /= static_cast<float>( FPSSAMPLESCOUNT );
		fps = avg_time > 0.0f ? static_cast<int>( 1.0f / avg_time + 0.5f ) : 0;
	}
	else
	{
		const double t = cg.realTime * 0.001;
		if( ( t - oldtime ) >= 0.25 )
		{
			fps = static_cast<int>( ( cg.frameCount - oldframecount ) / ( t - oldtime ) + 0.5 );
			oldframecount = cg.frameCount;
			oldtime = t;
		}
	}

	return fps;
}

static void CG_HudUpdateCrosshairTelemetry( hud_telemetry_t *telem )
{
	static vec4_t s_ch_color = { 1.0f, 1.0f, 1.0f, 1.0f };
	static vec4_t s_ch_color_strong = { 1.0f, 1.0f, 1.0f, 1.0f };

	if( cg_crosshair )
	{
		if( cg_crosshair->modified )
		{
			if( cg_crosshair->integer > 26 || cg_crosshair->integer < 0 )
				trap_Cvar_Set( cg_crosshair->name, "0" );
			cg_crosshair->modified = false;
		}
		telem->crosshair_index = cg_crosshair->integer;
	}

	if( cg_crosshair_size )
	{
		if( cg_crosshair_size->modified )
		{
			if( cg_crosshair_size->integer < 0 )
				trap_Cvar_Set( cg_crosshair_size->name, "0" );
			else if( cg_crosshair_size->integer > 64 )
				trap_Cvar_Set( cg_crosshair_size->name, "64" );
			cg_crosshair_size->modified = false;
		}
		telem->crosshair_size = cg_crosshair_size->integer;
	}

	if( cg_crosshair_color && cg_crosshair_damage_color )
	{
		if( cg_crosshair_color->modified || cg_crosshair_damage_color->modified )
		{
			int rgbcolor = -1;
			if( cg_crosshair_damage_color->modified )
			{
				if( scr_damagetime_off <= 0.0f )
					scr_damagetime_off = 0.3f;
				rgbcolor = COM_ReadColorRGBString( cg_crosshair_damage_color->string );
			}
			else
			{
				rgbcolor = COM_ReadColorRGBString( cg_crosshair_color->string );
			}

			if( rgbcolor != -1 )
			{
				Vector4Set( s_ch_color,
					COLOR_R( rgbcolor ) * ( 1.0f / 255.0f ),
					COLOR_G( rgbcolor ) * ( 1.0f / 255.0f ),
					COLOR_B( rgbcolor ) * ( 1.0f / 255.0f ), 1.0f );
			}
			else
			{
				Vector4Set( s_ch_color, 1.0f, 1.0f, 1.0f, 1.0f );
			}
			cg_crosshair_color->modified = false;
		}
	}
	Vector4Copy( s_ch_color, telem->crosshair_color );

	if( cg_crosshair_strong )
	{
		if( cg_crosshair_strong->modified )
		{
			if( cg_crosshair_strong->integer > 26 || cg_crosshair_strong->integer < 0 )
				trap_Cvar_Set( cg_crosshair_strong->name, "0" );
			cg_crosshair_strong->modified = false;
		}
		telem->crosshair_strong_index = cg_crosshair_strong->integer;
	}

	if( cg_crosshair_strong_size )
	{
		if( cg_crosshair_strong_size->modified )
		{
			if( cg_crosshair_strong_size->integer < 0 )
				trap_Cvar_Set( cg_crosshair_strong_size->name, "0" );
			else if( cg_crosshair_strong_size->integer > 64 )
				trap_Cvar_Set( cg_crosshair_strong_size->name, "64" );
			cg_crosshair_strong_size->modified = false;
		}
		telem->crosshair_strong_size = cg_crosshair_strong_size->integer;
	}

	if( cg_crosshair_strong_color && cg_crosshair_damage_color )
	{
		if( cg_crosshair_strong_color->modified || cg_crosshair_damage_color->modified )
		{
			int rgbcolor = -1;
			if( cg_crosshair_damage_color->modified )
				rgbcolor = COM_ReadColorRGBString( cg_crosshair_damage_color->string );
			else
				rgbcolor = COM_ReadColorRGBString( cg_crosshair_strong_color->string );

			if( rgbcolor != -1 )
			{
				Vector4Set( s_ch_color_strong,
					COLOR_R( rgbcolor ) * ( 1.0f / 255.0f ),
					COLOR_G( rgbcolor ) * ( 1.0f / 255.0f ),
					COLOR_B( rgbcolor ) * ( 1.0f / 255.0f ), 1.0f );
			}
			else
			{
				Vector4Set( s_ch_color_strong, 1.0f, 1.0f, 1.0f, 1.0f );
			}
			cg_crosshair_strong_color->modified = false;
		}
	}
	Vector4Copy( s_ch_color_strong, telem->crosshair_strong_color );

	if( cg_crosshair_font )
		Q_strncpyz( telem->crosshair_font, cg_crosshair_font->string, sizeof( telem->crosshair_font ) );
}

static const char *CG_HudObituaryIconPath( int mod )
{
	cgs_media_handle_t *handle = nullptr;

	switch( mod )
	{
	case MOD_GUNBLADE_W:
		handle = cgs.media.shaderWeaponIcon[WEAP_GUNBLADE - 1];
		break;
	case MOD_GUNBLADE_S:
		handle = cgs.media.shaderGunbladeBlastIcon;
		break;
	case MOD_MACHINEGUN_W:
	case MOD_MACHINEGUN_S:
		handle = cgs.media.shaderWeaponIcon[WEAP_MACHINEGUN - 1];
		break;
	case MOD_RIOTGUN_W:
	case MOD_RIOTGUN_S:
		handle = cgs.media.shaderWeaponIcon[WEAP_RIOTGUN - 1];
		break;
	case MOD_GRENADE_W:
	case MOD_GRENADE_S:
	case MOD_GRENADE_SPLASH_W:
	case MOD_GRENADE_SPLASH_S:
		handle = cgs.media.shaderWeaponIcon[WEAP_GRENADELAUNCHER - 1];
		break;
	case MOD_ROCKET_W:
	case MOD_ROCKET_S:
	case MOD_ROCKET_SPLASH_W:
	case MOD_ROCKET_SPLASH_S:
		handle = cgs.media.shaderWeaponIcon[WEAP_ROCKETLAUNCHER - 1];
		break;
	case MOD_PLASMA_W:
	case MOD_PLASMA_S:
	case MOD_PLASMA_SPLASH_W:
	case MOD_PLASMA_SPLASH_S:
		handle = cgs.media.shaderWeaponIcon[WEAP_PLASMAGUN - 1];
		break;
	case MOD_ELECTROBOLT_W:
	case MOD_ELECTROBOLT_S:
		handle = cgs.media.shaderWeaponIcon[WEAP_ELECTROBOLT - 1];
		break;
	case MOD_INSTAGUN_W:
	case MOD_INSTAGUN_S:
		handle = cgs.media.shaderWeaponIcon[WEAP_INSTAGUN - 1];
		break;
	case MOD_LASERGUN_W:
	case MOD_LASERGUN_S:
		handle = cgs.media.shaderWeaponIcon[WEAP_LASERGUN - 1];
		break;
	default:
		handle = cgs.media.shaderWeaponIcon[WEAP_GUNBLADE - 1];
		break;
	}

	return ( handle && handle->name ) ? handle->name : "";
}

static void CG_HudPopulateTelemetry( hud_telemetry_t *telem )
{
	HudTelemetryInit( telem );

	player_state_t *ps = &cg.predictedPlayerState;

	// Timing
	telem->time_ms = cg.time;
	telem->real_time_ms = cg.realTime;
	telem->next_respawn = ps->stats[STAT_NEXT_RESPAWN];

	unsigned int clocktime = 0;
	if( GS_RaceGametype() )
	{
		if( ps->stats[STAT_TIME_SELF] != STAT_NOTSET )
			clocktime = static_cast<unsigned int>( ps->stats[STAT_TIME_SELF] * 100 );
	}
	else if( GS_MatchClockOverride() )
	{
		clocktime = static_cast<unsigned int>( GS_MatchClockOverride() );
	}
	else
	{
		const unsigned int curtime = ( GS_MatchWaiting() || GS_MatchPaused() ) ? cg.frame.serverTime : cg.time;
		unsigned int duration = GS_MatchDuration();
		const unsigned int startTime = GS_MatchStartTime();

		if( duration && ( !cg_showTimer || cg_showTimer->integer != 3 ) )
		{
			if( duration + startTime < curtime )
				duration = curtime - startTime;
			clocktime = startTime + duration - curtime;
		}
		else
		{
			clocktime = ( curtime >= startTime ) ? ( curtime - startTime ) : 0;
		}
	}
	telem->clock_ms = static_cast<int>( clocktime );

	// Viewer & match flags
	telem->match_state = cgs.demoTutorial ? HUD_MATCH_NONE : GS_MatchState();

	const bool chasing = ( ps->POVnum != cgs.playerNum + 1 );
	const bool real_spec = ( cg.frame.playerState.stats[STAT_REALTEAM] == TEAM_SPECTATOR ) ||
		( ps->stats[STAT_TEAM] == TEAM_SPECTATOR );

	telem->is_chasing = chasing;
	telem->is_spectating = !chasing && real_spec;
	telem->is_playing = !chasing && !real_spec;

	telem->team_based = GS_TeamBasedGametype();
	telem->individual_gametype = GS_InvidualGameType();
	telem->race = GS_RaceGametype();
	telem->instagib = GS_Instagib();
	telem->tutorial = GS_TutorialGametype();
	telem->warmup = ( telem->match_state == HUD_MATCH_WARMUP );
	telem->postmatch = ( telem->match_state >= HUD_MATCH_POSTMATCH );
	telem->scoreboard_shown = CG_IsScoreboardShown();
	telem->demo_playing = cgs.demoPlaying;
	telem->overtime = GS_MatchExtended();
	telem->paused = GS_MatchPaused();

	// Player stats
	telem->health = ps->stats[STAT_HEALTH];
	telem->armor = ps->stats[STAT_ARMOR];
	telem->armor_item = GS_Armor_TagForCount( static_cast<float>( telem->armor ) );
	telem->score = ps->stats[STAT_SCORE];
	telem->team = ps->stats[STAT_TEAM];
	telem->real_team = ps->stats[STAT_REALTEAM];
	telem->score_alpha = ps->stats[STAT_TEAM_ALPHA_SCORE];
	telem->score_beta = ps->stats[STAT_TEAM_BETA_SCORE];
	CG_TeamColor( telem->team, telem->team_color );
	CG_TeamColor( TEAM_ALPHA, telem->team_alpha_color );
	CG_TeamColor( TEAM_BETA, telem->team_beta_color );
	Q_strncpyz( telem->team_alpha_name,
		COM_RemoveColorTokensExt( cgs.configStrings[CS_TEAM_ALPHA_NAME], true ),
		sizeof( telem->team_alpha_name ) );
	Q_strncpyz( telem->team_beta_name,
		COM_RemoveColorTokensExt( cgs.configStrings[CS_TEAM_BETA_NAME], true ),
		sizeof( telem->team_beta_name ) );

	// Active weapon & ammo
	int weapon = ps->stats[STAT_WEAPON];
	if( weapon < WEAP_NONE || weapon >= WEAP_TOTAL )
		weapon = WEAP_NONE;

	telem->weapon = weapon;
	telem->pending_weapon = ps->stats[STAT_PENDING_WEAPON];
	if( cg.view.playerPrediction && cg.predictedWeaponSwitch &&
		cg.predictedWeaponSwitch != ps->stats[STAT_PENDING_WEAPON] )
	{
		telem->selected_weapon = cg.predictedWeaponSwitch;
	}
	else
	{
		telem->selected_weapon = ps->stats[STAT_PENDING_WEAPON];
	}
	telem->weapon_state = static_cast<std::uint8_t>( ps->weaponState );
	telem->weapon_time = ps->stats[STAT_WEAPON_TIME];

	gs_weapon_definition_t *weapondef = GS_GetWeaponDef( weapon );
	firedef_t *firedef = GS_FiredefForPlayerState( ps, weapon );
	if( weapondef )
	{
		telem->ammo = ps->inventory[weapondef->firedef.ammo_id];
		telem->weak_ammo = ps->inventory[weapondef->firedef_weak.ammo_id];
		telem->ammo_low = weapondef->firedef.ammo_low;
	}
	telem->ammo_max = firedef ? firedef->ammo_max : 0;

	telem->gunblade_blast_ready = ( ps->inventory[AMMO_GUNBLADE] != 0 ) &&
		( weapon != WEAP_GUNBLADE ||
		  ( ps->weaponState != WEAPON_STATE_REFIRESTRONG && ps->weaponState != WEAPON_STATE_REFIRE ) );

	telem->instagun_charge = -1;
	if( weapon == WEAP_INSTAGUN && ps->weaponState == WEAPON_STATE_REFIRESTRONG )
	{
		const int chargeTime = GS_GetWeaponDef( WEAP_INSTAGUN )->firedef.reload_time;
		const int chargeTimeStep = chargeTime / 3;
		if( chargeTimeStep > 0 )
		{
			int charge = ( chargeTime - ps->stats[STAT_WEAPON_TIME] ) / chargeTimeStep;
			if( charge < 0 ) charge = 0;
			if( charge > 2 ) charge = 2;
			telem->instagun_charge = charge;
		}
	}

	for( int w = WEAP_GUNBLADE; w < WEAP_TOTAL && w < HUD_NUM_WEAPONS; ++w )
	{
		gs_weapon_definition_t *wdef = GS_GetWeaponDef( w );
		telem->weapons[w].owned = ( ps->inventory[w] != 0 );
		if( wdef )
		{
			telem->weapons[w].ammo_strong = ps->inventory[wdef->firedef.ammo_id];
			telem->weapons[w].ammo_weak = ps->inventory[wdef->firedef_weak.ammo_id];
			telem->weapons[w].ammo_low = wdef->firedef.ammo_low;
			telem->weapons[w].ammo_max = wdef->firedef.ammo_max;
		}
	}

	telem->last_cross_weapons = cg.lastCrossWeapons;
	telem->weapon_cross_alpha = CG_GetHudWeaponCrossAlpha();

	// Powerups
	telem->powerup_quad = ps->inventory[POWERUP_QUAD];
	telem->powerup_shell = ps->inventory[POWERUP_SHELL];
	telem->powerup_regen = ps->inventory[POWERUP_REGEN];

	// Pickup
	telem->pickup_item = ps->stats[STAT_PICKUP_ITEM];
	if( telem->pickup_item > 0 )
	{
		gsitem_t *item = GS_FindItemByTag( telem->pickup_item );
		if( item )
		{
			if( item->name )
				Q_strncpyz( telem->pickup_name, CG_TranslateString( item->name ), sizeof( telem->pickup_name ) );
			if( item->icon )
				Q_strncpyz( telem->pickup_icon, item->icon, sizeof( telem->pickup_icon ) );
		}
	}

	// Status overlays
	telem->stunned = ps->pmove.stats[PM_STAT_STUN];
	for( int i = 0; i < 4; ++i )
	{
		float frac = 0.0f;
		if( cg.damageBlends[i] > cg.time && !cg.view.thirdperson )
		{
			frac = static_cast<float>( cg.damageBlends[i] - cg.time ) / 300.0f;
			if( frac < 0.0f ) frac = 0.0f;
			if( frac > 1.0f ) frac = 1.0f;
		}
		telem->damage_dir[i] = frac;
	}

	// Crosshair
	CG_HudUpdateCrosshairTelemetry( telem );
	telem->crosshair_is_strong = ( firedef && firedef->fire_mode == FIRE_MODE_STRONG );

	// Legacy CVar visibility/behavior toggles
	telem->show_hud = cg_showHUD ? cg_showHUD->integer : 1;
	telem->show_fps = cg_showFPS ? cg_showFPS->integer : 0;
	telem->show_speed = cg_showSpeed ? cg_showSpeed->integer : 1;
	telem->show_obituaries = cg_showObituaries ? cg_showObituaries->integer : 0;
	telem->show_awards = cg_showAwards ? cg_showAwards->integer : 1;
	telem->show_pickup = cg_showPickup ? cg_showPickup->integer : 1;
	telem->show_pointed_player = cg_showPointedPlayer ? cg_showPointedPlayer->integer : 1;
	telem->show_pressed_keys = cg_showPressedKeys ? cg_showPressedKeys->integer : 0;
	telem->show_team_locations = cg_showTeamLocations ? cg_showTeamLocations->integer : 1;
	telem->show_timer = cg_showTimer ? cg_showTimer->integer : 1;
	telem->show_item_timers = cg_showitemtimers
		? ( cgs.tv ? ( cg_showitemtimers->integer & 2 ) : ( cg_showitemtimers->integer & 1 ) )
		: 0;
	telem->show_minimap = cg_showminimap ? cg_showminimap->integer : 0;
	telem->show_weapon_bar = cg_weaponlist ? cg_weaponlist->integer : 1;
	telem->show_help = cg_showhelp ? cg_showhelp->integer : 1;
	telem->show_zoom_effect = cg_showZoomEffect ? cg_showZoomEffect->integer : 1;
	if( !s_con_messageMode )
		s_con_messageMode = trap_Cvar_Get( "con_messageMode", "0", 0 );
	if( !s_cl_download_name )
		s_cl_download_name = trap_Cvar_Get( "cl_download_name", "", 0 );
	if( !s_cl_download_percent )
		s_cl_download_percent = trap_Cvar_Get( "cl_download_percent", "0", 0 );
	if( !s_cl_enablevoice )
		s_cl_enablevoice = trap_Cvar_Get( "cl_enablevoice", "0", 0 );

	telem->show_strafe = cg_strafeHUD ? cg_strafeHUD->integer : 0;
	telem->chat_mode = s_con_messageMode ? s_con_messageMode->integer : 0;

	// Info / utility widget fields (POD)
	telem->fps = CG_HudComputeFPS();
	const float vx = ps->pmove.velocity[0];
	const float vy = ps->pmove.velocity[1];
	telem->speed = static_cast<int>( std::sqrt( vx * vx + vy * vy ) );
	telem->speed_vertical = static_cast<int>( ps->pmove.velocity[2] );
	telem->drowning = ps->stats[DROWNING_STATE];
	telem->zoomed = ( !cg.view.thirdperson && ( ps->pmove.stats[PM_STAT_ZOOMTIME] != 0 ) );

	if( !cgs.demoPlaying )
	{
		int incomingAcknowledged = 0;
		int outgoingSequence = 0;
		trap_NET_GetCurrentState( &incomingAcknowledged, &outgoingSequence, nullptr );
		telem->net_lagging = ( outgoingSequence - incomingAcknowledged >= CMD_BACKUP - 1 );
	}

	telem->pressed_keys = static_cast<std::uint8_t>( ps->plrkeys );

	const char *dl_name = ( s_cl_download_name && s_cl_download_name->string ) ? s_cl_download_name->string : "";
	telem->download_active = ( dl_name[0] != '\0' );
	telem->download_percent = s_cl_download_percent ? s_cl_download_percent->value : 0.0f;
	if( dl_name[0] != '\0' )
		Q_strncpyz( telem->download_name, dl_name, sizeof( telem->download_name ) );

	if( telem->is_chasing && ps->POVnum > 0 && static_cast<int>( ps->POVnum ) <= gs.maxclients )
		Q_strncpyz( telem->chasing_name, cgs.clientInfo[ps->POVnum - 1].name, sizeof( telem->chasing_name ) );

	telem->race_time_self = ps->stats[STAT_TIME_SELF];
	telem->race_time_best = ps->stats[STAT_TIME_BEST];
	telem->race_time_record = ps->stats[STAT_TIME_RECORD];
	telem->race_time_alpha = ps->stats[STAT_TIME_ALPHA];
	telem->race_time_beta = ps->stats[STAT_TIME_BETA];

	// Additional CVar / input / layout flags for Milestone 3a
	telem->show_teammates = cg_showTeamMates ? cg_showTeamMates->integer : 1;
	telem->show_damage_numbers = cg_damageNumbers ? cg_damageNumbers->integer : 1;
	const char *enable_voice_str = ( s_cl_enablevoice && s_cl_enablevoice->string ) ? s_cl_enablevoice->string : "";
	telem->enable_voice = ( enable_voice_str[0] == '1' );
	telem->demo_tutorial = cgs.demoTutorial;
	const int in_devs = static_cast<int>( trap_IN_SupportedDevices() );
	telem->has_keyboard = ( in_devs & IN_DEVICE_KEYBOARD ) != 0;
	telem->has_softkeyboard = ( in_devs & IN_DEVICE_SOFTKEYBOARD ) != 0;
	telem->layouts_flags = static_cast<std::uint32_t>( ps->stats[STAT_LAYOUTS] );

	// Item timers
	telem->num_item_timers = 0;
	for( int i = 0; i < HUD_MAX_ITEM_TIMERS; ++i )
	{
		centity_t *cent = CG_GetItemTimerEnt( i );
		if( !cent )
			break;
		if( !cent->item )
			continue;

		hud_item_timer_t &dst = telem->item_timers[telem->num_item_timers++];
		dst.item_tag = cent->item->tag;
		dst.count_sec = cent->ent.frame;
		dst.team = max( static_cast<int>( cent->current.modelindex ) - 1, 0 );
		if( cent->item->shortname && cent->item->shortname[0] )
			Q_strncpyz( dst.name, cent->item->shortname, sizeof( dst.name ) );
		else if( cent->item->name && cent->item->name[0] )
			Q_strncpyz( dst.name, cent->item->name, sizeof( dst.name ) );
		if( cent->item->icon && cent->item->icon[0] )
			Q_strncpyz( dst.icon, cent->item->icon, sizeof( dst.icon ) );

		const unsigned int loc_idx = cent->current.modelindex2;
		if( loc_idx > 0 && loc_idx < MAX_LOCATIONS && cgs.configStrings[CS_LOCATIONS + loc_idx][0] != '\0' )
			Q_strncpyz( dst.location, CG_TranslateString( cgs.configStrings[CS_LOCATIONS + loc_idx] ), sizeof( dst.location ) );
	}

	// Obituaries (oldest-to-newest within 5000ms, color-stripped)
	cg_hud_obituary_entry_t obit_entries[HUD_MAX_OBITUARIES];
	const int num_obits = CG_GetHudObituaries( obit_entries, HUD_MAX_OBITUARIES );
	telem->num_obituaries = num_obits;
	for( int i = 0; i < num_obits; ++i )
	{
		const cg_hud_obituary_entry_t &src = obit_entries[i];
		hud_obituary_t &dst = telem->obituaries[i];
		dst.type = static_cast<std::uint8_t>( src.type );
		dst.age_ms = src.age_ms;
		Q_strncpyz( dst.attacker, src.attacker, sizeof( dst.attacker ) );
		dst.attacker_team = src.attacker_team;
		Q_strncpyz( dst.victim, src.victim, sizeof( dst.victim ) );
		dst.victim_team = src.victim_team;
		dst.mod = src.mod;
		const char *icon_path = CG_HudObituaryIconPath( src.mod );
		if( icon_path && icon_path[0] )
			Q_strncpyz( dst.icon, icon_path, sizeof( dst.icon ) );
	}

	// Active voices (descending by lastSpeakTime into fixed stack array, zero heap allocs)
	int voice_speak_times[HUD_MAX_VOICES];
	telem->num_voices = 0;
	for( int i = 0; i < gs.maxclients; ++i )
	{
		if( !cgs.clientInfo[i].name[0] )
			continue;
		centity_t *cent = &cg_entities[i + 1];
		if( cent->lastSpeakTime < 0 || static_cast<unsigned int>( cent->lastSpeakTime ) + 100u < cg.time )
		{
			cent->speaking = false;
			continue;
		}
		if( !cent->speaking )
			continue;

		int pos = telem->num_voices;
		while( pos > 0 && cent->lastSpeakTime > voice_speak_times[pos - 1] )
			--pos;
		if( pos >= HUD_MAX_VOICES )
			continue;

		const int new_count = ( telem->num_voices < HUD_MAX_VOICES ) ? ( telem->num_voices + 1 ) : HUD_MAX_VOICES;
		for( int shift = new_count - 1; shift > pos; --shift )
		{
			voice_speak_times[shift] = voice_speak_times[shift - 1];
			telem->voices[shift] = telem->voices[shift - 1];
		}
		telem->num_voices = new_count;
		voice_speak_times[pos] = cent->lastSpeakTime;

		hud_voice_t &v = telem->voices[pos];
		std::memset( &v, 0, sizeof( v ) );
		Q_strncpyz( v.name, cgs.clientInfo[i].name, sizeof( v.name ) );
		v.clan[0] = '\0';
		v.team = cent->current.team;
		v.status = 0;
		v.avatar_shader = cgs.clientInfo[i].avatar;
	}

	// Awards (oldest-to-newest among active entries <= MAX_AWARD_DISPLAYTIME)
	telem->num_awards = 0;
	if( cg.award_head > 0 )
	{
		int count = 0;
		for( count = 0; count < MAX_AWARD_LINES; ++count )
		{
			const int current = ( cg.award_head - 1 ) - count;
			if( current < 0 )
				break;
			const int slot = current % MAX_AWARD_LINES;
			if( cg.award_times[slot] + MAX_AWARD_DISPLAYTIME < cg.time )
				break;
			if( !cg.award_lines[slot][0] )
				break;
		}

		for( int i = count; i > 0 && telem->num_awards < HUD_MAX_AWARDS; --i )
		{
			const int slot = ( cg.award_head - i ) % MAX_AWARD_LINES;
			hud_award_t &dst = telem->awards[telem->num_awards++];
			Q_strncpyz( dst.text, cg.award_lines[slot], sizeof( dst.text ) );
			dst.age_ms = ( cg.time >= cg.award_times[slot] )
				? static_cast<int>( cg.time - cg.award_times[slot] )
				: 0;
			dst.alpha = 1.0f;
		}
	}

	// Pointed player
	int pointed_ent = 0;
	int pointed_hp = 0;
	int pointed_ap = 0;
	float pointed_fade = 0.0f;
	if( CG_GetPointedPlayerInfo( &pointed_ent, &pointed_hp, &pointed_ap, &pointed_fade ) &&
		pointed_ent > 0 && pointed_ent <= gs.maxclients )
	{
		const centity_t &pcent = cg_entities[pointed_ent];
		telem->pointed_active = true;
		Q_strncpyz( telem->pointed_name, cgs.clientInfo[pointed_ent - 1].name, sizeof( telem->pointed_name ) );
		telem->pointed_team = pcent.current.team;
		telem->pointed_is_teammate = ( GS_TeamBasedGametype() && pcent.current.team == ps->stats[STAT_TEAM] );
		telem->pointed_health = telem->pointed_is_teammate ? pointed_hp : 0;
		telem->pointed_armor = telem->pointed_is_teammate ? pointed_ap : 0;
		telem->pointed_alpha = pointed_fade;
		telem->pointed_distance = static_cast<int>( Distance( cg.view.origin, pcent.ent.origin ) );
		telem->pointed_weapon = ( pcent.current.weapon >= WEAP_NONE && pcent.current.weapon < WEAP_TOTAL )
			? pcent.current.weapon
			: 0;
	}

	// Team info / locations
	telem->num_team_info = 0;
	if( cg.teaminfo && cg.teaminfo[0] != '\0' )
	{
		const char *ptr = cg.teaminfo;
		while( ptr && telem->num_team_info < HUD_MAX_TEAM_INFO )
		{
			const char *tok = COM_Parse( &ptr );
			if( !tok[0] )
				break;
			const int teammate = std::atoi( tok );
			if( teammate < 0 || teammate >= gs.maxclients )
				break;

			const char *loc = COM_Parse( &ptr );
			if( !loc[0] )
				break;
			int locationTag = std::atoi( loc );
			if( locationTag < 0 || locationTag >= MAX_LOCATIONS )
				locationTag = 0;

			const char *hp = COM_Parse( &ptr );
			if( !hp[0] )
				break;
			int health = std::atoi( hp );
			if( health < 0 )
				health = 0;

			const char *ap = COM_Parse( &ptr );
			if( !ap[0] )
				break;
			int armor = std::atoi( ap );
			if( armor < 0 )
				armor = 0;

			if( ISVIEWERENTITY( teammate + 1 ) )
				continue;

			hud_team_member_info_t &dst = telem->team_info[telem->num_team_info++];
			Q_strncpyz( dst.name, cgs.clientInfo[teammate].name, sizeof( dst.name ) );
			Q_strncpyz( dst.location, CG_TranslateString( cgs.configStrings[CS_LOCATIONS + locationTag] ), sizeof( dst.location ) );
			dst.health = health;
			dst.armor = armor;

			const centity_t *tcent = &cg_entities[teammate + 1];
			dst.weapon = ( tcent->serverFrame == cg.frame.serverFrame &&
			               tcent->current.weapon >= WEAP_NONE &&
			               tcent->current.weapon < WEAP_TOTAL )
				? tcent->current.weapon
				: 0;
			dst.active = true;

			if( tcent->localEffects[LOCALEFFECT_VSAY_HEADICON_TIMEOUT] > cg.time )
			{
				const int icon = static_cast<int>( tcent->localEffects[LOCALEFFECT_VSAY_HEADICON] );
				if( 0 < icon && icon < VSAY_TOTAL &&
					cgs.media.shaderVSayIcon[icon] && cgs.media.shaderVSayIcon[icon]->name )
				{
					Q_strncpyz( dst.vsay_icon, cgs.media.shaderVSayIcon[icon]->name, sizeof( dst.vsay_icon ) );
				}
			}
		}
	}

	// Team status (STAT_PROGRESS_*, STAT_IMAGE_*, STAT_MESSAGE_*)
	telem->progress_self = ps->stats[STAT_PROGRESS_SELF];
	telem->progress_other = ps->stats[STAT_PROGRESS_OTHER];
	telem->progress_alpha = ps->stats[STAT_PROGRESS_ALPHA];
	telem->progress_beta = ps->stats[STAT_PROGRESS_BETA];

	auto copyImageConfigString = []( int stat_idx, char *dst, std::size_t dst_cap ) {
		if( stat_idx > 0 && stat_idx < MAX_IMAGES && ( CS_IMAGES + stat_idx ) < MAX_CONFIGSTRINGS )
			Q_strncpyz( dst, cgs.configStrings[CS_IMAGES + stat_idx], dst_cap );
	};
	copyImageConfigString( ps->stats[STAT_IMAGE_SELF], telem->image_self, sizeof( telem->image_self ) );
	copyImageConfigString( ps->stats[STAT_IMAGE_OTHER], telem->image_other, sizeof( telem->image_other ) );
	copyImageConfigString( ps->stats[STAT_IMAGE_ALPHA], telem->image_alpha, sizeof( telem->image_alpha ) );
	copyImageConfigString( ps->stats[STAT_IMAGE_BETA], telem->image_beta, sizeof( telem->image_beta ) );

	auto copyMsgConfigString = []( int cs_idx, char *dst, std::size_t dst_cap ) {
		if( cs_idx > 0 && cs_idx < MAX_CONFIGSTRINGS )
			Q_strncpyz( dst, cgs.configStrings[cs_idx], dst_cap );
	};
	copyMsgConfigString( ps->stats[STAT_MESSAGE_SELF], telem->message_self, sizeof( telem->message_self ) );
	copyMsgConfigString( ps->stats[STAT_MESSAGE_OTHER], telem->message_other, sizeof( telem->message_other ) );
	copyMsgConfigString( ps->stats[STAT_MESSAGE_ALPHA], telem->message_alpha, sizeof( telem->message_alpha ) );
	copyMsgConfigString( ps->stats[STAT_MESSAGE_BETA], telem->message_beta, sizeof( telem->message_beta ) );

	// Strafe / dot-strafer metrics
	telem->pmove_type = cg.frame.playerState.pmove.pm_type;
	telem->strafe_vel_x = ps->pmove.velocity[0];
	telem->strafe_vel_y = ps->pmove.velocity[1];
	CG_GetHudStrafeState( &telem->strafe_diff_angle, &telem->strafe_opt_angle,
		&telem->strafe_move_angle, &telem->accel );

	if( !telem->is_chasing && !cgs.demoPlaying )
	{
		usercmd_t cmd;
		trap_NET_GetUserCmd( trap_NET_GetCurrentUserCmdNum(), &cmd );
		telem->strafe_forward_move = bound( -1.0f, cmd.forwardmove, 1.0f );
		telem->strafe_side_move = bound( -1.0f, cmd.sidemove, 1.0f );
	}
	else
	{
		telem->strafe_forward_move = ( ( ps->plrkeys & ( 1 << KEYICON_FORWARD ) ) ? 1.0f : 0.0f )
			- ( ( ps->plrkeys & ( 1 << KEYICON_BACKWARD ) ) ? 1.0f : 0.0f );
		telem->strafe_side_move = ( ( ps->plrkeys & ( 1 << KEYICON_RIGHT ) ) ? 1.0f : 0.0f )
			- ( ( ps->plrkeys & ( 1 << KEYICON_LEFT ) ) ? 1.0f : 0.0f );
	}

	// Help message & MOTD (motd is independent of cg_showhelp)
	const bool show_help_msg = ( cg_showhelp && cg_showhelp->integer != 0 ) || GS_TutorialGametype();
	if( show_help_msg )
	{
		if( cg.helpmessage[0] != '\0' )
		{
			Q_strncpyz( telem->help_message, cg.helpmessage, sizeof( telem->help_message ) );
			telem->help_message_age_ms = ( cg.time >= cg.helpmessage_time )
				? static_cast<int>( cg.time - cg.helpmessage_time )
				: 0;
		}
		else if( cg.matchmessage && cg.matchmessage[0] != '\0' )
		{
			Q_strncpyz( telem->help_message, cg.matchmessage, sizeof( telem->help_message ) );
			telem->help_message_age_ms = -1;
		}
	}
	if( cg.motd && cg.motd[0] != '\0' )
		Q_strncpyz( telem->motd, cg.motd, sizeof( telem->motd ) );
}

//=============================================================================
// Console Commands & Lifecycle
//=============================================================================

static void CG_HudReload_f( void )
{
	CG_HudReloadActive();
}

static void CG_HudList_f( void )
{
	char buf[4096];
	const int count = FS_GetFileList( "huds", ".hud", buf, sizeof( buf ), 0, 0 );
	CG_Printf( "Available HUD profiles in huds/ (%i):\n", count );

	const char *p = buf;
	for( int i = 0; i < count && *p; ++i )
	{
		CG_Printf( "  %s\n", p );
		p += std::strlen( p ) + 1;
	}
}

void CG_HudInit( void )
{
	cg_hudScale = trap_Cvar_Get( "cg_hudScale", "1.0", CVAR_ARCHIVE );
	cg_hudSafeAspect = trap_Cvar_Get( "cg_hudSafeAspect", "", CVAR_ARCHIVE );
	cg_hudLegacy = trap_Cvar_Get( "cg_hudLegacy", "0", CVAR_ARCHIVE );
	hud_editor_active = trap_Cvar_Get( "hud_editor_active", "0", 0 );

	s_con_messageMode = trap_Cvar_Get( "con_messageMode", "0", 0 );
	s_cl_download_name = trap_Cvar_Get( "cl_download_name", "", 0 );
	s_cl_download_percent = trap_Cvar_Get( "cl_download_percent", "0", 0 );
	s_cl_enablevoice = trap_Cvar_Get( "cl_enablevoice", "0", 0 );

	trap_Cmd_AddCommand( "hud_reload", CG_HudReload_f );
	trap_Cmd_AddCommand( "hud_list", CG_HudList_f );

	HudProfileResetDefault( &s_hud_profile );
	HudTelemetryInit( &s_hud_telemetry );
	CG_HudInitHost();
	CG_HudInvalidateChatBgCache();
	HudInvalidateFontCache( &s_hud_profile );
	HudInvalidateShaderCache();

	s_native_active = false;
	s_hud_initialized = true;
}

void CG_HudShutdown( void )
{
	if( s_hud_initialized )
	{
		trap_Cmd_RemoveCommand( "hud_reload" );
		trap_Cmd_RemoveCommand( "hud_list" );
		HudInvalidateFontCache( &s_hud_profile );
		HudInvalidateShaderCache();
		CG_HudInvalidateChatBgCache();
		HudResetScissorStack();
		s_con_messageMode = nullptr;
		s_cl_download_name = nullptr;
		s_cl_download_percent = nullptr;
		s_cl_enablevoice = nullptr;
		s_native_active = false;
		s_hud_initialized = false;
	}
}

void CG_HudDrawActive( void )
{
	CG_HudCheckChanges();

	if( ( cg_showHUD && !cg_showHUD->integer ) || ( hud_editor_active && hud_editor_active->integer != 0 ) )
	{
		CG_UpdateHUDPostDraw();
		return;
	}

	if( s_native_active )
	{
		s_chat_drawn_this_frame = false;

		const float user_scale = CG_HudParseScale();
		const float safe_aspect = CG_HudParseSafeAspect( s_hud_profile.safe_aspect_max );
		const hud_viewport_t vp = HudComputeViewport(
			cgs.vidWidth, cgs.vidHeight,
			user_scale, safe_aspect, s_hud_profile.safe_margin );

		CG_HudPopulateTelemetry( &s_hud_telemetry );

		if( cg_showPlayerNames && cg_showPlayerNames->integer != 0 &&
			!cg.view.thirdperson && !CG_IsScoreboardShown() && cgs.fontSystemSmall )
		{
			CG_DrawFloatingPlayerNames( cgs.fontSystemSmall, colorWhite );
		}

		HudDrawFrame( &s_hud_host, &s_hud_profile, &vp, &s_hud_telemetry );

		// Fallback chat input line if con_messageMode != 0 and no visible HUD_W_CHAT rendered
		if( s_hud_telemetry.chat_mode != 0 && !s_chat_drawn_this_frame && cgs.fontSystemSmall )
		{
			const int font_h = trap_SCR_FontHeight( cgs.fontSystemSmall );
			const int min_y = static_cast<int>( vp.safe_y );
			const int max_y = static_cast<int>( vp.safe_y + vp.safe_h ) - font_h;
			int chat_y = static_cast<int>( vp.safe_y + vp.safe_h * 0.72f );
			if( chat_y > max_y ) chat_y = max_y;
			if( chat_y < min_y ) chat_y = min_y;

			int chat_w = static_cast<int>( vp.safe_w * 0.45f );
			if( chat_w < 1 ) chat_w = 1;

			trap_SCR_DrawChat( static_cast<int>( vp.safe_x ), chat_y, chat_w, cgs.fontSystemSmall );
		}
	}
	else
	{
		CG_ExecuteLayoutProgram( cg.statusBar, false );
	}

	CG_UpdateHUDPostDraw();
}
