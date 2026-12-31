/*
Copyright (C) 1997-2001 Id Software, Inc.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/

// cg_scoreboard.c -- scoreboard layouts for gametypes

#include "cg_local.h"
#include "../hud/hud_coord.h"
#include <cmath>

#define SCB_BACKGROUND_ALPHA 0.25f

static inline int SCB_TEAMNAME_PIXELWIDTH( float scb_unit_px )
{
	return (int)floorf( ( 260.0f * cg_scoreboardWidthScale->value * 0.6f ) * scb_unit_px + 0.5f );
}

static inline int SCB_SMALLFIELD_PIXELWIDTH( float scb_unit_px )
{
	return (int)floorf( ( 40.0f * cg_scoreboardWidthScale->value * 0.6f ) * scb_unit_px + 0.5f );
}

static inline int SCB_TINYFIELD_PIXELWIDTH( float scb_unit_px )
{
	return (int)floorf( ( 26.0f * cg_scoreboardWidthScale->value * 0.6f ) * scb_unit_px + 0.5f );
}

static inline int SCB_SCORENUMBER_SIZE( float scb_unit_px )
{
	return max( 1, (int)floorf( ( 48.0f * 0.6f ) * scb_unit_px + 0.5f ) );
}

static inline int SCB_CENTERMARGIN( float scb_unit_px )
{
	return (int)floorf( ( 16.0f * 0.6f ) * scb_unit_px + 0.5f );
}

void CG_DrawHUDNumeric( int x, int y, int align, float *color, int charwidth, int charheight, int value );

/*
* CG_DrawAlignPic
*/
static void CG_DrawAlignPic( int x, int y, int width, int height, int align, const vec4_t color, struct shader_s *shader )
{
	x = CG_HorizontalAlignForWidth( x, align, width );
	y = CG_VerticalAlignForHeight( y, align, height );

	RF_DrawStretchPic( x, y, width, height, 0, 0, 1, 1, color, shader );
}

/*
* CG_PingColor
*/
static void CG_PingColor( int ping, vec4_t color )
{
	if( ping < 70 )
		Vector4Copy( colorGreen, color );
	else if( ping < 100 )
		Vector4Copy( colorYellow, color );
	else if( ping < 150 )
		Vector4Copy( colorOrange, color );
	else
		Vector4Copy( colorRed, color );
}

// ====================================================
// player stats
// ====================================================

static int scb_player_stats[2*( WEAP_TOTAL-WEAP_GUNBLADE )]; // weak strong

/*
* SCB_ParsePlayerStats
*/
static void SCB_ParsePlayerStats( const char **s )
{
	int i, j, weak, strong;
	int shot_weak, hit_weak, shot_strong, hit_strong, hit_total, shot_total;
	unsigned int playerNum;

	if( !s || !*s )
		return;

	playerNum = CG_ParseValue( s );
	if( cg.frame.playerState.POVnum != playerNum + 1 )
		return;

	memset( scb_player_stats, -1, sizeof( scb_player_stats ) );
	j = 0;

#define STATS_PERCENT(hit,total) ((hit) > 0 ? ((hit) == (total) ? 100 : (min( (int)( floor( ( 100.0f*(hit) ) / ( (float)(total) ) + 0.5f ) ), 99 ))) : -1)

	for( i = WEAP_GUNBLADE; i < WEAP_TOTAL; i++ )
	{
		weak = j++;
		strong = j++;

		// total
		shot_total = CG_ParseValue( s );
		if( shot_total == 0 )
			continue;
		hit_total = CG_ParseValue( s );

		shot_strong = shot_total;
		hit_strong = hit_total;
		if( i == WEAP_LASERGUN || i == WEAP_ELECTROBOLT )
		{	// strong
			shot_strong = CG_ParseValue( s );
			if( shot_strong != shot_total )
				hit_strong = CG_ParseValue( s );
		}

		// weak
		shot_weak = shot_total - shot_strong;
		hit_weak = hit_total - hit_strong;

		scb_player_stats[weak] = STATS_PERCENT(hit_weak,shot_weak);
		scb_player_stats[strong] = STATS_PERCENT(hit_strong,shot_strong);
	}

#undef STATS_PERCENT
}

/*
* SCB_CountPlayerStatsLines
*/
static int SCB_CountPlayerStatsLines( void )
{
	int i, j, num_weapons, done, lines;

	if( !cg_scoreboardStats->integer )
		return 0;

	num_weapons = WEAP_TOTAL - WEAP_GUNBLADE;
	lines = 0;
	for( i = 0; i < num_weapons; )
	{
		for( j = 0, done = 0; done < 2 && i + j < num_weapons; j++ )
		{
			if( scb_player_stats[2*( i+j )] == -1 && scb_player_stats[2*( i+j )+1] == -1 )
				continue;
			done++;
		}

		if( done > 0 )
			lines++;

		i += j;
	}

	return lines;
}

/*
* SCB_DrawPlayerStats
*/
static int SCB_DrawPlayerStats( int x, int y, struct qfontface_s *font, float scb_unit_px )
{
	int xoffset, yoffset, lines;
	int i, j, num_weapons, weap, xpos, width, done;
	gsitem_t *it;
	char string[MAX_STRING_CHARS];
	vec4_t color = { 0.5, 0.5, 0.5, 0.5f };

	// don't display stats
	if( !cg_scoreboardStats->integer )
		return 0;

	// total number of weapon
	num_weapons = WEAP_TOTAL-WEAP_GUNBLADE;

	width = ( SCB_TINYFIELD_PIXELWIDTH( scb_unit_px ) + 2 * SCB_SMALLFIELD_PIXELWIDTH( scb_unit_px ) ) * 2 + SCB_SMALLFIELD_PIXELWIDTH( scb_unit_px );

	xpos = -width / 2;

	// Center the box
	xoffset = xpos;
	yoffset = trap_SCR_FontHeight( font );

	// Room for header, it's actually written later if we have at least one stat
	yoffset += trap_SCR_FontHeight( font );

	lines = 0;
	for( i = 0; i < num_weapons; )
	{
		xoffset = xpos;

		// two weapons per line
		for( j = 0, done = 0; done < 2 && i + j < num_weapons; j++ )
		{
			weap = WEAP_GUNBLADE + i + j;

			if( scb_player_stats[2*( i+j )] == -1 && scb_player_stats[2*( i+j )+1] == -1 )
				continue;

			it = GS_FindItemByTag( weap );

			// short name
			Q_snprintfz( string, sizeof( string ), "%s%2s", it->color, it->shortname );
			trap_SCR_DrawStringWidth( x + xoffset, y + yoffset, ALIGN_LEFT_TOP, string, SCB_TINYFIELD_PIXELWIDTH( scb_unit_px ), font, colorWhite );

			Q_snprintfz( string, sizeof( string ), "%2d%c", scb_player_stats[2*( i+j )+1], '%' );
			trap_SCR_DrawStringWidth( x + xoffset + 2 * SCB_TINYFIELD_PIXELWIDTH( scb_unit_px ), y + yoffset, ALIGN_CENTER_TOP, string, 2*SCB_SMALLFIELD_PIXELWIDTH( scb_unit_px ), font, colorWhite );

			// separator
			xoffset = 0;
			done++;
		}

		// next line
		if( done > 0 )
		{
			lines++;
			yoffset += trap_SCR_FontHeight( font );
		}

		i += j;
	}

	if( lines )
	{
		// if we drew anything, draw header and box too
		xoffset = xpos;
		yoffset = trap_SCR_FontHeight( font );

		// header
		trap_SCR_DrawStringWidth( x + xoffset, y + yoffset, ALIGN_LEFT_TOP,
			CG_TranslateString( "Weapon stats" ), width, font, colorMdGrey );
		yoffset += trap_SCR_FontHeight( font );

		// box
		RF_DrawStretchPic( x + xoffset - SCB_TINYFIELD_PIXELWIDTH( scb_unit_px )/2, y + yoffset, width + SCB_TINYFIELD_PIXELWIDTH( scb_unit_px ),
			lines * trap_SCR_FontHeight( font ), 0, 0, 1, 1, color, cgs.shaderWhite );

		return ( trap_SCR_FontHeight( font ) * ( 2+lines ) );
	}

	return 0;
}

// ====================================================
// player scoreboards
// ====================================================

static char scoreboardString[MAX_STRING_CHARS];

/*
* SCR_ParseToken
* Parses the next token and checks that it is not empty or a new command.
*/
static bool SCR_ParseToken( const char **ptrptr, const char **tokenptr )
{
	const char *oldptr, *token;

	oldptr = *ptrptr;
	*tokenptr = COM_ParseExt( ptrptr, true );
	token = *tokenptr;

	if( !token[0] ) // empty
		return false;

	if( token[0] == '&' ) // new command
	{
		*ptrptr = oldptr;
		return false;
	}

	return true;
}

/*
* SCR_DrawChallengers
*/
static int SCR_DrawChallengers( const char **ptrptr, int x, int y, int panelWidth, struct qfontface_s *font, int pass )
{
	const char *token;
	char string[MAX_STRING_CHARS];
	int yoffset = 0, xoffset = 0;
	int playerNum, ping;
	int height;

	assert( ptrptr && *ptrptr );

	height = trap_SCR_FontHeight( font );

	// draw title
	yoffset = height;
	if( pass > 0 ) {
		trap_SCR_DrawString( x + xoffset, y + yoffset, ALIGN_CENTER_TOP,
			CG_TranslateString( "Challengers" ), font, colorCyan );
	}
	yoffset += height;

	// draw challengers
	while( *ptrptr )
	{
		if( !SCR_ParseToken( ptrptr, &token ) )
			break;

		// first token is played id
		playerNum = atoi( token );
		if( playerNum < 0 || playerNum >= gs.maxclients )
			break;

		// get a second token
		if( !SCR_ParseToken( ptrptr, &token ) )
			break;

		// second token is ping
		ping = atoi( token );

		// draw the challenger
		if( ping < 0 )
			Q_snprintfz( string, sizeof( string ), "%s%s ...", cgs.clientInfo[playerNum].name, S_COLOR_WHITE );
		else
			Q_snprintfz( string, sizeof( string ), "%s%s %i", cgs.clientInfo[playerNum].name, S_COLOR_WHITE, ping );

		if( pass > 0 ) {
			trap_SCR_DrawString( x + xoffset, y + yoffset, ALIGN_CENTER_TOP, string, font, colorWhite );
		}
		yoffset += height;
	}

	yoffset += height;
	return yoffset;
}

/*
* SCR_DrawSpectators
*/
static int SCR_DrawSpectators( const char **ptrptr, int x, int y, int panelWidth, struct qfontface_s *font, bool havePing, const char *title, vec4_t titleColor, int pass, const hud_viewport_t *vp )
{
	const char *token;
	char string[MAX_STRING_CHARS];
	int yoffset = 0, xoffset = 0;
	int playerNum, ping;
	int aligns[3], offsets[3];
	int colwidth, fullwidth, maxfullwidth, count = 0, height;
	bool titleDrawn = false;

	fullwidth = (int)( panelWidth * 1.5f );
	maxfullwidth = (int)( min( vp->safe_w, (float)cgs.vidWidth ) * 0.7f );
	if( fullwidth > maxfullwidth )
		fullwidth = maxfullwidth;
	colwidth = fullwidth / 3;

	aligns[0] = ALIGN_CENTER_TOP;
	aligns[1] = ALIGN_LEFT_TOP;
	aligns[2] = ALIGN_RIGHT_TOP;

	offsets[0] = 0;
	offsets[1] = -fullwidth * 0.5;
	offsets[2] = fullwidth * 0.5;

	assert( ptrptr && *ptrptr );

	height = trap_SCR_FontHeight( font );
	yoffset = height;

	// draw spectators
	while( *ptrptr )
	{
		if( !SCR_ParseToken( ptrptr, &token ) )
			break;

		// first token is played id
		playerNum = atoi( token );
		if( playerNum < 0 || playerNum >= gs.maxclients )
			break;

		if( havePing )
		{
			// get a second token
			if( !SCR_ParseToken( ptrptr, &token ) )
				break;

			// second token is ping
			ping = atoi( token );

			// draw the spectator
			if( ping < 0 )
				Q_snprintfz( string, sizeof( string ), "%s%s ...", cgs.clientInfo[playerNum].name, S_COLOR_WHITE );
			else
				Q_snprintfz( string, sizeof( string ), "%s%s %i", cgs.clientInfo[playerNum].name, S_COLOR_WHITE, ping );
		}
		else
		{
			Q_snprintfz( string, sizeof( string ), "%s%s", cgs.clientInfo[playerNum].name, S_COLOR_WHITE );
		}

		// draw title if there are any spectators
		if( !titleDrawn )
		{
			titleDrawn = true;
			if( pass > 0 ) {
				trap_SCR_DrawString( x, y + yoffset, ALIGN_CENTER_TOP,
					CG_TranslateString( title ), font, titleColor );
			}
			yoffset += height;
		}

		xoffset = offsets[count] + CG_HorizontalAlignForWidth( 0, aligns[count], trap_SCR_strWidth( string, font, 0 ) );

		if ( pass > 0 ) {
			// fixme: the boxes aren't actually correctly aligned
			trap_SCR_DrawClampString( x + xoffset, y + yoffset, string, x + xoffset, y + yoffset, x + xoffset + colwidth, y + yoffset + height, font, colorWhite );
		}

		count++;
		if( count > 2 )
		{
			count = 0;
			yoffset += height;
		}
	}

	if( count )
		yoffset += height;
	return yoffset;
}

/*
* SCR_IgnoreSpectators
*/
static void SCR_IgnoreSpectators( const char **ptrptr, bool havePing )
{
	const char *token;

	assert( ptrptr && *ptrptr );

	while( *ptrptr && SCR_ParseToken( ptrptr, &token ) && ( !havePing || SCR_ParseToken( ptrptr, &token ) ) )
		;
}

/*
* SCR_GetNextColumnLayout
*/
static const char *SCR_GetNextColumnLayout( const char **ptrlay, const char **ptrtitle, char *type, int *width, struct qfontface_s *font, float scb_unit_px )
{
	static const char *empty = "";
	const char *token;

	assert( ptrlay && *ptrlay );

	// get the token type from the layout
	token = COM_ParseExt( ptrlay, true );
	if( !token[0] )
		return NULL;

	if( token[0] != '%' )
		CG_Error( "SCR_GetNextColumnLayout: Invalid player tab layout (expecting token type. found '%s')\n", token );

	if( type )
		*type = token[1];

	// get the column width from the layout
	token = COM_ParseExt( ptrlay, true );
	if( !token[0] || token[0] == '%' )
		CG_Error( "SCR_GetNextColumnLayout: Invalid player tab layout (expecting token width. found '%s')\n", token );

	if( width )
	{
		float widthScale = cg_scoreboardWidthScale->value;
		bool relative = true;
		if( token[0] == 'l' ) // line heights
		{
			widthScale *= trap_SCR_FontHeight( font );
			relative = false;
			token++;
		}
		*width = (int)( atof( token ) * widthScale );
		if( relative )
			*width = (int)floorf( ( (float)( *width ) * 0.6f ) * scb_unit_px + 0.5f );

		if( *width < 0 )
			*width = 0;
	}

	if( ptrtitle && *ptrtitle )
	{
		// get the column title token from the layout
		token = COM_ParseExt( ptrtitle, true );
		if( !token[0] )
			CG_Error( "SCR_GetNextColumnLayout: Invalid player tab layout (expecting token tittle. found '%s')\n", token );
	}
	else
	{
		token = empty;
	}

	return token;
}

/**
 * Checks if the scoreboard column of the specific type needs to be skipped.
 *
 * @param type the column type
 * @return whether the column needs to be skipped
 */
static bool SCR_SkipColumn( char type )
{
	switch( type )
	{
	case 'r':
		return GS_MatchState() != MATCH_STATE_WARMUP;
	case 'a':
		return *cgs.configStrings[CS_USESTEAMAUTH] != '1';
	}

	return false;
}

/*
* SCR_DrawTeamTab
*/
static int SCR_DrawTeamTab( const char **ptrptr, int *curteam, int x, int y, int panelWidth, struct qfontface_s *font, struct qfontface_s *titleFont, int pass, const hud_viewport_t *vp, float scb_unit_px )
{
	const char *token;
	const char *layout, *titles;
	char type;
	int team, team_score, team_ping;
	int yoffset = 0, xoffset = 0;
	int dir = 0, align, width, height;
	vec4_t teamcolor = { 0.0f, 0.0f, 0.0f, 1.0f }, pingcolor;

	// team tab is always the same. Sets the current team and draws its score

	if( !(*ptrptr) || !(*ptrptr[0]) || *ptrptr[0] == '&' )
		return yoffset;

	team = CG_ParseValue( ptrptr );
	if( team < TEAM_PLAYERS || team > TEAM_BETA )
		CG_Error( "SCR_ParseTeamTab: Invalid team value\n" );

	*curteam = team;

	if( *ptrptr[0] == '&' )
		return yoffset;

	team_score = CG_ParseValue( ptrptr );

	if( *ptrptr[0] == '&' )
		return yoffset;

	team_ping = CG_ParseValue( ptrptr );

	if( ( team == TEAM_ALPHA ) || ( team == TEAM_BETA ) )
		CG_TeamColor( team, teamcolor );
	teamcolor[3] = SCB_BACKGROUND_ALPHA; // make transparent

	if( GS_TeamBasedGametype() ) // we only draw the team tabs in team based gametypes
	{
		int margin = SCB_CENTERMARGIN( scb_unit_px );
		int scoreSize = SCB_SCORENUMBER_SIZE( scb_unit_px );
		int tinyWidth = SCB_TINYFIELD_PIXELWIDTH( scb_unit_px );
		int teamNameWidth = SCB_TEAMNAME_PIXELWIDTH( scb_unit_px );
		int safeHalfWidth = (int)( min( vp->safe_w, (float)cgs.vidWidth ) * 0.5f ) - margin;

		dir = ( team == TEAM_ALPHA ) ? -1 : 1;
		align = ( team == TEAM_ALPHA ) ? ALIGN_RIGHT_TOP : ALIGN_LEFT_TOP;

		// draw the tab

		xoffset = ( margin * dir );

		width = max( safeHalfWidth, panelWidth );
		if( width < 0 )
			width = 0;
		height = trap_SCR_FontHeight( titleFont ) + 2;

		if( pass == 0 ) {
			CG_DrawAlignPic( x + xoffset, y + yoffset + scoreSize - height,
				width, height, align, teamcolor, cgs.shaderWhite );
		}

		if( pass > 0 ) {
			xoffset += ( margin * dir );

			CG_DrawHUDNumeric( x + xoffset, y + yoffset, align, colorWhite,
				scoreSize, scoreSize, team_score );

			xoffset += ( ( scoreSize * (int)strlen( va( "%i", team_score ) ) + margin ) * dir );
			trap_SCR_DrawStringWidth( x + xoffset + ( ( tinyWidth + margin ) * dir ),
				y + yoffset + scoreSize - ( trap_SCR_FontHeight( titleFont ) + 1 ),
				align, GS_TeamName( team ), teamNameWidth, titleFont, colorWhite );

			CG_PingColor( team_ping, pingcolor );
			trap_SCR_DrawStringWidth( x + xoffset,
				y + yoffset + scoreSize - ( trap_SCR_FontHeight( font ) + 1 ),
				align, va( "%i", team_ping ), tinyWidth, font, pingcolor );
		}

		yoffset += scoreSize;
	}
	else
	{
		dir = 0;
		align = ALIGN_CENTER_TOP;
	}

	// draw the player tab column titles
	layout = cgs.configStrings[CS_SCB_PLAYERTAB_LAYOUT];
	titles = cgs.configStrings[CS_SCB_PLAYERTAB_TITLES];

	height = trap_SCR_FontHeight( font );

	// start from the center again
	xoffset = CG_HorizontalAlignForWidth( 0, align, panelWidth );
	xoffset += ( SCB_CENTERMARGIN( scb_unit_px ) * dir );

	while( ( token = SCR_GetNextColumnLayout( &layout, &titles, &type, &width, font, scb_unit_px ) ) != NULL )
	{
		if( SCR_SkipColumn( type ) )
			continue;

		if (strcmp(token,"AVATAR") == 0){
			// special case, don't draw any text, just skip ahead by avatarsize
			int avatarsize = trap_SCR_FontHeight( font ) * 1.25;
			xoffset += avatarsize;
			continue;
		}

		if( width )
		{
			if( pass > 0 ) {
				trap_SCR_DrawClampString( x + xoffset, y + yoffset, CG_TranslateString( token ),
					x + xoffset, y + yoffset, x + xoffset + width, y + yoffset + height, font, colorWhite );
			}
			xoffset += width;
		}
	}

	yoffset += trap_SCR_FontHeight( font );

	return yoffset;
}

typedef struct
{
	struct shader_s *image;
	int x, y;
	float alpha;
} scr_playericon_t;

static scr_playericon_t scr_playericons[128];
static unsigned scr_numplayericons;

/*
* SCR_ComparePlayerIcons
*/
static int SCR_ComparePlayerIcons( const scr_playericon_t *first, const scr_playericon_t *second )
{
	return	( ( void * )( first->image ) > ( void * )( second->image ) ) -
			( ( void * )( first->image ) < ( void * )( second->image ) );
}

/*
* SCR_DrawPlayerIcons
*/
static void SCR_DrawPlayerIcons( struct qfontface_s *font )
{
	if( !scr_numplayericons )
		return;

	qsort( scr_playericons, scr_numplayericons, sizeof( scr_playericons[0] ),
		( int (*)( const void *, const void * ) )SCR_ComparePlayerIcons );

	int height = trap_SCR_FontHeight( font );
	vec4_t color;
	Vector4Copy( colorWhite, color );

	for( unsigned i = 0; i < scr_numplayericons; i++ )
	{
		scr_playericon_t &icon = scr_playericons[i];
		color[3] = icon.alpha;
		RF_DrawStretchPic( icon.x, icon.y, height, height, 0, 0, 1, 1, color, icon.image );
	}

	scr_numplayericons = 0;
}

/*
* SCR_AddPlayerIcon
*/
static void SCR_AddPlayerIcon( struct shader_s *image, int x, int y, float alpha, struct qfontface_s *font )
{
	if( !image )
		return;

	scr_playericon_t &icon = scr_playericons[scr_numplayericons++];

	icon.image = image;
	icon.x = x;
	icon.y = y;
	icon.alpha = alpha;

	if( scr_numplayericons >= ( sizeof( scr_playericons ) / sizeof( scr_playericons[0] ) ) )
		SCR_DrawPlayerIcons( font );
}
/*
* SCR_DrawPlayerTab
*/
static int SCR_DrawPlayerTab( const char **ptrptr, int team, int x, int y, int panelWidth, struct qfontface_s *font, int pass, bool last, float scb_unit_px )
{
	int dir, align, i, columncount;
	char type, string[MAX_STRING_CHARS];
	const char *token, *layout;
	int height, width, xoffset, yoffset;
	vec4_t teamcolor = { 0.0f, 0.0f, 0.0f, 1.0f }, color;
	int iconnum;
	struct shader_s *icon;
	bool highlight = false, trans = false;
	shader_s *avatar;

	if( GS_TeamBasedGametype() )
	{
		dir = ( team == TEAM_ALPHA ) ? -1 : 1;
		align = ( team == TEAM_ALPHA ) ? ALIGN_RIGHT_TOP : ALIGN_LEFT_TOP;
	}
	else
	{
		dir = 0;
		align = ALIGN_CENTER_TOP;
	}

	xoffset = 0;
	yoffset = 0;


	int avatarsize = trap_SCR_FontHeight( font )*1.25;

	height = avatarsize;

	int textoffset = (avatarsize-trap_SCR_FontHeight( font ))/2;

	// start from the center again
	xoffset = CG_HorizontalAlignForWidth( 0, align, panelWidth );
	xoffset += ( SCB_CENTERMARGIN( scb_unit_px ) * dir );
	int xstart = x + xoffset;

	// draw the background
	columncount = 0;
	if( ( team == TEAM_ALPHA ) || ( team == TEAM_BETA ) )
		CG_TeamColor( team, teamcolor );

	// draw the player tab column titles
	layout = cgs.configStrings[CS_SCB_PLAYERTAB_LAYOUT];

	while( SCR_GetNextColumnLayout( &layout, NULL, &type, &width, font, scb_unit_px ) != NULL )
	{
		// grab the actual scoreboard data
		if( !SCR_ParseToken( ptrptr, &token ) )
			break;

		if( SCR_SkipColumn( type ) )
			continue;

		Vector4Copy( colorWhite, color ); // reset to white after each column
		icon = NULL;
		avatar = NULL;
		string[0] = 0;

		// interpret the data based on the type defined in the layout
		switch( type )
		{
		default:
			CG_Error( "SCR_DrawPlayerTab: Invalid player tab layout\n" );
			break;

		case 's': // is a string
			{
				char l10n[MAX_STRING_CHARS];
				Q_strncpyz( string, CG_TranslateColoredString( token, l10n, sizeof( l10n ) ), sizeof( string ) );
			}
			break;

		case 'n': // is a player name indicated by player number
			i = atoi( token );

			if( i < 0 ) // negative numbers toggle transparency on
			{
				trans = true;
				i = -1 - i;
			}

			if( i < 0 || i >= gs.maxclients )
				Q_strncpyz( string, "invalid", sizeof( string ) );
			else
				Q_strncpyz( string, cgs.clientInfo[i].name, sizeof( string ) );

			if( ISVIEWERENTITY( i + 1 ) ) // highlight if it's our own player
				highlight = true;

			break;
		case 'i': // is a integer (negatives are colored in red)
			i = atoi( token );
			Q_snprintfz( string, sizeof( string ), "%i", i );
			VectorCopy( i >= 0 ? colorWhite : colorRed, color );
			break;

		case 'f': // is a float
			Q_snprintfz( string, sizeof( string ), "%.2f", atof( token ) );
			break;

		case 'l': // p is an integer colored in latency style
			i = atoi( token );
			Q_snprintfz( string, sizeof( string ), "%i", i );
			CG_PingColor( i, color );
			break;

		case 'b': // is a Y/N boolean
			i = atoi( token );
			Q_snprintfz( string, sizeof( string ), "%s", CG_TranslateString( ( i != 0 ) ? "Yes" : "No" ) );
			VectorCopy( i ? colorGreen : colorRed, color );
			break;

		case 'p': // is a picture. It uses height for width to get a square
			iconnum = atoi( token );
			if( ( iconnum > 0 ) && ( iconnum < MAX_IMAGES ) )
				icon = cgs.imagePrecache[iconnum];
			break;

		case 't': // is a race time. Convert time into MM:SS:mm
			{
				unsigned int milli, min, sec;

				milli = (unsigned int)( atoi( token ) );
				if( !milli )
					Q_snprintfz( string, sizeof( string ), CG_TranslateString( "no time" ) );
				else
				{
					min = milli / 60000;
					milli -= min * 60000;
					sec = milli / 1000;
					milli -= sec * 1000;
					Q_snprintfz( string, sizeof( string ), va( "%02i:%02i.%03i", min, sec, milli ) );
				}
			}
			break;

		case 'r': // is a ready state tick that is hidden when not in warmup
			if( atoi( token ) )
				icon = CG_MediaShader( cgs.media.shaderVSayIcon[VSAY_YES] );
			break;
		case 'a': // is a steam avatar
			{
				int avatar_idx = atoi( token );
				if( avatar_idx < 0 ) // negative numbers toggle transparency on
				{
					trans = true;
					avatar_idx = -1 - avatar_idx;
				}
				if (avatar_idx >= 0 && avatar_idx < gs.maxclients && cgs.clientInfo[avatar_idx].steamid)
					avatar = cgs.clientInfo[avatar_idx].avatar;
				width = avatarsize;
			}
			break;
		}

		if( !width )
			continue;

		// draw the column background
		teamcolor[3] = SCB_BACKGROUND_ALPHA;
		if( columncount & 1 )
			teamcolor[3] -= 0.15;

		if( highlight )
			teamcolor[3] += 0.3;

		if( trans )
			color[3] = 0.3;

		if( pass == 0 ) {
			RF_DrawStretchPic( x + xoffset, y + yoffset, width, height, 0, 0, 1, 1, teamcolor, cgs.shaderWhite );

			if( icon )
				SCR_AddPlayerIcon( icon, x + xoffset, y + yoffset, color[3], font );

			if (avatar){
				vec4_t avColor {1,1,1,1};

				if (trans)
					avColor[3] = 0.3;

				RF_DrawStretchPic(x+xoffset,y+yoffset,avatarsize,avatarsize,0,0,1,1,avColor,avatar);
			}
		}

		// draw the column value
		if( pass > 0 && string[0] )
		{
			// offset text by 2px so it isn't up against the cell wall
			trap_SCR_DrawClampString( x + 2 + xoffset, y + yoffset + textoffset, string,
				x + xoffset, y + yoffset + textoffset,
				x + xoffset + width, y + yoffset + height + textoffset, font, color );
		}

		columncount++;

		xoffset += width;
	}

	int gap = trap_SCR_FontHeight(font) / 4;
	if (pass > 0 && !last){
		// draw scoreboard separator

		if( ( team == TEAM_ALPHA ) || ( team == TEAM_BETA ) )
			CG_TeamColor( team, teamcolor );
		teamcolor[3] = SCB_BACKGROUND_ALPHA - 0.17;
		RF_DrawStretchPic( xstart, y + yoffset + avatarsize,panelWidth+gap, gap, 0, 0, 1, 1,teamcolor, cgs.shaderWhite );
	}

	height += gap;

	yoffset += height;
	return yoffset;
}

/*
* CG_ScoreboardFont
*/
struct qfontface_s *CG_ScoreboardFont( cvar_t *familyCvar, cvar_t *sizeCvar, const hud_viewport_t *vp = NULL, float fit_scale = 1.0f )
{
	struct scb_font_scale_entry_t
	{
		int vid_h;
		float fit_scale;
		int size;
		char family[MAX_QPATH];
		struct qfontface_s *sentinel;
		struct qfontface_s *font;
	};
	struct scb_font_slot_t
	{
		cvar_t *familyCvar;
		cvar_t *sizeCvar;
		scb_font_scale_entry_t base_entry;
		scb_font_scale_entry_t fitted_entries[4];
		unsigned next_fitted_evict;
	};
	static scb_font_slot_t slots[3];
	static unsigned next_evict = 0;

	hud_viewport_t local_vp;
	if( !vp )
	{
		local_vp = HudComputeViewport( cgs.vidWidth, cgs.vidHeight, 1.0f, 16.0f / 9.0f, 6.0f );
		vp = &local_vp;
	}
	if( !( fit_scale > 0.0f ) )
		fit_scale = 1.0f;

	scb_font_slot_t *slot = NULL;
	for( int i = 0; i < 3; i++ )
	{
		if( slots[i].familyCvar == familyCvar && slots[i].sizeCvar == sizeCvar )
		{
			slot = &slots[i];
			break;
		}
	}
	if( !slot )
	{
		for( int i = 0; i < 3; i++ )
		{
			if( !slots[i].familyCvar )
			{
				slot = &slots[i];
				break;
			}
		}
		if( !slot )
		{
			slot = &slots[next_evict % 3];
			next_evict++;
		}
		memset( slot, 0, sizeof( *slot ) );
		slot->familyCvar = familyCvar;
		slot->sizeCvar = sizeCvar;
	}

	auto entryMatches = [&]( const scb_font_scale_entry_t &e ) -> bool {
		return e.vid_h == cgs.vidHeight &&
			fabsf( fit_scale - e.fit_scale ) <= 1e-4f &&
			sizeCvar->integer == e.size &&
			strcmp( familyCvar->string, e.family ) == 0 &&
			e.font != NULL &&
			e.sentinel == cgs.fontSystemSmall;
	};

	bool is_base = ( fabsf( fit_scale - 1.0f ) <= 1e-4f );
	scb_font_scale_entry_t *entry_ptr = NULL;
	if( is_base )
	{
		if( entryMatches( slot->base_entry ) )
			return slot->base_entry.font;
		entry_ptr = &slot->base_entry;
	}
	else
	{
		for( int i = 0; i < 4; i++ )
		{
			if( entryMatches( slot->fitted_entries[i] ) )
				return slot->fitted_entries[i].font;
		}
		for( int i = 0; i < 4; i++ )
		{
			const scb_font_scale_entry_t &e = slot->fitted_entries[i];
			if( e.font == NULL || e.sentinel != cgs.fontSystemSmall )
			{
				entry_ptr = &slot->fitted_entries[i];
				break;
			}
		}
		if( !entry_ptr )
		{
			entry_ptr = &slot->fitted_entries[slot->next_fitted_evict % 4];
			slot->next_fitted_evict++;
		}
	}

	scb_font_scale_entry_t &entry = *entry_ptr;

	struct qfontface_s *font = trap_SCR_RegisterFont( familyCvar->string, QFONT_STYLE_NONE,
		HudScaleFontPx( vp, (float)sizeCvar->integer * 0.6f * fit_scale ) );
	if( !font )
	{
		CG_Printf( "%sWarning: Invalid font in '%s'. Resetting to default\n", familyCvar->name, S_COLOR_YELLOW );
		trap_Cvar_Set( familyCvar->name, familyCvar->dvalue );
		trap_Cvar_Set( sizeCvar->name, sizeCvar->dvalue );
		font = trap_SCR_RegisterFont( familyCvar->string, QFONT_STYLE_NONE,
			HudScaleFontPx( vp, (float)sizeCvar->integer * 0.6f * fit_scale ) );

		if( !font )
			font = sizeCvar->integer > DEFAULT_SCOREBOARD_FONT_SIZE ? cgs.fontSystemBig : cgs.fontSystemSmall;
	}

	entry.vid_h = cgs.vidHeight;
	entry.fit_scale = fit_scale;
	entry.size = sizeCvar->integer;
	Q_strncpyz( entry.family, familyCvar->string, sizeof( entry.family ) );
	entry.sentinel = cgs.fontSystemSmall;
	entry.font = font;

	return font;
}

/*
* SCB_ComputePanelWidth
*/
static int SCB_ComputePanelWidth( struct qfontface_s *font, float scb_unit_px )
{
	const char *layout = cgs.configStrings[CS_SCB_PLAYERTAB_LAYOUT];
	char type;
	int width;
	int panelWidth = 0;

	while( SCR_GetNextColumnLayout( &layout, NULL, &type, &width, font, scb_unit_px ) != NULL )
	{
		if( !SCR_SkipColumn( type ) )
			panelWidth += width;
	}

	return panelWidth;
}

/*
* CG_DrawScoreboard
*/
void CG_DrawScoreboard( void )
{
	int pass;
	const char *ptr, *token, *mapname, *mapmessage, *mapstr;
	char title[MAX_CONFIGSTRING_CHARS];
	int team = TEAM_PLAYERS;
	int xpos;
	int ypos, yoffset, maxyoffset;
	struct qfontface_s *font;
	struct qfontface_s *monofont;
	struct qfontface_s *titlefont;
	int panelWidth;
	vec4_t whiteTransparent = { 1.0f, 1.0f, 1.0f, 0.5f };

	// no layout defined
	if( !cgs.configStrings[CS_SCB_PLAYERTAB_LAYOUT][0] )
		return;

	if( scoreboardString[0] != '&' ) // nothing to draw
		return;

	hud_viewport_t vp = HudComputeViewport( cgs.vidWidth, cgs.vidHeight, 1.0f, 16.0f / 9.0f, 6.0f );
	float fit_scale = 1.0f;
	float scb_unit_px = vp.unit_px * fit_scale;

	font = CG_ScoreboardFont( cg_scoreboardFontFamily, cg_scoreboardFontSize, &vp, fit_scale );
	monofont = CG_ScoreboardFont( cg_scoreboardMonoFontFamily, cg_scoreboardFontSize, &vp, fit_scale );
	titlefont = CG_ScoreboardFont( cg_scoreboardTitleFontFamily, cg_scoreboardTitleFontSize, &vp, fit_scale );

	// compute unscaled panel width and fit horizontally for narrow/4:3 displays
	panelWidth = SCB_ComputePanelWidth( font, scb_unit_px );
	{
		int base_margin = SCB_CENTERMARGIN( vp.unit_px );
		float total_needed_width = GS_TeamBasedGametype() ? 2.0f * (float)( panelWidth + base_margin ) : (float)panelWidth;
		float max_allowed_width = min( vp.safe_w * 0.92f, (float)cgs.vidWidth * 0.92f );
		float fit_x = ( max_allowed_width > 0.0f && total_needed_width > 0.0f )
			? min( 1.0f, max_allowed_width / total_needed_width )
			: 1.0f;

		fit_scale = fit_x;
		scb_unit_px = vp.unit_px * fit_scale;
		if( fit_scale < 1.0f )
		{
			font = CG_ScoreboardFont( cg_scoreboardFontFamily, cg_scoreboardFontSize, &vp, fit_scale );
			monofont = CG_ScoreboardFont( cg_scoreboardMonoFontFamily, cg_scoreboardFontSize, &vp, fit_scale );
			titlefont = CG_ScoreboardFont( cg_scoreboardTitleFontFamily, cg_scoreboardTitleFontSize, &vp, fit_scale );
			panelWidth = SCB_ComputePanelWidth( font, scb_unit_px );
		}
	}

	xpos = (int)( cgs.vidWidth * 0.5f );
	ypos = (int)( cgs.vidHeight * 0.2f ) - (int)floorf( ( 24.0f * 0.6f ) * scb_unit_px + 0.5f );

	// measure-only pass (pass == -1) for vertical fit scaling
	{
		int header_h = trap_SCR_FontHeight( titlefont ) + 2 * trap_SCR_FontHeight( font );
		int measure_team = TEAM_PLAYERS;
		int measure_pass = -1;
		yoffset = 0;
		maxyoffset = 0;
		scr_numplayericons = 0;
		ptr = scoreboardString;
		while( ptr )
		{
			token = COM_ParseExt( &ptr, true );

			if( token[0] != '&' )
				break;

			if( !Q_stricmp( token, "&t" ) ) // team tab
			{
				yoffset = 0;
				yoffset += SCR_DrawTeamTab( &ptr, &measure_team, xpos, ypos + yoffset, panelWidth, font, titlefont, measure_pass, &vp, scb_unit_px );
			}
			else if( !Q_stricmp( token, "&p" ) ) // player tab
			{
				yoffset += SCR_DrawPlayerTab( &ptr, measure_team, xpos, ypos + yoffset, panelWidth, font, measure_pass, false, scb_unit_px );
			}
			else if( !Q_stricmp( token, "&w" ) ) // list of challengers
			{
				if( yoffset < maxyoffset )
					yoffset = maxyoffset;

				maxyoffset += SCR_DrawChallengers( &ptr, xpos, ypos + yoffset, panelWidth, font, measure_pass );
			}
			else if( !Q_stricmp( token, "&s" ) ) // list of spectators
			{
				if( yoffset < maxyoffset )
					yoffset = maxyoffset;

				maxyoffset += SCR_DrawSpectators( &ptr, xpos, ypos + yoffset, panelWidth, font, true, "Spectators", colorYellow, measure_pass, &vp );
			}
			else if( !Q_stricmp( token, "&y" ) ) // list of chasers
			{
				if( yoffset < maxyoffset )
					yoffset = maxyoffset;

				if( cg_showChasers->integer )
					maxyoffset += SCR_DrawSpectators( &ptr, xpos, ypos + yoffset, panelWidth, font, false, "Chasers", colorOrange, measure_pass, &vp );
				else
					SCR_IgnoreSpectators( &ptr, false );
			}

			if( yoffset > maxyoffset )
				maxyoffset = yoffset;
		}

		int body_h = maxyoffset;
		int stats_lines = SCB_CountPlayerStatsLines();
		int stats_h = ( stats_lines > 0 ) ? ( trap_SCR_FontHeight( font ) + ( 2 + stats_lines ) * trap_SCR_FontHeight( monofont ) ) : 0;
		int total_needed_h = header_h + body_h + stats_h;
		int min_ypos = (int)floorf( vp.safe_y + 8.0f * vp.unit_px + 0.5f );
		float max_bottom = vp.safe_y + vp.safe_h;

		if( (float)( ypos + total_needed_h ) > max_bottom )
		{
			ypos = max( min_ypos, (int)floorf( max_bottom - (float)total_needed_h ) );
		}

		if( total_needed_h > 0 && ( max_bottom - (float)min_ypos ) > 0.0f && (float)total_needed_h > ( max_bottom - (float)min_ypos ) )
		{
			float fit_y = min( 1.0f, ( max_bottom - (float)min_ypos ) / (float)total_needed_h );
			fit_scale *= fit_y;
			scb_unit_px = vp.unit_px * fit_scale;

			font = CG_ScoreboardFont( cg_scoreboardFontFamily, cg_scoreboardFontSize, &vp, fit_scale );
			monofont = CG_ScoreboardFont( cg_scoreboardMonoFontFamily, cg_scoreboardFontSize, &vp, fit_scale );
			titlefont = CG_ScoreboardFont( cg_scoreboardTitleFontFamily, cg_scoreboardTitleFontSize, &vp, fit_scale );
			panelWidth = SCB_ComputePanelWidth( font, scb_unit_px );
			ypos = min_ypos;
		}
	}

	// draw title
	Q_strncpyz( title, cgs.configStrings[CS_GAMETYPETITLE], sizeof( title ) );
	if( !title[0] )
		Q_strncpyz( title, gs.gametypeName, sizeof( title ) );
	Q_strupr( title );

	trap_SCR_DrawString( xpos, ypos, ALIGN_CENTER_TOP, title, titlefont, whiteTransparent );
	ypos += trap_SCR_FontHeight( titlefont );

	mapname = cgs.configStrings[CS_MAPNAME];
	mapmessage = cgs.configStrings[CS_MESSAGE];

	// If the map title exists and isn't the same as the map name, add the title to the line where we draw map name
	if( mapmessage[0] && strcmp( mapmessage, mapname ) )
		mapstr = va( "%s \"%s\"", mapname, mapmessage );
	else
		mapstr = mapname;

	int header_max_w = (int)( min( vp.safe_w, (float)cgs.vidWidth ) * 0.75f );

	// Draw map name
	trap_SCR_DrawStringWidth( xpos, ypos, ALIGN_CENTER_TOP, mapstr, header_max_w, font, whiteTransparent );
	ypos += trap_SCR_FontHeight( font );

	// Draw server name
	trap_SCR_DrawStringWidth( xpos, ypos, ALIGN_CENTER_TOP, cgs.configStrings[CS_HOSTNAME], header_max_w, font, whiteTransparent );
	ypos += trap_SCR_FontHeight( font );

	// count how many entries per team
	int numentries[GS_MAX_TEAMS] = {0};
	int entry[GS_MAX_TEAMS] = {0};

	// parse and draw the scoreboard message
	for ( pass = 0; pass < 2; pass++ )
	{
		yoffset = 0;
		maxyoffset = 0;
		scr_numplayericons = 0;
		ptr = scoreboardString;
		while ( ptr )
		{
			token = COM_ParseExt( &ptr, true );

			if ( token[0] != '&' )
				break;

			if ( !Q_stricmp( token, "&t" ) ) // team tab
			{
				yoffset = 0;
				yoffset += SCR_DrawTeamTab( &ptr, &team, xpos, ypos + yoffset, panelWidth, font, titlefont, pass, &vp, scb_unit_px );
			}
			else if ( !Q_stricmp( token, "&p" ) ) // player tab
			{
				bool islast = false;
				if ( pass > 0 && entry[team] == numentries[team] - 1 )
					islast = true;
				yoffset += SCR_DrawPlayerTab( &ptr, team, xpos, ypos + yoffset, panelWidth, font, pass, islast, scb_unit_px );

				if ( pass > 0 )
					entry[team]++;
				else if ( pass == 0 )
					numentries[team]++;
			}
			else if ( !Q_stricmp( token, "&w" ) ) // list of challengers
			{
				if ( yoffset < maxyoffset )
					yoffset = maxyoffset;

				maxyoffset += SCR_DrawChallengers( &ptr, xpos, ypos + yoffset, panelWidth, font, pass );
			}
			else if ( !Q_stricmp( token, "&s" ) ) // list of spectators
			{
				if ( yoffset < maxyoffset )
					yoffset = maxyoffset;

				maxyoffset += SCR_DrawSpectators( &ptr, xpos, ypos + yoffset, panelWidth, font, true, "Spectators", colorYellow, pass, &vp );
			}
			else if( !Q_stricmp( token, "&y" ) ) // list of chasers
			{
				if( yoffset < maxyoffset )
					yoffset = maxyoffset;

				if( cg_showChasers->integer )
					maxyoffset += SCR_DrawSpectators( &ptr, xpos, ypos + yoffset, panelWidth, font, false, "Chasers", colorOrange, pass, &vp );
				else
					SCR_IgnoreSpectators( &ptr, false );
			}

			if ( yoffset > maxyoffset )
				maxyoffset = yoffset;
		}
		if( pass == 0 )
			SCR_DrawPlayerIcons( font );
	}

	// add the player stats
	yoffset = maxyoffset + trap_SCR_FontHeight( font );
	yoffset += SCB_DrawPlayerStats( xpos, ypos + yoffset, monofont, scb_unit_px );
}



/*
* SCR_UpdateScoreboardMessage
*/
void SCR_UpdateScoreboardMessage( const char *string )
{
	Q_strncpyz( scoreboardString, string, sizeof( scoreboardString ) );
}

/*
* SCR_UpdatePlayerStatsMessage
*/
void SCR_UpdatePlayerStatsMessage( const char *string )
{
	SCB_ParsePlayerStats( &string );
}

/*
* CG_ToggleScores_f
*/
void CG_ToggleScores_f( void )
{
	if( cgs.demoPlaying || cg.frame.multipov || cgs.tv )
		cg.showScoreboard = !cg.showScoreboard;
	else
		trap_Cmd_ExecuteText( EXEC_NOW, "svscore" );
}

/*
* CG_ScoresOn_f
*/
void CG_ScoresOn_f( void )
{
    cg.showScoreboard = true;
	if( !cgs.demoPlaying && !cg.frame.multipov && !cgs.tv )
		trap_Cmd_ExecuteText( EXEC_NOW, "svscore 1" );
}

/*
* CG_ScoresOff_f
*/
void CG_ScoresOff_f( void )
{
    cg.showScoreboard = false;
	if( !cgs.demoPlaying && !cg.frame.multipov && !cgs.tv )
		trap_Cmd_ExecuteText( EXEC_NOW, "svscore 0" );
}

/*
* CG_IsScoreboardShown
*/
bool CG_IsScoreboardShown( void )
{
	if( !cgs.configStrings[CS_SCB_PLAYERTAB_LAYOUT][0] ) // no layout defined
		return false;

	if( scoreboardString[0] != '&' ) // nothing to draw
		return false;

	return cg.showScoreboard || ( GS_MatchState() > MATCH_STATE_PLAYTIME );
}
