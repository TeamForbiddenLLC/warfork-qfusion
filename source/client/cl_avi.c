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

#include "cl_avi.h"

#ifdef AVI_TEST_MAX_SEGMENT_BYTES
#define AVI_EFFECTIVE_MAX_SEGMENT_BYTES ( (uint64_t)( AVI_TEST_MAX_SEGMENT_BYTES ) )
#else
#define AVI_EFFECTIVE_MAX_SEGMENT_BYTES ( (uint64_t)( AVI_MAX_SEGMENT_BYTES ) )
#endif

#define AVI_HEADER_SIZE_VIDEO_ONLY 224u
#define AVI_HEADER_SIZE_WITH_AUDIO 326u
#define AVI_MAX_STEM_LEN           32u
#define AVI_MAX_PENDING_AUDIO      ( 16u * 1024u * 1024u )

#define AVIF_HASINDEX              0x00000010u
#define AVIF_ISINTERLEAVED         0x00000100u
#define AVIIF_KEYFRAME             0x00000010u
#define AVI_FOURCC_MJPG            0x47504A4Du

typedef struct
{
	char     fourcc[4];
	uint32_t flags;
	uint32_t offset;
	uint32_t size;
} aviIndexEntry_t;

typedef struct
{
	bool       active;
	bool       pendingOpen;
	bool       hasVideo;
	bool       hasAudio;
	aviCodec_t codec;

	int        width;
	int        height;
	unsigned   frameMsec;
	int        audioSampleRate;

	int        file;
	int        segmentIndex;
	char       basePath[128];
	char       currentPath[256];

	mempool_t *pool;

	uint32_t   headerSize;
	uint32_t   moviFourCCOffset;
	uint32_t   currentFileSize;
	uint32_t   moviPayloadBytes;
	uint32_t   segVideoFrames;
	uint32_t   segAudioBytes;
	uint32_t   maxVideoChunkSize;
	uint32_t   maxAudioChunkSize;

	aviIndexEntry_t *indexEntries;
	uint32_t         indexCount;
	uint32_t         indexCapacity;

	uint8_t   *pendingAudio;
	size_t     pendingAudioSize;
	size_t     pendingAudioCapacity;

	char     **segmentPaths;
	uint32_t   segmentPathCount;
	uint32_t   segmentPathCapacity;

	uint64_t   totalFrames;
	uint64_t   totalBytes;
} aviState_t;

static qmutex_t *aviMutex = NULL;
static aviState_t avi;

static inline void AVI_WriteLE16( uint8_t *dst, uint16_t v )
{
	dst[0] = (uint8_t)( v & 0xFFu );
	dst[1] = (uint8_t)( ( v >> 8 ) & 0xFFu );
}

static inline void AVI_WriteLE32( uint8_t *dst, uint32_t v )
{
	dst[0] = (uint8_t)( v & 0xFFu );
	dst[1] = (uint8_t)( ( v >> 8 ) & 0xFFu );
	dst[2] = (uint8_t)( ( v >> 16 ) & 0xFFu );
	dst[3] = (uint8_t)( ( v >> 24 ) & 0xFFu );
}

static inline void AVI_WriteFourCC( uint8_t *dst, const char *fcc )
{
	dst[0] = (uint8_t)fcc[0];
	dst[1] = (uint8_t)fcc[1];
	dst[2] = (uint8_t)fcc[2];
	dst[3] = (uint8_t)fcc[3];
}

static bool AVI_LocalTime( time_t t, struct tm *out )
{
#ifdef _MSC_VER
	return localtime_s( out, &t ) == 0;
#elif ( defined( _POSIX_C_SOURCE ) && ( _POSIX_C_SOURCE + 0 ) >= 1 ) || defined( _GNU_SOURCE ) || defined( _BSD_SOURCE ) || defined( __APPLE__ )
	return localtime_r( &t, out ) != NULL;
#else
	struct tm *res = localtime( &t );
	if( !res )
		return false;
	*out = *res;
	return true;
#endif
}

static void AVI_SanitizeStem( const char *baseName, char *outStem, size_t outSize )
{
	const char *nameStart;
	const char *lastDot = NULL;
	const char *p;
	size_t len = 0;

	if( outSize == 0 )
		return;

	if( !baseName || !baseName[0] )
	{
		Q_strncpyz( outStem, "demo", outSize );
		return;
	}

	nameStart = baseName;
	for( p = baseName; *p; p++ )
	{
		if( *p == '/' || *p == '\\' )
			nameStart = p + 1;
	}

	for( p = nameStart; *p; p++ )
	{
		if( *p == '.' )
			lastDot = p;
	}

	if( !lastDot || lastDot == nameStart )
		lastDot = nameStart + strlen( nameStart );

	for( p = nameStart; p < lastDot && len < AVI_MAX_STEM_LEN && len + 1 < outSize; p++ )
	{
		unsigned char c = (unsigned char)*p;
		if( ( c >= 'A' && c <= 'Z' ) || ( c >= 'a' && c <= 'z' ) ||
			( c >= '0' && c <= '9' ) || c == '_' || c == '-' )
		{
			outStem[len++] = (char)c;
		}
		else
		{
			outStem[len++] = '_';
		}
	}

	while( len > 0 && outStem[len - 1] == '_' )
		len--;

	outStem[len] = '\0';

	if( len == 0 )
		Q_strncpyz( outStem, "demo", outSize );
}

static bool AVI_ResolveBasePath( const char *baseName, char *outBase, size_t outSize )
{
	char stem[AVI_MAX_STEM_LEN + 1];
	char timeStr[32];
	char candidate[256];
	time_t now;
	struct tm tmNow;
	int i;

	AVI_SanitizeStem( baseName, stem, sizeof( stem ) );

	now = time( NULL );
	if( AVI_LocalTime( now, &tmNow ) && strftime( timeStr, sizeof( timeStr ), "%Y%m%d_%H%M%S", &tmNow ) > 0 )
	{
		/* timeStr formatted */
	}
	else
	{
		Q_strncpyz( timeStr, "00000000_000000", sizeof( timeStr ) );
	}

	Q_snprintfz( outBase, outSize, "avi/%s_%s", stem, timeStr );
	Q_snprintfz( candidate, sizeof( candidate ), "%s.avi", outBase );
	if( FS_FOpenFile( candidate, NULL, FS_READ ) == -1 )
		return true;

	for( i = 1; i <= 999; i++ )
	{
		Q_snprintfz( outBase, outSize, "avi/%s_%s_%03d", stem, timeStr, i );
		Q_snprintfz( candidate, sizeof( candidate ), "%s.avi", outBase );
		if( FS_FOpenFile( candidate, NULL, FS_READ ) == -1 )
			return true;
	}

	Com_Printf( "CL_AviBegin: could not find an unused filename for base 'avi/%s_%s'\n", stem, timeStr );
	return false;
}

static uint32_t AVI_BuildHeader( uint8_t *hdr )
{
	uint8_t *p = hdr;
	uint32_t hdrlSize;
	uint32_t riffSize;
	uint32_t moviSize;
	uint32_t suggestedBufSize;
	uint32_t biSizeImage;
	uint32_t maxBytesPerSec;
	uint64_t videoBytesPerSec;
	uint64_t audioBytesPerSec;
	uint64_t maxBytesPerSec64;

	hdrlSize = 4u + 64u + 124u + ( avi.hasAudio ? 102u : 0u );
	riffSize = ( avi.currentFileSize >= 8u ) ? ( avi.currentFileSize - 8u ) : 0u;
	moviSize = 4u + avi.moviPayloadBytes;
	suggestedBufSize = ( avi.maxVideoChunkSize > avi.maxAudioChunkSize )
		? avi.maxVideoChunkSize
		: avi.maxAudioChunkSize;

	videoBytesPerSec = ( (uint64_t)avi.maxVideoChunkSize * 1000u ) / (uint64_t)avi.frameMsec;
	audioBytesPerSec = avi.hasAudio ? ( (uint64_t)avi.audioSampleRate * 4u ) : 0u;
	maxBytesPerSec64 = videoBytesPerSec + audioBytesPerSec;
	maxBytesPerSec = ( maxBytesPerSec64 > UINT32_MAX ) ? UINT32_MAX : (uint32_t)maxBytesPerSec64;

	biSizeImage = ( ( (uint32_t)avi.width * 3u + 3u ) & ~3u ) * (uint32_t)avi.height;

	/* RIFF header (12 bytes) */
	AVI_WriteFourCC( p, "RIFF" ); p += 4;
	AVI_WriteLE32( p, riffSize ); p += 4;
	AVI_WriteFourCC( p, "AVI " ); p += 4;

	/* LIST hdrl (12 bytes) */
	AVI_WriteFourCC( p, "LIST" ); p += 4;
	AVI_WriteLE32( p, hdrlSize ); p += 4;
	AVI_WriteFourCC( p, "hdrl" ); p += 4;

	/* avih chunk (8 + 56 = 64 bytes) */
	AVI_WriteFourCC( p, "avih" ); p += 4;
	AVI_WriteLE32( p, 56u ); p += 4;
	AVI_WriteLE32( p, (uint32_t)avi.frameMsec * 1000u ); p += 4; /* dwMicroSecPerFrame */
	AVI_WriteLE32( p, maxBytesPerSec ); p += 4;                  /* dwMaxBytesPerSec */
	AVI_WriteLE32( p, 0u ); p += 4;                              /* dwPaddingGranularity */
	AVI_WriteLE32( p, AVIF_HASINDEX | AVIF_ISINTERLEAVED ); p += 4; /* dwFlags */
	AVI_WriteLE32( p, avi.segVideoFrames ); p += 4;              /* dwTotalFrames */
	AVI_WriteLE32( p, 0u ); p += 4;                              /* dwInitialFrames */
	AVI_WriteLE32( p, avi.hasAudio ? 2u : 1u ); p += 4;          /* dwStreams */
	AVI_WriteLE32( p, suggestedBufSize ); p += 4;                /* dwSuggestedBufferSize */
	AVI_WriteLE32( p, (uint32_t)avi.width ); p += 4;             /* dwWidth */
	AVI_WriteLE32( p, (uint32_t)avi.height ); p += 4;            /* dwHeight */
	AVI_WriteLE32( p, 0u ); p += 4;                              /* dwReserved[0] */
	AVI_WriteLE32( p, 0u ); p += 4;                              /* dwReserved[1] */
	AVI_WriteLE32( p, 0u ); p += 4;                              /* dwReserved[2] */
	AVI_WriteLE32( p, 0u ); p += 4;                              /* dwReserved[3] */

	/* Video LIST strl (12 + 64 + 48 = 124 bytes) */
	AVI_WriteFourCC( p, "LIST" ); p += 4;
	AVI_WriteLE32( p, 116u ); p += 4;
	AVI_WriteFourCC( p, "strl" ); p += 4;

	/* Video strh (8 + 56 = 64 bytes) */
	AVI_WriteFourCC( p, "strh" ); p += 4;
	AVI_WriteLE32( p, 56u ); p += 4;
	AVI_WriteFourCC( p, "vids" ); p += 4;                                           /* fccType */
	AVI_WriteFourCC( p, ( avi.codec == AVI_CODEC_MJPEG ) ? "MJPG" : "\0\0\0\0" ); p += 4; /* fccHandler */
	AVI_WriteLE32( p, 0u ); p += 4;                                                 /* dwFlags */
	AVI_WriteLE16( p, 0u ); p += 2;                                                 /* wPriority */
	AVI_WriteLE16( p, 0u ); p += 2;                                                 /* wLanguage */
	AVI_WriteLE32( p, 0u ); p += 4;                                                 /* dwInitialFrames */
	AVI_WriteLE32( p, (uint32_t)avi.frameMsec ); p += 4;                            /* dwScale */
	AVI_WriteLE32( p, 1000u ); p += 4;                                              /* dwRate */
	AVI_WriteLE32( p, 0u ); p += 4;                                                 /* dwStart */
	AVI_WriteLE32( p, avi.segVideoFrames ); p += 4;                                 /* dwLength */
	AVI_WriteLE32( p, avi.maxVideoChunkSize ); p += 4;                              /* dwSuggestedBufferSize */
	AVI_WriteLE32( p, 0xFFFFFFFFu ); p += 4;                                        /* dwQuality */
	AVI_WriteLE32( p, 0u ); p += 4;                                                 /* dwSampleSize */
	AVI_WriteLE16( p, 0u ); p += 2;                                                 /* rcFrame.left */
	AVI_WriteLE16( p, 0u ); p += 2;                                                 /* rcFrame.top */
	AVI_WriteLE16( p, (uint16_t)(int16_t)avi.width ); p += 2;                       /* rcFrame.right */
	AVI_WriteLE16( p, (uint16_t)(int16_t)avi.height ); p += 2;                      /* rcFrame.bottom */

	/* Video strf BITMAPINFOHEADER (8 + 40 = 48 bytes) */
	AVI_WriteFourCC( p, "strf" ); p += 4;
	AVI_WriteLE32( p, 40u ); p += 4;
	AVI_WriteLE32( p, 40u ); p += 4;                                                /* biSize */
	AVI_WriteLE32( p, (uint32_t)avi.width ); p += 4;                                /* biWidth */
	AVI_WriteLE32( p, (uint32_t)avi.height ); p += 4;                               /* biHeight */
	AVI_WriteLE16( p, 1u ); p += 2;                                                 /* biPlanes */
	AVI_WriteLE16( p, 24u ); p += 2;                                                /* biBitCount */
	AVI_WriteLE32( p, ( avi.codec == AVI_CODEC_MJPEG ) ? AVI_FOURCC_MJPG : 0u ); p += 4; /* biCompression */
	AVI_WriteLE32( p, biSizeImage ); p += 4;                                        /* biSizeImage */
	AVI_WriteLE32( p, 0u ); p += 4;                                                 /* biXPelsPerMeter */
	AVI_WriteLE32( p, 0u ); p += 4;                                                 /* biYPelsPerMeter */
	AVI_WriteLE32( p, 0u ); p += 4;                                                 /* biClrUsed */
	AVI_WriteLE32( p, 0u ); p += 4;                                                 /* biClrImportant */

	if( avi.hasAudio )
	{
		uint32_t avgBytesPerSec = (uint32_t)avi.audioSampleRate * 4u;

		/* Audio LIST strl (12 + 64 + 26 = 102 bytes) */
		AVI_WriteFourCC( p, "LIST" ); p += 4;
		AVI_WriteLE32( p, 94u ); p += 4;
		AVI_WriteFourCC( p, "strl" ); p += 4;

		/* Audio strh (8 + 56 = 64 bytes) */
		AVI_WriteFourCC( p, "strh" ); p += 4;
		AVI_WriteLE32( p, 56u ); p += 4;
		AVI_WriteFourCC( p, "auds" ); p += 4;                                       /* fccType */
		AVI_WriteFourCC( p, "\0\0\0\0" ); p += 4;                                   /* fccHandler */
		AVI_WriteLE32( p, 0u ); p += 4;                                             /* dwFlags */
		AVI_WriteLE16( p, 0u ); p += 2;                                             /* wPriority */
		AVI_WriteLE16( p, 0u ); p += 2;                                             /* wLanguage */
		AVI_WriteLE32( p, 0u ); p += 4;                                             /* dwInitialFrames */
		AVI_WriteLE32( p, 4u ); p += 4;                                             /* dwScale */
		AVI_WriteLE32( p, avgBytesPerSec ); p += 4;                                 /* dwRate */
		AVI_WriteLE32( p, 0u ); p += 4;                                             /* dwStart */
		AVI_WriteLE32( p, avi.segAudioBytes / 4u ); p += 4;                         /* dwLength */
		AVI_WriteLE32( p, avi.maxAudioChunkSize ); p += 4;                          /* dwSuggestedBufferSize */
		AVI_WriteLE32( p, 0xFFFFFFFFu ); p += 4;                                    /* dwQuality */
		AVI_WriteLE32( p, 4u ); p += 4;                                             /* dwSampleSize */
		AVI_WriteLE16( p, 0u ); p += 2;                                             /* rcFrame.left */
		AVI_WriteLE16( p, 0u ); p += 2;                                             /* rcFrame.top */
		AVI_WriteLE16( p, 0u ); p += 2;                                             /* rcFrame.right */
		AVI_WriteLE16( p, 0u ); p += 2;                                             /* rcFrame.bottom */

		/* Audio strf WAVEFORMATEX (8 + 18 = 26 bytes) */
		AVI_WriteFourCC( p, "strf" ); p += 4;
		AVI_WriteLE32( p, 18u ); p += 4;
		AVI_WriteLE16( p, 1u ); p += 2;                                             /* wFormatTag = WAVE_FORMAT_PCM */
		AVI_WriteLE16( p, 2u ); p += 2;                                             /* nChannels */
		AVI_WriteLE32( p, (uint32_t)avi.audioSampleRate ); p += 4;                  /* nSamplesPerSec */
		AVI_WriteLE32( p, avgBytesPerSec ); p += 4;                                 /* nAvgBytesPerSec */
		AVI_WriteLE16( p, 4u ); p += 2;                                             /* nBlockAlign */
		AVI_WriteLE16( p, 16u ); p += 2;                                            /* wBitsPerSample */
		AVI_WriteLE16( p, 0u ); p += 2;                                             /* cbSize */
	}

	/* LIST movi (12 bytes) */
	AVI_WriteFourCC( p, "LIST" ); p += 4;
	AVI_WriteLE32( p, moviSize ); p += 4;
	AVI_WriteFourCC( p, "movi" ); p += 4;

	return (uint32_t)( p - hdr );
}

static bool AVI_RecordSegmentPath( const char *path )
{
	char *copy;

	if( !avi.pool )
		return false;

	if( avi.segmentPathCount == avi.segmentPathCapacity )
	{
		uint32_t newCap = avi.segmentPathCapacity ? ( avi.segmentPathCapacity * 2u ) : 8u;
		size_t bytes = (size_t)newCap * sizeof( char * );
		char **newPaths;

		if( newCap < avi.segmentPathCount + 1u )
			return false;

		newPaths = avi.segmentPaths
			? (char **)Mem_Realloc( avi.segmentPaths, bytes )
			: (char **)Mem_Alloc( avi.pool, bytes );
		if( !newPaths )
			return false;

		avi.segmentPaths = newPaths;
		avi.segmentPathCapacity = newCap;
	}

	copy = Mem_CopyString( avi.pool, path );
	if( !copy )
		return false;

	avi.segmentPaths[avi.segmentPathCount++] = copy;
	return true;
}

static bool AVI_EnsureIndexCapacity( void )
{
	if( avi.indexCount < avi.indexCapacity )
		return true;

	{
		uint32_t newCap = avi.indexCapacity ? ( avi.indexCapacity * 2u ) : 1024u;
		size_t bytes;
		aviIndexEntry_t *newEntries;

		if( newCap < avi.indexCount + 1u || !avi.pool )
			return false;

		bytes = (size_t)newCap * sizeof( aviIndexEntry_t );
		newEntries = avi.indexEntries
			? (aviIndexEntry_t *)Mem_Realloc( avi.indexEntries, bytes )
			: (aviIndexEntry_t *)Mem_Alloc( avi.pool, bytes );
		if( !newEntries )
			return false;

		avi.indexEntries = newEntries;
		avi.indexCapacity = newCap;
	}

	return true;
}

static bool AVI_OpenSegment( int width, int height )
{
	uint8_t hdr[AVI_HEADER_SIZE_WITH_AUDIO];
	uint32_t builtSize;

	avi.width = width;
	avi.height = height;
	avi.headerSize = avi.hasAudio ? AVI_HEADER_SIZE_WITH_AUDIO : AVI_HEADER_SIZE_VIDEO_ONLY;
	avi.moviFourCCOffset = avi.headerSize - 4u;
	avi.currentFileSize = 0u;
	avi.moviPayloadBytes = 0u;
	avi.segVideoFrames = 0u;
	avi.segAudioBytes = 0u;
	avi.maxVideoChunkSize = 0u;
	avi.maxAudioChunkSize = 0u;
	avi.indexCount = 0u;

	if( avi.segmentIndex == 0 )
		Q_snprintfz( avi.currentPath, sizeof( avi.currentPath ), "%s.avi", avi.basePath );
	else
		Q_snprintfz( avi.currentPath, sizeof( avi.currentPath ), "%s_part%02d.avi", avi.basePath, avi.segmentIndex );

	if( FS_FOpenFile( avi.currentPath, &avi.file, FS_WRITE ) < 0 || avi.file <= 0 )
	{
		Com_Printf( "CL_Avi: failed to open '%s' for writing\n", avi.currentPath );
		avi.file = 0;
		return false;
	}

	builtSize = AVI_BuildHeader( hdr );
	assert( builtSize == avi.headerSize );

	if( FS_Write( hdr, builtSize, avi.file ) != (int)builtSize )
	{
		Com_Printf( "CL_Avi: failed to write header to '%s'\n", avi.currentPath );
		FS_FCloseFile( avi.file );
		avi.file = 0;
		return false;
	}

	avi.currentFileSize = builtSize;

	if( !AVI_RecordSegmentPath( avi.currentPath ) )
	{
		Com_Printf( "CL_Avi: out of memory recording segment path '%s'\n", avi.currentPath );
		FS_FCloseFile( avi.file );
		avi.file = 0;
		return false;
	}

	return true;
}

static bool AVI_FinalizeSegment( void )
{
	uint8_t idxHdr[8];
	uint8_t idxBatch[256 * 16];
	uint8_t hdr[AVI_HEADER_SIZE_WITH_AUDIO];
	uint32_t idx1DataSize;
	uint32_t i;
	uint32_t builtSize;
	bool ok = true;

	if( avi.file <= 0 )
		return true;

	idx1DataSize = avi.indexCount * 16u;
	AVI_WriteFourCC( idxHdr, "idx1" );
	AVI_WriteLE32( idxHdr + 4, idx1DataSize );

	if( FS_Write( idxHdr, sizeof( idxHdr ), avi.file ) != (int)sizeof( idxHdr ) )
	{
		Com_Printf( "CL_Avi: failed to write idx1 header to '%s'\n", avi.currentPath );
		ok = false;
	}
	else
	{
		avi.currentFileSize += (uint32_t)sizeof( idxHdr );

		i = 0;
		while( i < avi.indexCount )
		{
			uint32_t batchCount = avi.indexCount - i;
			uint32_t j;

			if( batchCount > 256u )
				batchCount = 256u;

			for( j = 0; j < batchCount; j++ )
			{
				const aviIndexEntry_t *e = &avi.indexEntries[i + j];
				uint8_t *dst = idxBatch + ( j * 16u );
				AVI_WriteFourCC( dst, e->fourcc );
				AVI_WriteLE32( dst + 4, e->flags );
				AVI_WriteLE32( dst + 8, e->offset );
				AVI_WriteLE32( dst + 12, e->size );
			}

			if( FS_Write( idxBatch, (size_t)batchCount * 16u, avi.file ) != (int)( batchCount * 16u ) )
			{
				Com_Printf( "CL_Avi: failed to write idx1 entries to '%s'\n", avi.currentPath );
				ok = false;
				break;
			}

			avi.currentFileSize += batchCount * 16u;
			i += batchCount;
		}
	}

	FS_Flush( avi.file );

	if( ok )
	{
		if( FS_Seek( avi.file, 0, FS_SEEK_SET ) == 0 )
		{
			builtSize = AVI_BuildHeader( hdr );
			assert( builtSize == avi.headerSize );
			if( FS_Write( hdr, builtSize, avi.file ) != (int)builtSize )
			{
				Com_Printf( "CL_Avi: failed to patch RIFF header on '%s'\n", avi.currentPath );
				ok = false;
			}
		}
		else
		{
			Com_Printf( "CL_Avi: failed to seek to offset 0 on '%s'\n", avi.currentPath );
			ok = false;
		}
	}

	FS_Flush( avi.file );
	FS_FCloseFile( avi.file );
	avi.file = 0;

	avi.totalFrames += avi.segVideoFrames;
	avi.totalBytes += avi.currentFileSize;

	return ok;
}

static bool AVI_RolloverSegment( int newWidth, int newHeight )
{
	if( !AVI_FinalizeSegment() )
		return false;

	avi.segmentIndex++;
	return AVI_OpenSegment( newWidth, newHeight );
}

static bool AVI_WriteChunk( const char *fourcc, const void *data, size_t size, bool isVideo )
{
	static const uint8_t zeroPad = 0;
	uint8_t chunkHdr[8];
	uint64_t paddedSize;
	uint64_t minFreshSegmentSize;
	uint64_t projectedSize;
	uint32_t chunkFileOffset;
	aviIndexEntry_t *entry;

	if( !avi.active || avi.file <= 0 || !data || size == 0 )
		return false;

	if( size > (size_t)INT_MAX )
	{
		Com_Printf( "CL_Avi: chunk exceeds 32-bit size limit, dropping chunk\n" );
		return false;
	}

	paddedSize = (uint64_t)size + ( (uint64_t)size & 1u );
	minFreshSegmentSize = (uint64_t)avi.headerSize + 8u + paddedSize + 8u + 16u;
	if( minFreshSegmentSize > AVI_EFFECTIVE_MAX_SEGMENT_BYTES )
	{
		Com_Printf( "CL_Avi: single chunk (%llu bytes) exceeds max segment budget (%llu bytes), dropping chunk\n",
			(unsigned long long)size, (unsigned long long)AVI_EFFECTIVE_MAX_SEGMENT_BYTES );
		return false;
	}

	projectedSize = (uint64_t)avi.currentFileSize
		+ 8u + paddedSize
		+ 8u + ( (uint64_t)avi.indexCount + 1u ) * 16u;

	if( projectedSize > AVI_EFFECTIVE_MAX_SEGMENT_BYTES )
	{
		if( !AVI_RolloverSegment( avi.width, avi.height ) )
		{
			avi.active = false;
			return false;
		}
	}

	if( !AVI_EnsureIndexCapacity() )
	{
		Com_Printf( "CL_Avi: out of memory growing idx1 table, stopping capture\n" );
		AVI_FinalizeSegment();
		avi.active = false;
		return false;
	}

	chunkFileOffset = avi.currentFileSize;
	AVI_WriteFourCC( chunkHdr, fourcc );
	AVI_WriteLE32( chunkHdr + 4, (uint32_t)size );

	if( FS_Write( chunkHdr, sizeof( chunkHdr ), avi.file ) != (int)sizeof( chunkHdr ) ||
		FS_Write( data, size, avi.file ) != (int)size ||
		( ( size & 1u ) && FS_Write( &zeroPad, 1u, avi.file ) != 1 ) )
	{
		Com_Printf( "CL_Avi: write error on '%s', stopping capture\n", avi.currentPath );
		FS_FCloseFile( avi.file );
		avi.file = 0;
		avi.active = false;
		return false;
	}

	avi.currentFileSize += (uint32_t)( 8u + paddedSize );
	avi.moviPayloadBytes += (uint32_t)( 8u + paddedSize );

	entry = &avi.indexEntries[avi.indexCount++];
	AVI_WriteFourCC( (uint8_t *)entry->fourcc, fourcc );
	entry->flags = AVIIF_KEYFRAME;
	entry->offset = chunkFileOffset - avi.moviFourCCOffset;
	entry->size = (uint32_t)size;

	if( isVideo )
	{
		avi.segVideoFrames++;
		if( (uint32_t)size > avi.maxVideoChunkSize )
			avi.maxVideoChunkSize = (uint32_t)size;
	}
	else
	{
		avi.segAudioBytes += (uint32_t)size;
		if( (uint32_t)size > avi.maxAudioChunkSize )
			avi.maxAudioChunkSize = (uint32_t)size;
	}

	return true;
}

static bool AVI_BufferPendingAudio( const void *data, size_t size )
{
	size_t newSize;

	if( !avi.pool || size > AVI_MAX_PENDING_AUDIO || avi.pendingAudioSize > AVI_MAX_PENDING_AUDIO - size )
	{
		Com_Printf( "CL_Avi: pending audio buffer overflow while awaiting first video frame\n" );
		return false;
	}

	newSize = avi.pendingAudioSize + size;
	if( newSize > avi.pendingAudioCapacity )
	{
		size_t newCap = avi.pendingAudioCapacity ? avi.pendingAudioCapacity : 4096u;
		uint8_t *newBuf;

		while( newCap < newSize )
		{
			if( newCap >= AVI_MAX_PENDING_AUDIO )
			{
				newCap = AVI_MAX_PENDING_AUDIO;
				break;
			}
			newCap *= 2u;
		}
		if( newCap > AVI_MAX_PENDING_AUDIO )
			newCap = AVI_MAX_PENDING_AUDIO;

		newBuf = avi.pendingAudio
			? (uint8_t *)Mem_Realloc( avi.pendingAudio, newCap )
			: (uint8_t *)Mem_Alloc( avi.pool, newCap );
		if( !newBuf )
		{
			Com_Printf( "CL_Avi: out of memory buffering pending audio\n" );
			return false;
		}

		avi.pendingAudio = newBuf;
		avi.pendingAudioCapacity = newCap;
	}

	memcpy( avi.pendingAudio + avi.pendingAudioSize, data, size );
	avi.pendingAudioSize = newSize;
	return true;
}

bool CL_AviBegin( const char *baseName, int width, int height, unsigned frameMsec,
	bool hasVideo, bool hasAudio, int audioSampleRate, aviCodec_t codec )
{
	bool deferredOpen;
	char resolvedBase[sizeof( avi.basePath )];

	if( !hasVideo )
	{
		Com_Printf( "CL_AviBegin: video stream is required for AVI container\n" );
		return false;
	}

	if( frameMsec == 0 )
	{
		Com_Printf( "CL_AviBegin: invalid frameMsec 0\n" );
		return false;
	}

	if( hasAudio && ( audioSampleRate <= 0 || (uint64_t)audioSampleRate * 4u > UINT32_MAX ) )
	{
		Com_Printf( "CL_AviBegin: invalid audioSampleRate %d\n", audioSampleRate );
		return false;
	}

	if( codec != AVI_CODEC_MJPEG && codec != AVI_CODEC_RAW )
	{
		Com_Printf( "CL_AviBegin: invalid codec %d\n", (int)codec );
		return false;
	}

	deferredOpen = ( width == 0 && height == 0 );
	if( !deferredOpen && ( width <= 0 || height <= 0 || width > 32767 || height > 32767 ) )
	{
		Com_Printf( "CL_AviBegin: invalid dimensions %dx%d\n", width, height );
		return false;
	}

	if( !aviMutex )
	{
		aviMutex = QMutex_Create();
		if( !aviMutex )
		{
			Com_Printf( "CL_AviBegin: failed to create mutex\n" );
			return false;
		}
	}

	QMutex_Lock( aviMutex );

	if( avi.active )
	{
		QMutex_Unlock( aviMutex );
		Com_Printf( "CL_AviBegin: capture already active\n" );
		return false;
	}

	if( avi.pool )
		Mem_FreePool( &avi.pool );

	memset( &avi, 0, sizeof( avi ) );

	if( !AVI_ResolveBasePath( baseName, resolvedBase, sizeof( resolvedBase ) ) )
	{
		QMutex_Unlock( aviMutex );
		return false;
	}

	avi.pool = Mem_AllocPool( NULL, "Client AVI" );
	if( !avi.pool )
	{
		QMutex_Unlock( aviMutex );
		Com_Printf( "CL_AviBegin: failed to allocate memory pool\n" );
		return false;
	}

	Q_strncpyz( avi.basePath, resolvedBase, sizeof( avi.basePath ) );
	avi.hasVideo = hasVideo;
	avi.hasAudio = hasAudio;
	avi.codec = codec;
	avi.frameMsec = frameMsec;
	avi.audioSampleRate = hasAudio ? audioSampleRate : 0;
	avi.segmentIndex = 0;

	if( deferredOpen )
	{
		avi.width = 0;
		avi.height = 0;
		avi.pendingOpen = true;
		avi.active = true;
		QMutex_Unlock( aviMutex );
		return true;
	}

	if( !AVI_OpenSegment( width, height ) )
	{
		Mem_FreePool( &avi.pool );
		memset( &avi, 0, sizeof( avi ) );
		QMutex_Unlock( aviMutex );
		return false;
	}

	avi.pendingOpen = false;
	avi.active = true;

	QMutex_Unlock( aviMutex );
	return true;
}

void CL_AviWriteVideoFrame( const uint8_t *data, size_t size, int width, int height )
{
	if( !aviMutex || !data || size == 0 )
		return;

	if( width <= 0 || height <= 0 || width > 32767 || height > 32767 )
	{
		Com_Printf( "CL_AviWriteVideoFrame: rejecting invalid dimensions %dx%d\n", width, height );
		return;
	}

	QMutex_Lock( aviMutex );

	if( !avi.active || !avi.hasVideo )
	{
		QMutex_Unlock( aviMutex );
		return;
	}

	if( avi.pendingOpen )
	{
		if( !AVI_OpenSegment( width, height ) )
		{
			if( avi.pendingAudio )
			{
				Mem_Free( avi.pendingAudio );
				avi.pendingAudio = NULL;
				avi.pendingAudioSize = 0;
				avi.pendingAudioCapacity = 0;
			}
			avi.pendingOpen = false;
			avi.active = false;
			QMutex_Unlock( aviMutex );
			return;
		}

		avi.pendingOpen = false;

		if( AVI_WriteChunk( "00dc", data, size, true ) && avi.pendingAudio && avi.pendingAudioSize > 0 )
			AVI_WriteChunk( "01wb", avi.pendingAudio, avi.pendingAudioSize, false );

		if( avi.pendingAudio )
		{
			Mem_Free( avi.pendingAudio );
			avi.pendingAudio = NULL;
			avi.pendingAudioSize = 0;
			avi.pendingAudioCapacity = 0;
		}

		QMutex_Unlock( aviMutex );
		return;
	}

	if( width != avi.width || height != avi.height )
	{
		Com_Printf( "CL_AviWriteVideoFrame: dimensions changed from %dx%d to %dx%d; rolling over segment\n",
			avi.width, avi.height, width, height );
		if( !AVI_RolloverSegment( width, height ) )
		{
			avi.active = false;
			QMutex_Unlock( aviMutex );
			return;
		}
	}

	AVI_WriteChunk( "00dc", data, size, true );

	QMutex_Unlock( aviMutex );
}

void CL_AviWriteAudioData( const void *data, size_t size )
{
	if( !aviMutex || !data || size == 0 )
		return;

	QMutex_Lock( aviMutex );

	if( !avi.active || !avi.hasAudio )
	{
		QMutex_Unlock( aviMutex );
		return;
	}

	if( avi.pendingOpen )
	{
		AVI_BufferPendingAudio( data, size );
		QMutex_Unlock( aviMutex );
		return;
	}

	AVI_WriteChunk( "01wb", data, size, false );

	QMutex_Unlock( aviMutex );
}

void CL_AviEnd( void )
{
	uint32_t i;

	if( !aviMutex )
		return;

	QMutex_Lock( aviMutex );

	if( avi.file > 0 )
		AVI_FinalizeSegment();

	if( avi.segmentPathCount > 0 )
	{
		double durationSec = (double)avi.totalFrames * (double)avi.frameMsec / 1000.0;
		Com_Printf( "AVI capture finished: %llu frames (%.2fs), %llu bytes across %u segment(s):\n",
			(unsigned long long)avi.totalFrames, durationSec,
			(unsigned long long)avi.totalBytes, avi.segmentPathCount );
		for( i = 0; i < avi.segmentPathCount; i++ )
			Com_Printf( "  %s\n", avi.segmentPaths[i] );
	}

	if( avi.pool )
		Mem_FreePool( &avi.pool );

	memset( &avi, 0, sizeof( avi ) );

	QMutex_Unlock( aviMutex );
}

bool CL_AviIsActive( void )
{
	bool active;

	if( !aviMutex )
		return false;

	QMutex_Lock( aviMutex );
	active = avi.active;
	QMutex_Unlock( aviMutex );
	return active;
}
