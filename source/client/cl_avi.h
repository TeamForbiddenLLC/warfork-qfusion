/*
Copyright (C) 2024 Warfork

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

#ifndef CL_AVI_H
#define CL_AVI_H

#include "../qcommon/qcommon.h"

#define AVI_MAX_SEGMENT_BYTES 0x7F000000u /* ~1.98 GiB, within signed 32-bit FS_Tell/FS_Seek */

typedef enum
{
	AVI_CODEC_MJPEG = 0,
	AVI_CODEC_RAW   = 1
} aviCodec_t;

bool CL_AviBegin( const char *baseName, int width, int height, unsigned frameMsec,
	bool hasVideo, bool hasAudio, int audioSampleRate, aviCodec_t codec );
void CL_AviWriteVideoFrame( const uint8_t *data, size_t size, int width, int height );
void CL_AviWriteAudioData( const void *data, size_t size );
void CL_AviEnd( void );
bool CL_AviIsActive( void );

#endif // CL_AVI_H
