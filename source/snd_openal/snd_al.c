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

#include "snd_local.h"
#include "snd_cmdque.h"
#include "tracy/TracyC.h"

ALCdevice *alDevice = NULL;
ALCcontext *alContext = NULL;

#define UPDATE_MSEC 10
static unsigned s_last_update_time;

int s_attenuation_model = 0;
float s_attenuation_maxdistance = 0;
float s_attenuation_refdistance = 0;

static bool snd_shutdown_bug = false;

// ALC_SOFT_loopback offline rendering for demoavi audio capture
static bool s_loopback_active = false;
static int s_loopback_rate = 48000;
static bool s_avi_active = false;
static bool s_avi_container = false;
static int s_avi_file = 0;
static uint32_t s_avi_bytes_written = 0;
static double s_avi_sample_remainder = 0.0;
static int16_t *s_avi_pcm_buf = NULL;
static size_t s_avi_pcm_buf_bytes = 0;

/*
* S_LoopbackActive
*/
bool S_LoopbackActive( void )
{
	return s_loopback_active;
}

/*
* S_LoopbackRate
*/
int S_LoopbackRate( void )
{
	return s_loopback_rate;
}

/*
* S_InitLoopbackDevice
*
* Opens an ALC_SOFT_loopback device so that mixed output is only produced
* on demand via alcRenderSamplesSOFT (offline demoavi capture). Nothing is
* sent to an audio device in this mode.
*/
static bool S_InitLoopbackDevice( void )
{
	int rate;

	if( !QAL_InitLoopback() )
	{
		Com_Printf( "OpenAL ALC_SOFT_loopback extension is not available; falling back to normal device (cl_demoavi_audio will be unavailable).\n" );
		return false;
	}

	alDevice = qalcLoopbackOpenDeviceSOFT( NULL );
	if( !alDevice )
	{
		Com_Printf( "OpenAL ALC_SOFT_loopback failed to open loopback device; falling back to normal device.\n" );
		return false;
	}

	rate = 48000;
	if( !qalcIsRenderFormatSupportedSOFT( alDevice, rate, ALC_STEREO_SOFT, ALC_SHORT_SOFT ) )
		rate = 44100;

	if( qalcIsRenderFormatSupportedSOFT( alDevice, rate, ALC_STEREO_SOFT, ALC_SHORT_SOFT ) )
	{
		ALCint attrs[] = {
			ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT,
			ALC_FORMAT_TYPE_SOFT, ALC_SHORT_SOFT,
			ALC_FREQUENCY, rate,
			0
		};

		alContext = qalcCreateContext( alDevice, attrs );
		if( alContext )
		{
			s_loopback_active = true;
			s_loopback_rate = rate;
			return true;
		}
	}

	qalcCloseDevice( alDevice );
	alDevice = NULL;
	Com_Printf( "OpenAL ALC_SOFT_loopback failed to create loopback context; falling back to normal device.\n" );
	return false;
}

static void S_AviWriteLE16( uint8_t *dst, uint16_t val )
{
	dst[0] = (uint8_t)( val & 0xff );
	dst[1] = (uint8_t)( ( val >> 8 ) & 0xff );
}

static void S_AviWriteLE32( uint8_t *dst, uint32_t val )
{
	dst[0] = (uint8_t)( val & 0xff );
	dst[1] = (uint8_t)( ( val >> 8 ) & 0xff );
	dst[2] = (uint8_t)( ( val >> 16 ) & 0xff );
	dst[3] = (uint8_t)( ( val >> 24 ) & 0xff );
}

/*
* S_AviWriteWavHeader
*
* 44-byte canonical PCM WAVE header: 16-bit signed little-endian stereo.
*/
static void S_AviWriteWavHeader( int file, uint32_t sampleRate, uint32_t dataBytes )
{
	uint8_t hdr[44];
	const uint16_t channels = 2;
	const uint16_t bitsPerSample = 16;
	const uint16_t blockAlign = channels * ( bitsPerSample / 8 );
	const uint32_t byteRate = sampleRate * blockAlign;
	const uint32_t riffSize = 36u + dataBytes;

	memcpy( hdr + 0, "RIFF", 4 );
	S_AviWriteLE32( hdr + 4, riffSize );
	memcpy( hdr + 8, "WAVE", 4 );
	memcpy( hdr + 12, "fmt ", 4 );
	S_AviWriteLE32( hdr + 16, 16u );
	S_AviWriteLE16( hdr + 20, 1u ); // PCM
	S_AviWriteLE16( hdr + 22, channels );
	S_AviWriteLE32( hdr + 24, sampleRate );
	S_AviWriteLE32( hdr + 28, byteRate );
	S_AviWriteLE16( hdr + 32, blockAlign );
	S_AviWriteLE16( hdr + 34, bitsPerSample );
	memcpy( hdr + 36, "data", 4 );
	S_AviWriteLE32( hdr + 40, dataBytes );

	trap_FS_Write( hdr, sizeof( hdr ), file );
}

/*
* S_AviRenderFrame
*
* Renders exactly one demoavi frame worth of loopback audio into the WAV.
* frameMsec is the output (video) duration of the frame, computed on the
* main thread by SF_Update, so the WAV stays sample-locked to written frames.
*/
static void S_AviRenderFrame( unsigned frameMsec )
{
	int samplesToRender;

	if( !s_avi_active || !s_loopback_active || !alDevice || !qalcRenderSamplesSOFT )
		return;

	if( !s_avi_container && !s_avi_file )
		return;

	// accumulate fractional samples so any rate / frame duration stays drift-free
	s_avi_sample_remainder += ( (double)s_loopback_rate * (double)frameMsec ) / 1000.0;
	samplesToRender = (int)floor( s_avi_sample_remainder );
	s_avi_sample_remainder -= (double)samplesToRender;

	if( s_avi_container )
	{
		size_t totalBytes;
		int rendered = 0;

		if( samplesToRender <= 0 )
			return;

		totalBytes = (size_t)samplesToRender * 2 * sizeof( int16_t );
		if( totalBytes > s_avi_pcm_buf_bytes )
		{
			if( s_avi_pcm_buf )
				S_Free( s_avi_pcm_buf );
			s_avi_pcm_buf = S_Malloc( totalBytes );
			if( !s_avi_pcm_buf )
			{
				s_avi_pcm_buf_bytes = 0;
				return;
			}
			s_avi_pcm_buf_bytes = totalBytes;
		}

		while( rendered < samplesToRender )
		{
			int chunk = samplesToRender - rendered;
			if( chunk > 1024 )
				chunk = 1024;
			qalcRenderSamplesSOFT( alDevice, s_avi_pcm_buf + (size_t)rendered * 2, chunk );
			rendered += chunk;
		}

		trap_AVI_WriteAudioData( s_avi_pcm_buf, totalBytes );
	}
	else
	{
		int16_t pcmBuf[1024 * 2];

		while( samplesToRender > 0 )
		{
			int chunk = samplesToRender > 1024 ? 1024 : samplesToRender;
			uint32_t bytes = (uint32_t)( chunk * 2 * sizeof( int16_t ) );

			qalcRenderSamplesSOFT( alDevice, pcmBuf, chunk );

			if( s_avi_bytes_written > 0xFFFFFFFFu - 36u - bytes )
			{
				Com_Printf( "OpenAL demoavi WAV reached 4 GiB RIFF limit; finalizing avi/avi.wav.\n" );
				S_StopAviDemo();
				return;
			}

			trap_FS_Write( pcmBuf, bytes, s_avi_file );
			s_avi_bytes_written += bytes;

			samplesToRender -= chunk;
		}
	}
}

/*
* Commands
*/

/*
* S_ListDevices_f
*/
static void S_ListDevices_f( void )
{
	char *device, *defaultDevice, *curDevice;

	Com_Printf( "Available OpenAL devices:\n" );

	defaultDevice = ( char * )qalcGetString( NULL, ALC_DEFAULT_DEVICE_SPECIFIER );
	curDevice = ( char * )qalcGetString( alDevice, ALC_DEVICE_SPECIFIER );
	device = ( char * )qalcGetString( NULL, ALC_DEVICE_SPECIFIER );

	for( ; *device; device += strlen( device ) + 1 )
	{
		if( defaultDevice && !strcmp( device, defaultDevice ) )
			Com_Printf( "(def) : " );
		else if( curDevice && !strcmp( device, curDevice ) )
			Com_Printf( "(cur) : " );
		else
			Com_Printf( "      : " );

		Com_Printf( "%s\n", device );
	}
}

/*
* S_SoundFormat
*/
ALuint S_SoundFormat( int width, int channels )
{
	if( width == 1 )
	{
		if( channels == 1 )
			return AL_FORMAT_MONO8;
		else if( channels == 2 )
			return AL_FORMAT_STEREO8;
	}
	else if( width == 2 )
	{
		if( channels == 1 )
			return AL_FORMAT_MONO16;
		else if( channels == 2 )
			return AL_FORMAT_STEREO16;
	}

	Com_Printf( "Unknown sound format: %i channels, %i bits.\n", channels, width * 8 );
	return AL_FORMAT_MONO16;
}

/*
* S_GetBufferLength
*
* Returns buffer length expressed in milliseconds
*/
ALuint S_GetBufferLength( ALuint buffer )
{
    ALint size, bits, channels, freq;

    qalGetBufferi( buffer, AL_SIZE, &size );
    qalGetBufferi( buffer, AL_BITS, &bits );
    qalGetBufferi( buffer, AL_FREQUENCY, &freq );
    qalGetBufferi( buffer, AL_CHANNELS, &channels );

	if( qalGetError() != AL_NO_ERROR ) {
        return 0;
	}
    return (ALuint)((ALfloat)(size/(bits/8)/channels) * 1000.0 / freq + 0.5f);
}

/*
* S_ErrorMessage
*/
const char *S_ErrorMessage( ALenum error )
{
	switch( error )
	{
	case AL_NO_ERROR:
		return "No error";
	case AL_INVALID_NAME:
		return "Invalid name";
	case AL_INVALID_ENUM:
		return "Invalid enumerator";
	case AL_INVALID_VALUE:
		return "Invalid value";
	case AL_INVALID_OPERATION:
		return "Invalid operation";
	case AL_OUT_OF_MEMORY:
		return "Out of memory";
	default:
		return "Unknown error";
	}
}

/*
* S_Init
*/
static bool S_Init( void *hwnd, int maxEntities, bool verbose )
{
	int numDevices = 0;
	int userDeviceNum = -1;
	char *devices, *defaultDevice = NULL;
	cvar_t *s_openAL_device;

	alDevice = NULL;
	alContext = NULL;

	s_last_update_time = 0;

	s_loopback_active = false;
	s_loopback_rate = 48000;
	s_avi_active = false;
	s_avi_container = false;
	s_avi_file = 0;
	s_avi_bytes_written = 0;
	s_avi_sample_remainder = 0.0;
	s_avi_pcm_buf = NULL;
	s_avi_pcm_buf_bytes = 0;

	if( s_openAL_loopback && s_openAL_loopback->integer && S_InitLoopbackDevice() )
		goto context_created;

	// get system default device identifier
	defaultDevice = ( char * )qalcGetString( NULL, ALC_DEFAULT_DEVICE_SPECIFIER );
	if( !defaultDevice )
	{
		Com_Printf( "Failed to get openAL default device\n" );
		return false;
	}

	s_openAL_device = trap_Cvar_Get( "s_openAL_device", ALDEVICE_DEFAULT ? ALDEVICE_DEFAULT : defaultDevice, CVAR_ARCHIVE|CVAR_LATCH_SOUND );

	devices = ( char * )qalcGetString( NULL, ALC_DEVICE_SPECIFIER );
	for( numDevices = 0; *devices; devices += strlen( devices ) + 1, numDevices++ )
	{
		if( !Q_stricmp( s_openAL_device->string, devices ) )
		{
			userDeviceNum = numDevices;

			// force case sensitive
			if( strcmp( s_openAL_device->string, devices ) )
				trap_Cvar_ForceSet( "s_openAL_device", devices );
		}
	}

	if( !numDevices )
	{
		Com_Printf( "Failed to get openAL devices\n" );
		return false;
	}

	// the device assigned by the user is not available
	if( userDeviceNum == -1 )
	{
		Com_Printf( "'s_openAL_device': incorrect device name, resetting to default\n" );

		trap_Cvar_ForceSet( "s_openAL_device", ALDEVICE_DEFAULT ? ALDEVICE_DEFAULT : defaultDevice );

		devices = ( char * )qalcGetString( NULL, ALC_DEVICE_SPECIFIER );
		for( numDevices = 0; *devices; devices += strlen( devices ) + 1, numDevices++ )
		{
			if( !Q_stricmp( s_openAL_device->string, devices ) )
				userDeviceNum = numDevices;
		}

		if( userDeviceNum == -1 )
			trap_Cvar_ForceSet( "s_openAL_device", defaultDevice );
	}

	alDevice = qalcOpenDevice( (const ALchar *)s_openAL_device->string );
	if( !alDevice )
	{
		Com_Printf( "Failed to open device\n" );
		return false;
	}

	// Create context
	alContext = qalcCreateContext( alDevice, NULL );
	if( !alContext )
	{
		Com_Printf( "Failed to create context\n" );
		return false;
	}

context_created:
	qalcMakeContextCurrent( alContext );

	if( verbose )
	{
		Com_Printf( "OpenAL initialized\n" );

		if( numDevices )
		{
			int i;

			Com_Printf( "  Devices:    " );

			devices = ( char * )qalcGetString( NULL, ALC_DEVICE_SPECIFIER );
			for( i = 0; *devices; devices += strlen( devices ) + 1, i++ )
				Com_Printf( "%s%s", devices, ( i < numDevices - 1 ) ? ", " : "" );
			Com_Printf( "\n" );

			if( defaultDevice && *defaultDevice )
				Com_Printf( "  Default system device: %s\n", defaultDevice );

			Com_Printf( "\n" );
		}

		Com_Printf( "  Device:     %s\n", qalcGetString( alDevice, ALC_DEVICE_SPECIFIER ) );
		if( s_loopback_active )
			Com_Printf( "  Loopback:   %i Hz, stereo, 16-bit (demoavi capture only, no audible output)\n", s_loopback_rate );
		Com_Printf( "  Vendor:     %s\n", qalGetString( AL_VENDOR ) );
		Com_Printf( "  Version:    %s\n", qalGetString( AL_VERSION ) );
		Com_Printf( "  Renderer:   %s\n", qalGetString( AL_RENDERER ) );
		Com_Printf( "  Extensions: %s\n", qalGetString( AL_EXTENSIONS ) );
	}

	// Check for Linux shutdown race condition
	if( !Q_stricmp( qalGetString( AL_VENDOR ), "J. Valenzuela" ) )
		snd_shutdown_bug = true;

	qalDopplerFactor( s_doppler->value );
	qalDopplerVelocity( s_sound_velocity->value > 0.0f ? s_sound_velocity->value : 0.0f );
	if( qalSpeedOfSound ) // opelAL 1.1 only. alDopplerVelocity being deprecated
		qalSpeedOfSound( s_sound_velocity->value > 0.0f ? s_sound_velocity->value : 0.0f );

	s_doppler->modified = false;

	S_SetAttenuationModel( S_DEFAULT_ATTENUATION_MODEL, S_DEFAULT_ATTENUATION_MAXDISTANCE, S_DEFAULT_ATTENUATION_REFDISTANCE );

	S_LockBackgroundTrack( false );

	if( !S_InitDecoders( verbose ) )
	{
		Com_Printf( "Failed to init decoders\n" );
		return false;
	}
	if( !S_InitSources( maxEntities, verbose ) )
	{
		Com_Printf( "Failed to init sources\n" );
		return false;
	}

	return true;
}

/*
* S_Shutdown
*/
static void S_Shutdown( bool verbose )
{
	// never leave a headerless WAV behind on quit / s_restart
	S_StopAviDemo();

	if( s_avi_pcm_buf )
	{
		S_Free( s_avi_pcm_buf );
		s_avi_pcm_buf = NULL;
		s_avi_pcm_buf_bytes = 0;
	}

	S_StopStreams();
	S_LockBackgroundTrack( false );
	S_StopBackgroundTrack();

	S_ShutdownSources();
	S_ShutdownDecoders( verbose );

	if( alContext )
	{
		if( !snd_shutdown_bug )
			qalcMakeContextCurrent( NULL );

		qalcDestroyContext( alContext );
		alContext = NULL;
	}

	if( alDevice )
	{
		qalcCloseDevice( alDevice );
		alDevice = NULL;
	}

	s_loopback_active = false;
	QAL_ShutdownLoopback();
}

/*
* S_SetAttenuationModel
*/
void S_SetAttenuationModel( int model, float maxdistance, float refdistance )
{
	s_attenuation_model = model;
	s_attenuation_maxdistance = maxdistance;
	s_attenuation_refdistance = refdistance;

	switch( model )
	{
	case 0:
		qalDistanceModel( AL_LINEAR_DISTANCE );
		break;
	case 1:
	default:
		qalDistanceModel( AL_LINEAR_DISTANCE_CLAMPED );
		break;
	case 2:
		qalDistanceModel( AL_INVERSE_DISTANCE );
		break;
	case 3:
		qalDistanceModel( AL_INVERSE_DISTANCE_CLAMPED );
		break;
	case 4:
		qalDistanceModel( AL_EXPONENT_DISTANCE );
		break;
	case 5:
		qalDistanceModel( AL_EXPONENT_DISTANCE_CLAMPED );
		break;
	}
}

/*
* S_SetListener
*/
static void S_SetListener( const vec3_t origin, const vec3_t velocity, const mat3_t axis )
{
	float orientation[6];

	orientation[0] = axis[AXIS_FORWARD + 0];
	orientation[1] = axis[AXIS_FORWARD + 1];
	orientation[2] = axis[AXIS_FORWARD + 2];

	if( s_flip->integer != 0) {
		orientation[3] = -axis[AXIS_UP + 0];
		orientation[4] = -axis[AXIS_UP + 1];
		orientation[5] = -axis[AXIS_UP + 2];
	} else {
		orientation[3] = axis[AXIS_UP + 0];
		orientation[4] = axis[AXIS_UP + 1];
		orientation[5] = axis[AXIS_UP + 2];
	}

	qalListenerfv( AL_POSITION, origin );
	qalListenerfv( AL_VELOCITY, velocity );
	qalListenerfv( AL_ORIENTATION, orientation );
}

/*
* S_Update
*/
static void S_Update( void )
{
	TracyCZoneN( ctx, "S_Update", 1 );
	S_UpdateMusic();

	S_UpdateStreams();
	
	s_volume->modified = false; // Checked by src and stream
	s_musicvolume->modified = false; // Checked by stream and music

	if( s_doppler->modified )
	{
		if( s_doppler->value > 0.0f )
			qalDopplerFactor( s_doppler->value );
		else
			qalDopplerFactor( 0.0f );
		s_doppler->modified = false;
	}

	if( s_sound_velocity->modified )
	{
		qalDopplerVelocity( s_sound_velocity->value > 0.0f ? s_sound_velocity->value : 0.0f );
		if( qalSpeedOfSound )
			qalSpeedOfSound( s_sound_velocity->value > 0.0f ? s_sound_velocity->value : 0.0f );
		s_sound_velocity->modified = false;
	}
	TracyCZoneEnd( ctx );
}

/*
* S_StopAllSounds
*/
void S_StopAllSounds( bool stopMusic )
{
	S_StopStreams();
	S_StopAllSources();
	if( stopMusic ) {
		S_StopBackgroundTrack( );
	}
}

/*
* S_Activate
*/
void S_Activate( bool activate )
{
	S_LockBackgroundTrack( !activate );

	// TODO: Actually stop playing sounds while not active?
	if( activate )
		qalListenerf( AL_GAIN, 1 );
	else
		qalListenerf( AL_GAIN, 0 );
}

/*
* S_BeginAviDemo
*/
void S_BeginAviDemo( bool containerMode )
{
	if( s_avi_active )
		return;

	if( !s_loopback_active || !alDevice || !qalcRenderSamplesSOFT )
	{
		Com_Printf( "OpenAL demoavi audio requires s_openAL_loopback 1 (followed by s_restart).\n" );
		return;
	}

	s_avi_container = containerMode;
	s_avi_bytes_written = 0;
	s_avi_sample_remainder = 0.0;
	s_avi_file = 0;

	if( !containerMode )
	{
		if( trap_FS_FOpenFile( "avi/avi.wav", &s_avi_file, FS_WRITE ) == -1 || !s_avi_file )
		{
			Com_Printf( "S_BeginAviDemo: failed to open avi/avi.wav for writing\n" );
			s_avi_file = 0;
			s_avi_container = false;
			return;
		}

		S_AviWriteWavHeader( s_avi_file, (uint32_t)s_loopback_rate, 0 );
	}

	s_avi_active = true;
}

/*
* S_StopAviDemo
*/
void S_StopAviDemo( void )
{
	if( !s_avi_active )
		return;

	if( !s_avi_container && s_avi_file )
	{
		// rewrite the header with the final RIFF / data chunk sizes
		trap_FS_Flush( s_avi_file );
		if( trap_FS_Seek( s_avi_file, 0, FS_SEEK_SET ) == 0 )
			S_AviWriteWavHeader( s_avi_file, (uint32_t)s_loopback_rate, s_avi_bytes_written );
		trap_FS_Flush( s_avi_file );
		trap_FS_FCloseFile( s_avi_file );
		s_avi_file = 0;
	}

	s_avi_active = false;
	s_avi_container = false;
	s_avi_bytes_written = 0;
	s_avi_sample_remainder = 0.0;
}

// =====================================================================

/*
* S_HandleInitCmd
*/
static unsigned S_HandleInitCmd( const sndCmdInit_t *cmd )
{
	//Com_Printf("S_HandleShutdownCmd\n");
	S_Init( cmd->hwnd, cmd->maxents, cmd->verbose );
	return sizeof( *cmd );
}

/*
* S_HandleShutdownCmd
*/
static unsigned S_HandleShutdownCmd( const sndCmdShutdown_t *cmd )
{
	//Com_Printf("S_HandleShutdownCmd\n");
	S_Shutdown( cmd->verbose );
	return 0; // terminate
}

/*
* S_HandleClearCmd
*/
static unsigned S_HandleClearCmd( const sndCmdClear_t *cmd )
{
	//Com_Printf("S_HandleClearCmd\n");
	S_Clear();
	return sizeof( *cmd );
}

/*
* S_HandleStopCmd
*/
static unsigned S_HandleStopCmd( const sndCmdStop_t *cmd )
{
	//Com_Printf("S_HandleStopCmd\n");
	S_StopAllSounds( cmd->stopMusic );
	return sizeof( *cmd );
}

/*
* S_HandleFreeSfxCmd
*/
static unsigned S_HandleFreeSfxCmd( const sndCmdFreeSfx_t *cmd )
{
	//Com_Printf("S_HandleFreeSfxCmd\n");
	S_UnloadBuffer( S_GetBufferById( cmd->sfx ) );
	return sizeof( *cmd );
}

/*
* S_HandleLoadSfxCmd
*/
static unsigned S_HandleLoadSfxCmd( const sndCmdLoadSfx_t *cmd )
{
	//Com_Printf("S_HandleLoadSfxCmd\n");
	S_LoadBuffer( S_GetBufferById( cmd->sfx ) );
	return sizeof( *cmd );
}

/*
* S_HandleSetAttenuationModelCmd
*/
static unsigned S_HandleSetAttenuationModelCmd( const sndCmdSetAttenuationModel_t *cmd )
{
	//Com_Printf("S_HandleSetAttenuationModelCmd\n");
	S_SetAttenuationModel( cmd->model, cmd->maxdistance, cmd->refdistance );
	return sizeof( *cmd );
}

/*
* S_HandleSetEntitySpatializationCmd
*/
static unsigned S_HandleSetEntitySpatializationCmd( const sndCmdSetEntitySpatialization_t *cmd )
{
	//Com_Printf("S_HandleSetEntitySpatializationCmd\n");
	S_SetEntitySpatialization( cmd->entnum, cmd->origin, cmd->velocity );
	return sizeof( *cmd );
}

/*
* S_HandleSetListernerCmd
*/
static unsigned S_HandleSetListernerCmd( const sndCmdSetListener_t *cmd )
{
	//Com_Printf("S_HandleSetListernerCmd\n");
	S_SetListener( cmd->origin, cmd->velocity, cmd->axis );
	S_UpdateSources();
	if( s_avi_active && cmd->avidump )
	{
		// step the mixer on the demo-frame cadence instead of wall-clock time
		S_Update();
		S_AviRenderFrame( cmd->avimsec );
	}
	return sizeof( *cmd );
}

/*
* S_HandleStartLocalSoundCmd
*/
static unsigned S_HandleStartLocalSoundCmd( const sndCmdStartLocalSound_t *cmd )
{
	//Com_Printf("S_HandleStartFixedSoundCmd\n");
	S_StartLocalSound( S_GetBufferById( cmd->sfx ) );
	return sizeof( *cmd );
}

/*
* S_HandleStartFixedSoundCmd
*/
static unsigned S_HandleStartFixedSoundCmd( const sndCmdStartFixedSound_t *cmd )
{
	//Com_Printf("S_HandleStartFixedSoundCmd\n");
	S_StartFixedSound( S_GetBufferById( cmd->sfx ), cmd->origin, cmd->channel, cmd->fvol, cmd->attenuation );
	return sizeof( *cmd );
}

/*
* S_HandleStartRelativeSoundCmd
*/
static unsigned S_HandleStartRelativeSoundCmd( const sndCmdStartRelativeSound_t *cmd )
{
	//Com_Printf("S_HandleStartRelativeSoundCmd\n");
	S_StartRelativeSound( S_GetBufferById( cmd->sfx ), cmd->entnum, cmd->channel, cmd->fvol, cmd->attenuation );
	return sizeof( *cmd );
}

/*
* S_HandleStartGlobalSoundCmd
*/
static unsigned S_HandleStartGlobalSoundCmd( const sndCmdStartGlobalSound_t *cmd )
{
	//Com_Printf("S_HandleStartGlobalSoundCmd\n");
	S_StartGlobalSound( S_GetBufferById( cmd->sfx ), cmd->channel, cmd->fvol );
	return sizeof( *cmd );
}

/*
* S_HandleStartBackgroundTrackCmd
*/
static unsigned S_HandleStartBackgroundTrackCmd( const sndCmdStartBackgroundTrack_t *cmd )
{
	//Com_Printf("S_HandleStartBackgroundTrackCmd\n");
	S_StartBackgroundTrack( cmd->intro, cmd->loop, cmd->mode );
	return sizeof( *cmd );
}

/*
* S_HandleStopBackgroundTrackCmd
*/
static unsigned S_HandleStopBackgroundTrackCmd( const sndCmdStopBackgroundTrack_t *cmd )
{
	//Com_Printf("S_HandleStopBackgroundTrackCmd\n");
	S_StopBackgroundTrack();
	return sizeof( *cmd );
}

/*
* S_HandleLockBackgroundTrackCmd
*/
static unsigned S_HandleLockBackgroundTrackCmd( const sndCmdLockBackgroundTrack_t *cmd )
{
	//Com_Printf("S_HandleLockBackgroundTrackCmd\n");
	S_LockBackgroundTrack( cmd->lock );
	return sizeof( *cmd );
}

/*
* S_HandleAddLoopSoundCmd
*/
static unsigned S_HandleAddLoopSoundCmd( const sndAddLoopSoundCmd_t *cmd )
{
	//Com_Printf("S_HandleAddLoopSoundCmd\n");
	S_AddLoopSound( S_GetBufferById( cmd->sfx ), cmd->entnum, cmd->fvol, cmd->attenuation );
	return sizeof( *cmd );
}

/*
* S_HandleAdvanceBackgroundTrackCmd
*/
static unsigned S_HandleAdvanceBackgroundTrackCmd( const sndAdvanceBackgroundTrackCmd_t *cmd )
{
	//Com_Printf("S_HandleAdvanceBackgroundTrackCmd\n");
	if( cmd->val < 0 ) {
		S_PrevBackgroundTrack();
	} else if( cmd->val > 0 ) {
		S_NextBackgroundTrack();
	}
	return sizeof( *cmd );
}

/*
* S_HandlePauseBackgroundTrackCmd
*/
static unsigned S_HandlePauseBackgroundTrackCmd( const sndPauseBackgroundTrackCmd_t *cmd )
{
	//Com_Printf("S_HandlePauseBackgroundTrackCmd\n");
	S_PauseBackgroundTrack();
	return sizeof( *cmd );
}

/*
* S_HandleActivateCmd
*/
static unsigned S_HandleActivateCmd( const sndActivateCmd_t *cmd )
{
	//Com_Printf("S_HandleActivateCmd\n");

	S_Clear();

	S_Activate( cmd->active ? true : false );

	return sizeof( *cmd );
}

/*
* S_HandleAviDemoCmd
*/
static unsigned S_HandleAviDemoCmd( const sndAviDemo_t *cmd )
{
	if( cmd->begin )
		S_BeginAviDemo( cmd->containerMode != 0 );
	else
		S_StopAviDemo();
	return sizeof( *cmd );
}

/*
* S_HandleRawSamplesCmd
*/
static unsigned S_HandleRawSamplesCmd( const sndRawSamplesCmd_t *cmd )
{
	S_RawSamples( cmd->samples, cmd->rate, cmd->width, cmd->channels,
		cmd->data, cmd->music );
	S_Free( ( void * )cmd->data );
	return sizeof( *cmd );
}

/*
* S_HandlePositionedRawSamplesCmd
*/
static unsigned S_HandlePositionedRawSamplesCmd( const sndPositionedRawSamplesCmd_t *cmd )
{
	S_PositionedRawSamples( cmd->entnum, cmd->fvol, cmd->attenuation,
		cmd->samples, cmd->rate, cmd->width, cmd->channels, cmd->data );
	S_Free( ( void * )cmd->data );
	return sizeof( *cmd );
}

/*
* S_HandleStuffCmd
*/
static unsigned S_HandleStuffCmd( const sndStuffCmd_t *cmd )
{
	if( !Q_stricmp( cmd->text, "soundlist" ) ) {
		S_SoundList_f();
	}
	else if( !Q_stricmp( cmd->text, "devicelist" ) ) {
		S_ListDevices_f();
	}
	return sizeof( *cmd );
}

/*
* S_HandleSetMulEntitySpatializationCmd
*/
static unsigned S_HandleSetMulEntitySpatializationCmd( const sndCmdSetMulEntitySpatialization_t *cmd )
{
	unsigned i;
	//Com_Printf("S_HandleSetEntitySpatializationCmd\n");
	for( i = 0; i < cmd->numents; i++ )
		S_SetEntitySpatialization( cmd->entnum[i], cmd->origin[i], cmd->velocity[i] );
	return sizeof( *cmd );
}

static pipeCmdHandler_t sndCmdHandlers[SND_CMD_NUM_CMDS] =
{
	/* SND_CMD_INIT */
	(pipeCmdHandler_t)S_HandleInitCmd,
	/* SND_CMD_SHUTDOWN */
	(pipeCmdHandler_t)S_HandleShutdownCmd,
	/* SND_CMD_CLEAR */
	(pipeCmdHandler_t)S_HandleClearCmd,
	/* SND_CMD_STOP_ALL_SOUNDS */
	(pipeCmdHandler_t)S_HandleStopCmd,
	/* SND_CMD_FREE_SFX */
	(pipeCmdHandler_t)S_HandleFreeSfxCmd,
	/* SND_CMD_LOAD_SFX */
	(pipeCmdHandler_t)S_HandleLoadSfxCmd,
	/* SND_CMD_SET_ATTENUATION_MODEL */
	(pipeCmdHandler_t)S_HandleSetAttenuationModelCmd,
	/* SND_CMD_SET_ENTITY_SPATIALIZATION */
	(pipeCmdHandler_t)S_HandleSetEntitySpatializationCmd,
	/* SND_CMD_SET_LISTENER */
	(pipeCmdHandler_t)S_HandleSetListernerCmd,
	/* SND_CMD_START_LOCAL_SOUND */
	(pipeCmdHandler_t)S_HandleStartLocalSoundCmd,
	/* SND_CMD_START_FIXED_SOUND */
	(pipeCmdHandler_t)S_HandleStartFixedSoundCmd,
	/* SND_CMD_START_GLOBAL_SOUND */
	(pipeCmdHandler_t)S_HandleStartGlobalSoundCmd,
	/* SND_CMD_START_RELATIVE_SOUND */
	(pipeCmdHandler_t)S_HandleStartRelativeSoundCmd,
	/* SND_CMD_START_BACKGROUND_TRACK */
	(pipeCmdHandler_t)S_HandleStartBackgroundTrackCmd,
	/* SND_CMD_STOP_BACKGROUND_TRACK */
	(pipeCmdHandler_t)S_HandleStopBackgroundTrackCmd,
	/* SND_CMD_LOCK_BACKGROUND_TRACK */
	(pipeCmdHandler_t)S_HandleLockBackgroundTrackCmd,
	/* SND_CMD_ADD_LOOP_SOUND */
	(pipeCmdHandler_t)S_HandleAddLoopSoundCmd,
	/* SND_CMD_ADVANCE_BACKGROUND_TRACK */
	(pipeCmdHandler_t)S_HandleAdvanceBackgroundTrackCmd,
	/* SND_CMD_PAUSE_BACKGROUND_TRACK */
	(pipeCmdHandler_t)S_HandlePauseBackgroundTrackCmd,
	/* SND_CMD_ACTIVATE */
	(pipeCmdHandler_t)S_HandleActivateCmd,
	/* SND_CMD_AVI_DEMO */
	(pipeCmdHandler_t)S_HandleAviDemoCmd,
	/* SND_CMD_RAW_SAMPLES */
	(pipeCmdHandler_t)S_HandleRawSamplesCmd,
	/* SND_CMD_POSITIONED_RAW_SAMPLES */
	(pipeCmdHandler_t)S_HandlePositionedRawSamplesCmd,
	/* SND_CMD_STUFFCMD */
	(pipeCmdHandler_t)S_HandleStuffCmd,
	/* SND_CMD_SET_MUL_ENTITY_SPATIALIZATION */
	(pipeCmdHandler_t)S_HandleSetMulEntitySpatializationCmd,
};

/*
* S_EnqueuedCmdsWaiter
*/
static int S_EnqueuedCmdsWaiter( sndCmdPipe_t *queue, pipeCmdHandler_t *cmdHandlers, bool timeout )
{
	int read = S_ReadEnqueuedCmds( queue, cmdHandlers );
	unsigned now = trap_Milliseconds();

	if( read < 0 ) {
		// shutdown
		return read;
	}

	// while capturing demoavi audio, updates are driven by S_HandleSetListernerCmd
	if( !s_avi_active && ( timeout || now >= s_last_update_time + UPDATE_MSEC ) ) {
		s_last_update_time = now;
		S_Update();

		// outside of capture, advance the loopback clock so sources progress
		if( s_loopback_active && alDevice && qalcRenderSamplesSOFT ) {
			int16_t discard[480 * 2];
			ALCsizei remaining = ( s_loopback_rate * UPDATE_MSEC ) / 1000;
			while( remaining > 0 ) {
				ALCsizei chunk = remaining > 480 ? 480 : remaining;
				qalcRenderSamplesSOFT( alDevice, discard, chunk );
				remaining -= chunk;
			}
		}
	}

	return read;
}

/*
* S_BackgroundUpdateProc
*/
void *S_BackgroundUpdateProc( void *param )
{
	sndCmdPipe_t *s_cmdQueue = param;

	S_WaitEnqueuedCmds( s_cmdQueue, S_EnqueuedCmdsWaiter, sndCmdHandlers, UPDATE_MSEC );

	return NULL;
}
