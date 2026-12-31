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

#include "r_image.h"
#include "r_imagelib.h"
#include "r_local.h"

#include "r_texture_buf.h"
#include "r_texture_format.h"

#include "../gameshared/q_arch.h"
#include "r_texture_buffer_load.h"

#include "r_ktx_loader.h"
#include "ri_resource_upload.h"

#include "ri_format.h"
#include "ri_renderer.h"
#include "ri_types.h"
#include "ri_vk.h"
#include "ri_d3d12.h"
#include "ri_mtl.h"

#include "../qalgo/hash.h"
#include "stb_ds.h"
#include "stb_image.h"
#include <qstr.h>
#include "qgl_types.h"

#include "tracy/TracyC.h"

#define MAX_GLIMAGES 8192
#define IMAGES_HASH_SIZE 64
// The sampler-affecting IT_ flags collapse to a small, enumerable set of configurations, so the
// cache is a dense array indexed directly by that category (R_SamplerCategory) instead of a probing
// hash table. 4 filter branches x IT_CLAMP x (IT_DEPTH && IT_DEPTHCOMPARE) = 16 categories.
#define IMAGE_SAMPLER_CACHE_SIZE 16

static struct RISampler_s samplerCache[IMAGE_SAMPLER_CACHE_SIZE] = { 0 };
static hash_t samplerConfigHash[IMAGE_SAMPLER_CACHE_SIZE] = { 0 };
static uint64_t samplerCookieGen = 0;

typedef struct {
	int ctx;
	int side;
} loaderCbInfo_t;

static struct image_s images[MAX_GLIMAGES];
static struct image_s images_hash_headnode[IMAGES_HASH_SIZE], *free_images;
static qmutex_t *r_imagesLock;
static mempool_t *r_imagesPool;

enum ImageFilter {
	IMAGE_FILTER_NEAREST,
	IMAGE_FILTER_LINEAR,
};

static int defaultFilterMin = IMAGE_FILTER_LINEAR;
static int defaultFilterMag = IMAGE_FILTER_LINEAR;
static int defaultFilterMipMap = IMAGE_FILTER_LINEAR;
static bool defaultMipMapped = true;
static int defaultAnisotropicFilter = 1;

#define MAX_MIP_SAMPLES 16

static void __FreeImage( struct image_s *image );
static void __R_CopyTextureDataTexture( struct image_s *image, int layer, int mipOffset, int x, int y, int w, int h, enum RI_Format_e srcFormat, uint8_t *data, size_t srcRowPitch, uint32_t postState );
static enum RI_Format_e __R_GetImageFormat( struct image_s *image );
static uint16_t __R_calculateMipMapLevel( int flags, int width, int height, uint32_t minMipSize );
#if ( DEVICE_IMPL_MTL || DEVICE_IMPL_D3D12 )
static void __R_CreateNativeTexture( struct image_s *image, enum RI_Format_e destFormat, uint32_t mipLevels, int width, int height );
#endif

// image data is attached to the buffer
static void __FreeGPUImageData( struct image_s *image )
{
	// Deferred: in-flight frames may still reference the texture.
	RIDeferFreeTexture( &RI_ACTIVE_FRAMESET()->freeList, &image->handle, &image->view );
	memset( &image->binding, 0, sizeof( struct RIDescriptor_s ) );
}

// Collapse the sampler-affecting IT_ flags to a dense category in [0, IMAGE_SAMPLER_CACHE_SIZE).
// The filter branch (2 bits) is mutually exclusive; IT_CLAMP and the depth-compare pair add a bit each.
// Backend-neutral: both the VK and Metal sampler caches key on this.
static unsigned R_SamplerCategory( int flags )
{
	unsigned filter; // 0 = IT_NOFILTERING, 1 = IT_DEPTH, 2 = mipmapped, 3 = IT_NOMIPMAP
	if( flags & IT_NOFILTERING )
		filter = 0;
	else if( flags & IT_DEPTH )
		filter = 1;
	else if( !( flags & IT_NOMIPMAP ) )
		filter = 2;
	else
		filter = 3;
	const unsigned clamp = ( flags & IT_CLAMP ) ? 1u : 0u;
	const unsigned compare = ( ( flags & IT_DEPTH ) && ( flags & IT_DEPTHCOMPARE ) ) ? 1u : 0u;
	return filter | ( clamp << 2 ) | ( compare << 3 );
}

struct RISampler_s *R_ResolveSamplerDescriptor( int flags )
{
	const unsigned cat = R_SamplerCategory( flags );
	struct RISampler_s *slot = &samplerCache[cat];

	const unsigned filter = cat & 0x3u;
	const bool clamp = ( cat >> 2 ) & 0x1u;
	const bool compare = ( cat >> 3 ) & 0x1u;

	// Hash an explicit, padding-free key (never raw backend create structs, whose padding bytes can
	// contain stack garbage). Only fold global filter/anisotropy state into category 2 (mipmapped)
	// so static categories stay immutable.
	const struct {
		uint32_t cat;
		int32_t fmin;
		int32_t fmag;
		int32_t fmip;
		int32_t mipMapped;
		int32_t aniso;
	} key = {
		cat,
		( filter == 2 ) ? defaultFilterMin : 0,
		( filter == 2 ) ? defaultFilterMag : 0,
		( filter == 2 ) ? defaultFilterMipMap : 0,
		( filter == 2 ) ? ( defaultMipMapped ? 1 : 0 ) : 0,
		( filter == 2 && defaultMipMapped ) ? max( 1, defaultAnisotropicFilter ) : 1,
	};
	hash_t configHash = hash_data( HASH_INITIAL_VALUE, &key, sizeof( key ) );
	if( !configHash )
		configHash = 1;

	if( samplerConfigHash[cat] != configHash || !IsRISamplerValid( slot ) ) {
		// Retire the previous handle through the frame free list so it is destroyed once the GPU is
		// done with it (and at device shutdown) instead of leaking. Assign a monotonic instance cookie
		// (distinct from configHash) so toggling a cvar back (e.g. 1 -> 8 -> 1) never cache-hits a
		// descriptor cache entry referencing the retired/destroyed sampler.
		RIDeferFreeSampler( &RI_ACTIVE_FRAMESET()->freeList, slot );

#if ( DEVICE_IMPL_VULKAN )
		if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
			VkSamplerCreateInfo info;
			memset( &info, 0, sizeof( info ) );
			info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
			switch( filter ) {
				case 0: // IT_NOFILTERING
					info.minFilter = VK_FILTER_NEAREST;
					info.magFilter = VK_FILTER_NEAREST;
					info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
					info.maxLod = 0.0f;
					info.anisotropyEnable = VK_FALSE;
					info.maxAnisotropy = 1.0f;
					break;
				case 1: // IT_DEPTH
					info.minFilter = VK_FILTER_LINEAR;
					info.magFilter = VK_FILTER_LINEAR;
					info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
					info.maxLod = 0.0f;
					info.anisotropyEnable = VK_FALSE;
					info.maxAnisotropy = 1.0f;
					break;
				case 2: { // mipmapped, uses the default filter preset
					const VkFilter filterMapping[] = { [IMAGE_FILTER_LINEAR] = VK_FILTER_LINEAR, [IMAGE_FILTER_NEAREST] = VK_FILTER_NEAREST };
					const VkSamplerMipmapMode mapMapFilterMapping[] = { [IMAGE_FILTER_LINEAR] = VK_SAMPLER_MIPMAP_MODE_LINEAR, [IMAGE_FILTER_NEAREST] = VK_SAMPLER_MIPMAP_MODE_NEAREST };
					info.minFilter = filterMapping[defaultFilterMin];
					info.magFilter = filterMapping[defaultFilterMag];
					info.mipmapMode = mapMapFilterMapping[defaultFilterMipMap];
					info.maxLod = defaultMipMapped ? VK_LOD_CLAMP_NONE : 0.0f;
					info.maxAnisotropy = (float)( defaultMipMapped ? max( 1, defaultAnisotropicFilter ) : 1 );
					info.anisotropyEnable = ( defaultMipMapped && defaultAnisotropicFilter > 1 ) ? VK_TRUE : VK_FALSE;
					break;
				}
				default: // 3: IT_NOMIPMAP
					info.minFilter = VK_FILTER_LINEAR;
					info.magFilter = VK_FILTER_LINEAR;
					info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
					info.maxLod = 0.0f;
					info.anisotropyEnable = VK_FALSE;
					info.maxAnisotropy = 1.0f;
					break;
			}

			if( clamp ) {
				info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
				info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
				info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
			}
			if( compare ) {
				info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
				info.compareEnable = VK_TRUE;
			}

			VK_WrapResult( vkCreateSampler( rsh.device.vk.device, &info, NULL, &slot->vk.sampler ) );
		}
#endif
#if ( DEVICE_IMPL_MTL )
		if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
			struct mtlc_sampler_descriptor sd = mtlc_sampler_descriptor_init();
			// Every sampler here can end up encoded into a descriptor set's argument buffer, and one
			// created without this has no handle to encode -- Metal validation rejects the encode.
			mtlc_sampler_descriptor_set_support_argument_buffers( sd, true );
			enum mtlc_sampler_min_mag_filter minF = MTLC_SAMPLER_MIN_MAG_FILTER_LINEAR;
			enum mtlc_sampler_min_mag_filter magF = MTLC_SAMPLER_MIN_MAG_FILTER_LINEAR;
			enum mtlc_sampler_mip_filter mipF = MTLC_SAMPLER_MIP_FILTER_NEAREST;
			if( filter == 0 ) { // IT_NOFILTERING
				minF = MTLC_SAMPLER_MIN_MAG_FILTER_NEAREST;
				magF = MTLC_SAMPLER_MIN_MAG_FILTER_NEAREST;
				mipF = MTLC_SAMPLER_MIP_FILTER_NEAREST;
			} else if( filter == 2 ) { // mipmapped: honour the user's GL_* filter preset
				minF = ( defaultFilterMin == IMAGE_FILTER_NEAREST ) ? MTLC_SAMPLER_MIN_MAG_FILTER_NEAREST : MTLC_SAMPLER_MIN_MAG_FILTER_LINEAR;
				magF = ( defaultFilterMag == IMAGE_FILTER_NEAREST ) ? MTLC_SAMPLER_MIN_MAG_FILTER_NEAREST : MTLC_SAMPLER_MIN_MAG_FILTER_LINEAR;
				mipF = ( defaultFilterMipMap == IMAGE_FILTER_NEAREST ) ? MTLC_SAMPLER_MIP_FILTER_NEAREST : MTLC_SAMPLER_MIP_FILTER_LINEAR;
			}
			mtlc_sampler_descriptor_set_min_filter( sd, minF );
			mtlc_sampler_descriptor_set_mag_filter( sd, magF );
			mtlc_sampler_descriptor_set_mip_filter( sd, mipF );
			const enum mtlc_sampler_address_mode addr = clamp ? MTLC_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : MTLC_SAMPLER_ADDRESS_MODE_REPEAT;
			mtlc_sampler_descriptor_set_address_mode_s( sd, addr );
			mtlc_sampler_descriptor_set_address_mode_t( sd, addr );
			mtlc_sampler_descriptor_set_address_mode_r( sd, addr );
			if( filter == 2 ) {
				const mtlc_uinteger aniso = (mtlc_uinteger)( defaultMipMapped ? max( 1, defaultAnisotropicFilter ) : 1 );
				mtlc_sampler_descriptor_set_max_anisotropy( sd, aniso );
				mtlc_sampler_descriptor_set_lod_max_clamp( sd, defaultMipMapped ? 16.0f : 0.0f );
			} else {
				mtlc_sampler_descriptor_set_max_anisotropy( sd, 1 );
				mtlc_sampler_descriptor_set_lod_max_clamp( sd, 0.0f );
			}
			if( compare )
				mtlc_sampler_descriptor_set_compare_function( sd, MTLC_COMPARE_FUNCTION_LESS_EQUAL );

			struct mtlc_sampler_state st = mtlc_device_new_sampler_state( rsh.device.mtl.device, sd );
			mtlc_sampler_descriptor_release( sd );
			slot->mtl.sampler = st.obj;
		}
#endif
#if ( DEVICE_IMPL_D3D12 )
		if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
			struct RID3D12SamplerDesc_s desc = { 0 };
			desc.clamp = clamp;
			desc.compareLessEqual = compare;
			if( filter == 0 ) { // IT_NOFILTERING
				desc.nearestMin = true;
				desc.nearestMag = true;
				desc.nearestMip = true;
				desc.maxLod = 0.0f;
				desc.maxAnisotropy = 1.0f;
			} else if( filter == 2 ) { // mipmapped, uses the default filter preset
				desc.nearestMin = ( defaultFilterMin == IMAGE_FILTER_NEAREST );
				desc.nearestMag = ( defaultFilterMag == IMAGE_FILTER_NEAREST );
				desc.nearestMip = ( defaultFilterMipMap == IMAGE_FILTER_NEAREST );
				desc.maxLod = defaultMipMapped ? 16.0f : 0.0f;
				desc.maxAnisotropy = (float)( defaultMipMapped ? max( 1, defaultAnisotropicFilter ) : 1 );
			} else { // 1: IT_DEPTH, 3: IT_NOMIPMAP
				desc.nearestMin = false;
				desc.nearestMag = false;
				desc.nearestMip = true;
				desc.maxLod = 0.0f;
				desc.maxAnisotropy = 1.0f;
			}
			if( RI_D3D12_InitSampler( &rsh.device, &desc, slot ) != RI_SUCCESS )
				ri.Com_Error( ERR_FATAL, "D3D12: could not create a sampler" );
		}
#endif
		samplerConfigHash[cat] = configHash;
		slot->cookie = ++samplerCookieGen;
	}
	return slot;
}

static void __RefreshSamplerDescriptors()
{
	image_t *glt;
	size_t i;
	for( i = 0, glt = images; i < MAX_GLIMAGES; i++, glt++ ) {
		if( RI_IsEmptyDescriptor( &glt->binding ) ) {
			continue;
		}
		glt->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( glt->flags ) );
	}
	if( !RI_IsEmptyDescriptor( &rsh.postProcessingSampler ) ) {
		rsh.postProcessingSampler = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( IT_NOMIPMAP | IT_CLAMP ) );
	}
	if( !RI_IsEmptyDescriptor( &rsh.shadowSamplerDescriptor ) ) {
		rsh.shadowSamplerDescriptor = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( IT_DEPTHCOMPARE | IT_SPECIAL | IT_DEPTH ) );
	}
}

void R_TextureMode( char *string )
{
	static struct {
		char *name;
		int min, mag, mip;
		bool mipMapped;
	} modes[] = { { "GL_NEAREST", IMAGE_FILTER_NEAREST, IMAGE_FILTER_NEAREST, IMAGE_FILTER_NEAREST, false },
				  { "GL_LINEAR", IMAGE_FILTER_LINEAR, IMAGE_FILTER_LINEAR, IMAGE_FILTER_NEAREST, false },
				  { "GL_NEAREST_MIPMAP_NEAREST", IMAGE_FILTER_NEAREST, IMAGE_FILTER_NEAREST, IMAGE_FILTER_NEAREST, true },
				  { "GL_LINEAR_MIPMAP_NEAREST", IMAGE_FILTER_LINEAR, IMAGE_FILTER_LINEAR, IMAGE_FILTER_NEAREST, true },
				  { "GL_NEAREST_MIPMAP_LINEAR", IMAGE_FILTER_NEAREST, IMAGE_FILTER_NEAREST, IMAGE_FILTER_LINEAR, true },
				  { "GL_LINEAR_MIPMAP_LINEAR", IMAGE_FILTER_LINEAR, IMAGE_FILTER_LINEAR, IMAGE_FILTER_LINEAR, true } };

	size_t i = 0;
	for( i = 0; i < Q_ARRAY_COUNT( modes ); i++ ) {
		if( !Q_stricmp( modes[i].name, string ) )
			break;
	}

	if( i == Q_ARRAY_COUNT( modes ) ) {
		Com_Printf( "R_TextureMode: bad filter name\n" );
		return;
	}

	defaultFilterMin = modes[i].min;
	defaultFilterMag = modes[i].mag;
	defaultFilterMipMap = modes[i].mip;
	defaultMipMapped = modes[i].mipMapped;
	__RefreshSamplerDescriptors();
}

void R_AnisotropicFilter( int value )
{
	const int maxAniso = max( 1, (int)rsh.device.physicalAdapter.samplerAnisotropyMax );
	defaultAnisotropicFilter = bound( 1, value, maxAniso );
	__RefreshSamplerDescriptors();
}

/*
 * R_PrintImageList
 */
void R_PrintImageList( const char *mask, bool ( *filter )( const char *mask, const char *value ) )
{
	int i, bpp, bytes;
	int numImages;
	image_t *image;
	double texels = 0, add, total_bytes = 0;

	Com_Printf( "------------------\n" );

	numImages = 0;
	for( i = 0, image = images; i < MAX_GLIMAGES; i++, image++ ) {
		if( !RI_IsEmptyDescriptor( &image->binding ) ) {
			continue;
		}
		if( !image->width || !image->height || !image->layers ) {
			continue;
		}
		if( filter && !filter( mask, image->name.buf ) ) {
			continue;
		}
		if( !image->loaded || image->missing ) {
			continue;
		}
		assert( ( image->flags & ( IT_FRAMEBUFFER | IT_DEPTHRB | IT_DEPTH ) ) == 0 );

		add = image->width * image->height * image->layers;
		if( !( image->flags & ( IT_DEPTH | IT_NOFILTERING | IT_NOMIPMAP ) ) )
			add = (unsigned)floor( add / 0.75 );
		if( image->flags & IT_CUBEMAP )
			add *= 6;
		texels += add;

		bpp = image->samples;
		bytes = add * bpp;
		total_bytes += bytes;

		Com_Printf( " %iW x %iH", image->width, image->height );
		if( image->layers > 1 )
			Com_Printf( " x %iL", image->layers );
		Com_Printf( " x %iBPP: %s%s%s %.1f KB\n", bpp, image->name, image->extension, ( ( image->flags & ( IT_NOMIPMAP | IT_NOFILTERING ) ) ? "" : " (mip)" ), bytes / 1024.0 );

		numImages++;
	}

	Com_Printf( "Total texels count (counting mipmaps, approx): %.0f\n", texels );
	Com_Printf( "%i RGBA images, totalling %.3f megabytes\n", numImages, total_bytes / 1048576.0 );
}

/*
=================================================================

TEMPORARY IMAGE BUFFERS

=================================================================
*/

enum {
	TEXTURE_LOADING_BUF0,
	TEXTURE_LOADING_BUF1,
	TEXTURE_LOADING_BUF2,
	TEXTURE_LOADING_BUF3,
	TEXTURE_LOADING_BUF4,
	TEXTURE_LOADING_BUF5,
	TEXTURE_RESAMPLING_BUF0,
	TEXTURE_RESAMPLING_BUF1,
	TEXTURE_RESAMPLING_BUF2,
	TEXTURE_RESAMPLING_BUF3,
	TEXTURE_RESAMPLING_BUF4,
	TEXTURE_RESAMPLING_BUF5,
	TEXTURE_LINE_BUF,
	TEXTURE_CUT_BUF,
	TEXTURE_FLIPPING_BUF0,
	TEXTURE_FLIPPING_BUF1,
	TEXTURE_FLIPPING_BUF2,
	TEXTURE_FLIPPING_BUF3,
	TEXTURE_FLIPPING_BUF4,
	TEXTURE_FLIPPING_BUF5,

	NUM_IMAGE_BUFFERS
};

static uint8_t *r_imageBuffers[NUM_QGL_CONTEXTS][NUM_IMAGE_BUFFERS];
static size_t r_imageBufSize[NUM_QGL_CONTEXTS][NUM_IMAGE_BUFFERS];

#define R_PrepareImageBuffer( ctx, buffer, size ) _R_PrepareImageBuffer( ctx, buffer, size, __FILE__, __LINE__ )

/*
 * R_PrepareImageBuffer
 */
static uint8_t *_R_PrepareImageBuffer( int ctx, int buffer, size_t size, const char *filename, int fileline )
{
	if( r_imageBufSize[ctx][buffer] < size ) {
		r_imageBufSize[ctx][buffer] = size;
		if( r_imageBuffers[ctx][buffer] )
			Q_Free( r_imageBuffers[ctx][buffer] );
		r_imageBuffers[ctx][buffer] = Q_Malloc( size );
		Q_LinkToPool( r_imageBuffers[ctx][buffer], r_imagesPool );
	}

	memset( r_imageBuffers[ctx][buffer], 255, size );

	return r_imageBuffers[ctx][buffer];
}

/*
 * R_FreeImageBuffers
 */
void R_FreeImageBuffers( void )
{
	int i, j;

	for( i = 0; i < NUM_QGL_CONTEXTS; i++ )
		for( j = 0; j < NUM_IMAGE_BUFFERS; j++ ) {
			if( r_imageBuffers[i][j] ) {
				Q_Free( r_imageBuffers[i][j] );
				r_imageBuffers[i][j] = NULL;
			}
			r_imageBufSize[i][j] = 0;
		}
}

/*
 * R_AllocImageBufferCb
 */
static uint8_t *_R_AllocImageBufferCb( void *ptr, size_t size, const char *filename, int linenum )
{
	loaderCbInfo_t *cbinfo = ptr;
	return _R_PrepareImageBuffer( cbinfo->ctx, cbinfo->side, size, filename, linenum );
}

static void __R_stbi_free_image( void *p )
{
	stbi_uc *img = (stbi_uc *)p;
	stbi_image_free( img );
}

// TODO: replace r_texture_buffer_load.h has a replacment
static bool __R_ReadImageFromDisk_stbi( char *filename, struct texture_buf_s *buffer )
{
	uint8_t *data;
	size_t size = R_LoadFile( filename, (void **)&data );
	if( data == NULL ) {
		ri.Com_Printf( S_COLOR_YELLOW "can't resolve file: %s", filename );
		return false;
	}

	struct texture_buf_desc_s desc = {
		.alignment = 1,
	};

	int channelCount = 0;
	int w;
	int h;
	stbi_uc *stbiBuffer = stbi_load_from_memory( data, size, &w, &h, &channelCount, 0 );
	desc.width = w;
	desc.height = h;
	switch( channelCount ) {
		case 1:
			desc.def = R_BaseFormatDef( R_FORMAT_A8_UNORM );
			break;
		case 2:
			desc.def = R_BaseFormatDef( R_FORMAT_L8_A8_UNORM );
			break;
		case 3:
			desc.def = R_BaseFormatDef( R_FORMAT_RGB8_UNORM );
			break;
		case 4:
			desc.def = R_BaseFormatDef( R_FORMAT_RGBA8_UNORM );
			break;
		default:
			stbi_image_free( stbiBuffer );
			ri.Com_Printf( S_COLOR_YELLOW "unhandled channel count: %d", channelCount );
			return false;
	}
	R_FreeFile( data );
	const int res = T_AliasTextureBuf_Free( buffer, &desc, stbiBuffer, 0, stbiBuffer, __R_stbi_free_image );
	assert( res == TEXTURE_BUF_SUCCESS );
	return true;
}

/*
 * R_FlipTexture
 */
static void R_FlipTexture( const uint8_t *in, uint8_t *out, int width, int height, int samples, bool flipx, bool flipy, bool flipdiagonal )
{
	int i, x, y;
	const uint8_t *p, *line;
	int row_inc = ( flipy ? -samples : samples ) * width, col_inc = ( flipx ? -samples : samples );
	int row_ofs = ( flipy ? ( height - 1 ) * width * samples : 0 ), col_ofs = ( flipx ? ( width - 1 ) * samples : 0 );

	if( !in )
		return;

	if( flipdiagonal ) {
		for( x = 0, line = in + col_ofs; x < width; x++, line += col_inc )
			for( y = 0, p = line + row_ofs; y < height; y++, p += row_inc, out += samples )
				for( i = 0; i < samples; i++ )
					out[i] = p[i];
	} else {
		for( y = 0, line = in + row_ofs; y < height; y++, line += row_inc )
			for( x = 0, p = line + col_ofs; x < width; x++, p += col_inc, out += samples )
				for( i = 0; i < samples; i++ )
					out[i] = p[i];
	}
}

/*
 * R_ResampleTexture
 */
static void R_ResampleTexture( int ctx, const uint8_t *in, int inwidth, int inheight, uint8_t *out, int outwidth, int outheight, int samples, int alignment )
{
	int i, j, k;
	int inwidthS, outwidthS;
	unsigned int frac, fracstep;
	const uint8_t *inrow, *inrow2, *pix1, *pix2, *pix3, *pix4;
	unsigned *p1, *p2;
	uint8_t *opix;

	if( inwidth == outwidth && inheight == outheight ) {
		memcpy( out, in, inheight * ALIGN( inwidth * samples, alignment ) );
		return;
	}

	p1 = (unsigned *)R_PrepareImageBuffer( ctx, TEXTURE_LINE_BUF, outwidth * sizeof( *p1 ) * 2 );
	p2 = p1 + outwidth;

	fracstep = inwidth * 0x10000 / outwidth;

	frac = fracstep >> 2;
	for( i = 0; i < outwidth; i++ ) {
		p1[i] = samples * ( frac >> 16 );
		frac += fracstep;
	}

	frac = 3 * ( fracstep >> 2 );
	for( i = 0; i < outwidth; i++ ) {
		p2[i] = samples * ( frac >> 16 );
		frac += fracstep;
	}

	inwidthS = ALIGN( inwidth * samples, alignment );
	outwidthS = ALIGN( outwidth * samples, alignment );
	for( i = 0; i < outheight; i++, out += outwidthS ) {
		inrow = in + inwidthS * (int)( ( i + 0.25 ) * inheight / outheight );
		inrow2 = in + inwidthS * (int)( ( i + 0.75 ) * inheight / outheight );
		for( j = 0; j < outwidth; j++ ) {
			pix1 = inrow + p1[j];
			pix2 = inrow + p2[j];
			pix3 = inrow2 + p1[j];
			pix4 = inrow2 + p2[j];
			opix = out + j * samples;

			for( k = 0; k < samples; k++ )
				opix[k] = ( pix1[k] + pix2[k] + pix3[k] + pix4[k] ) >> 2;
		}
	}
}

/*
 * R_ResampleTexture16
 *
 * Assumes 16-bit unpack alignment
 */
static void R_ResampleTexture16( int ctx, const unsigned short *in, int inwidth, int inheight, unsigned short *out, int outwidth, int outheight, int rMask, int gMask, int bMask, int aMask )
{
	int i, j;
	int inwidthA, outwidthA;
	unsigned int frac, fracstep;
	const unsigned short *inrow, *inrow2, *pix1, *pix2, *pix3, *pix4;
	unsigned *p1, *p2;
	unsigned short *opix;

	if( inwidth == outwidth && inheight == outheight ) {
		memcpy( out, in, inheight * ALIGN( inwidth * sizeof( unsigned short ), 4 ) );
		return;
	}

	p1 = (unsigned *)R_PrepareImageBuffer( ctx, TEXTURE_LINE_BUF, outwidth * sizeof( *p1 ) * 2 );
	p2 = p1 + outwidth;

	fracstep = inwidth * 0x10000 / outwidth;

	frac = fracstep >> 2;
	for( i = 0; i < outwidth; i++ ) {
		p1[i] = frac >> 16;
		frac += fracstep;
	}

	frac = 3 * ( fracstep >> 2 );
	for( i = 0; i < outwidth; i++ ) {
		p2[i] = frac >> 16;
		frac += fracstep;
	}

	inwidthA = ALIGN( inwidth, 2 );
	outwidthA = ALIGN( outwidth, 2 );
	for( i = 0; i < outheight; i++, out += outwidthA ) {
		inrow = in + inwidthA * (int)( ( i + 0.25 ) * inheight / outheight );
		inrow2 = in + inwidthA * (int)( ( i + 0.75 ) * inheight / outheight );
		for( j = 0; j < outwidth; j++ ) {
			pix1 = inrow + p1[j];
			pix2 = inrow + p2[j];
			pix3 = inrow2 + p1[j];
			pix4 = inrow2 + p2[j];
			opix = out + j;

			*opix = ( ( ( ( *pix1 & rMask ) + ( *pix2 & rMask ) + ( *pix3 & rMask ) + ( *pix4 & rMask ) ) >> 2 ) & rMask ) |
					( ( ( ( *pix1 & gMask ) + ( *pix2 & gMask ) + ( *pix3 & gMask ) + ( *pix4 & gMask ) ) >> 2 ) & gMask ) |
					( ( ( ( *pix1 & bMask ) + ( *pix2 & bMask ) + ( *pix3 & bMask ) + ( *pix4 & bMask ) ) >> 2 ) & bMask ) |
					( ( ( ( *pix1 & aMask ) + ( *pix2 & aMask ) + ( *pix3 & aMask ) + ( *pix4 & aMask ) ) >> 2 ) & aMask );
		}
	}
}

/*
 * R_MipMap
 *
 * Operates in place, quartering the size of the texture
 */
static void R_MipMap( uint8_t *in, int width, int height, int samples, int alignment )
{
	int i, j, k;
	int instride = ALIGN( width * samples, alignment );
	int outwidth, outheight, outpadding;
	uint8_t *out = in;
	uint8_t *next;
	int inofs;

	outwidth = width >> 1;
	outheight = height >> 1;
	if( !outwidth )
		outwidth = 1;
	if( !outheight )
		outheight = 1;
	outpadding = ALIGN( outwidth * samples, alignment ) - outwidth * samples;

	for( i = 0; i < outheight; i++, in += instride * 2, out += outpadding ) {
		next = ( ( ( i << 1 ) + 1 ) < height ) ? ( in + instride ) : in;
		for( j = 0, inofs = 0; j < outwidth; j++, inofs += samples ) {
			if( ( ( j << 1 ) + 1 ) < width ) {
				for( k = 0; k < samples; ++k, ++inofs )
					*( out++ ) = ( in[inofs] + in[inofs + samples] + next[inofs] + next[inofs + samples] ) >> 2;
			} else {
				for( k = 0; k < samples; ++k, ++inofs )
					*( out++ ) = ( in[inofs] + next[inofs] ) >> 1;
			}
		}
	}
}

/*
 * R_MipMap16
 *
 * Operates in place, quartering the size of the 16-bit texture, assumes unpack alignment of 4
 */
static void R_MipMap16( unsigned short *in, int width, int height, int rMask, int gMask, int bMask, int aMask )
{
	int i, j;
	int instride = ALIGN( width, 2 );
	int outwidth, outheight, outpadding;
	unsigned short *out = in;
	unsigned short *next;
	int col, p[4];

	outwidth = width >> 1;
	outheight = height >> 1;
	if( !outwidth )
		outwidth = 1;
	if( !outheight )
		outheight = 1;
	outpadding = outwidth & 1;

	for( i = 0; i < outheight; i++, in += instride * 2, out += outpadding ) {
		next = ( ( ( i << 1 ) + 1 ) < height ) ? ( in + instride ) : in;
		for( j = 0; j < outwidth; j++ ) {
			col = j << 1;
			p[0] = in[col];
			p[1] = next[col];
			if( ( col + 1 ) < width ) {
				p[2] = in[col + 1];
				p[3] = next[col + 1];
				*( out++ ) = ( ( ( ( p[0] & rMask ) + ( p[1] & rMask ) + ( p[2] & rMask ) + ( p[3] & rMask ) ) >> 2 ) & rMask ) |
							 ( ( ( ( p[0] & gMask ) + ( p[1] & gMask ) + ( p[2] & gMask ) + ( p[3] & gMask ) ) >> 2 ) & gMask ) |
							 ( ( ( ( p[0] & bMask ) + ( p[1] & bMask ) + ( p[2] & bMask ) + ( p[3] & bMask ) ) >> 2 ) & bMask ) |
							 ( ( ( ( p[0] & aMask ) + ( p[1] & aMask ) + ( p[2] & aMask ) + ( p[3] & aMask ) ) >> 2 ) & aMask );
			} else {
				*( out++ ) = ( ( ( ( p[0] & rMask ) + ( p[1] & rMask ) ) >> 1 ) & rMask ) | ( ( ( ( p[0] & gMask ) + ( p[1] & gMask ) ) >> 1 ) & gMask ) |
							 ( ( ( ( p[0] & bMask ) + ( p[1] & bMask ) ) >> 1 ) & bMask ) | ( ( ( ( p[0] & aMask ) + ( p[1] & aMask ) ) >> 1 ) & aMask );
			}
		}
	}
}

/*
 * R_MipCount
 */
static int R_MipCount( int width, int height, int minmipsize )
{
	int mips = 1;
	while( ( width > minmipsize ) || ( height > minmipsize ) ) {
		++mips;
		width >>= 1;
		height >>= 1;
		if( !width )
			width = 1;
		if( !height )
			height = 1;
	}
	return mips;
}

static bool R_IsKTXFormatValid( int format, int type )
{
	switch( type ) {
		case GL_UNSIGNED_BYTE:
			switch( format ) {
				case GL_RGBA:
				case GL_BGRA_EXT:
				case GL_RGB:
				case GL_BGR_EXT:
				case GL_LUMINANCE_ALPHA:
				case GL_ALPHA:
				case GL_LUMINANCE:
					return true;
			}
			return false;
		case GL_UNSIGNED_SHORT_4_4_4_4:
		case GL_UNSIGNED_SHORT_5_5_5_1:
			return ( format == GL_RGBA ) ? true : false;
		case GL_UNSIGNED_SHORT_5_6_5:
			return ( format == GL_RGB ) ? true : false;
		case 0:
			return ( format == GL_ETC1_RGB8_OES ) ? true : false;
	}
	return false;
}

// TODO: move ktx loader to a seperate file
static bool __R_LoadKTX( image_t *image, const char *pathname )
{
	TracyCZoneN( ctx, "__R_LoadKTX", 1 );
	const uint_fast16_t numFaces = ( ( image->flags & IT_CUBEMAP ) ? 6 : 1 );
	if( image->flags & ( IT_FLIPX | IT_FLIPY | IT_FLIPDIAGONAL ) )
		return false;

	uint8_t *buffer = NULL;
	const size_t bufferSize = R_LoadFile( pathname, (void **)&buffer );
	if( !buffer )
		return false;

	struct ktx_context_s ktxContext = { 0 };
	struct ktx_context_err_s err = { 0 };
	if( !R_InitKTXContext( &ktxContext, buffer, bufferSize, &err ) ) {
		switch( err.type ) {
			case KTX_ERR_INVALID_IDENTIFIER:
				ri.Com_Printf( S_COLOR_RED "R_LoadKTX: Bad file identifier: %s\n", pathname );
				goto error;
			case KTX_ERR_UNHANDLED_TEXTURE_TYPE:
				ri.Com_Printf( S_COLOR_RED "R_LoadKTX: Unhandeled texture (type: %04x internalFormat %04x): %s\n", err.errTextureType.type, err.errTextureType.internalFormat, pathname );
				goto error;
			case KTX_ERR_TRUNCATED:
				ri.Com_Printf( S_COLOR_RED "R_LoadKTX: Truncated Data size:(orignal: %lu expected: %lu): %s\n", err.errTruncated.size, err.errTruncated.expected, pathname );
				goto error;
			case KTX_WARN_MIPLEVEL_TRUNCATED:
				ri.Com_Printf( S_COLOR_YELLOW "R_LoadKTX: Truncated MipLevel size: (orignal: %lu expected: %lu) mip: (orignal: %lu expected: %lu): %s\n", err.errTruncated.size,
							   err.errTruncated.expected, err.mipTruncated.mipLevels, err.mipTruncated.expectedMipLevels, pathname );
				break;
			case KTX_ERR_ZERO_TEXTURE_SIZE:
				ri.Com_Printf( S_COLOR_RED "R_LoadKTX: Zero texture size: %s\n", pathname );
				goto error;
				break;
		}
	}

	if( ktxContext.format && ( ktxContext.format != ktxContext.baseInternalFormat ) ) {
		ri.Com_Printf( S_COLOR_YELLOW "R_LoadKTX: Pixel format doesn't match internal format: %s\n", pathname );
		goto error;
	}
	if( !R_IsKTXFormatValid( ktxContext.format ? ktxContext.baseInternalFormat : ktxContext.internalFormat, ktxContext.type ) ) {
		ri.Com_Printf( S_COLOR_YELLOW "R_LoadKTX: Unsupported pixel format: %s\n", pathname );
		goto error;
	}
	if( R_KTXIsCompressed( &ktxContext ) && ( ( ktxContext.pixelWidth & ( ktxContext.pixelWidth - 1 ) ) || ( ktxContext.pixelHeight & ( ktxContext.pixelHeight - 1 ) ) ) ) {
		// NPOT compressed textures may crash on certain drivers/GPUs
		ri.Com_Printf( S_COLOR_YELLOW "R_LoadKTX: Compressed image must be power-of-two: %s\n", pathname );
		goto error;
	}
	if( ( image->flags & IT_CUBEMAP ) && ( ktxContext.pixelWidth != ktxContext.pixelHeight ) ) {
		ri.Com_DPrintf( S_COLOR_YELLOW "R_LoadKTX: Not square cubemap image: %s\n", pathname );
		goto error;
	}
	if( ( ktxContext.pixelDepth > 1 ) || ( ktxContext.numberOfArrayElements > 1 ) ) {
		ri.Com_DPrintf( S_COLOR_YELLOW "R_LoadKTX: 3D textures and texture arrays are not supported: %s\n", pathname );
		goto error;
	}
	if( ktxContext.numberOfFaces != numFaces ) {
		ri.Com_DPrintf( S_COLOR_YELLOW "R_LoadKTX: Bad number of cubemap faces: %s\n", pathname );
		goto error;
	}
	const struct base_format_def_s *definition = ktxContext.desc;
	const enum RI_Format_e dstFormat = __R_GetImageFormat( image );
	const uint32_t numberOfFaces = R_KTXGetNumberFaces( &ktxContext );
	const uint16_t minMipSize = __R_calculateMipMapLevel( image->flags, R_KTXWidth( &ktxContext ), R_KTXHeight( &ktxContext ), image->minmipsize );
	const uint16_t numberOfMipLevels = min( minMipSize, R_KTXGetNumberMips( &ktxContext ) );
	image->mipNum = numberOfMipLevels;
	image->layers = ( image->flags & IT_CUBEMAP ) ? 6 : 1;

	image->extension = extensionKTX;
	image->width = R_KTXWidth( &ktxContext );
	image->height = R_KTXHeight( &ktxContext );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			uint32_t queueFamilies[RI_QUEUE_LEN] = { 0 };
			VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
			VkImageCreateFlags flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT; // typeless
			const struct RIFormatProps_s *formatProps = GetRIFormatProps( dstFormat );
			if( formatProps->blockWidth > 1 )
				flags |= VK_IMAGE_CREATE_BLOCK_TEXEL_VIEW_COMPATIBLE_BIT; // format can be used to create a view with an uncompressed format (1 texel covers 1 block)
			if( image->flags & IT_CUBEMAP )
				flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT; // allow cube maps
			info.flags = flags;
			info.imageType = VK_IMAGE_TYPE_2D;
			info.format = RIFormatToVK( dstFormat );
			info.extent.width = image->width;
			info.extent.height = image->height;
			info.extent.depth = 1;
			info.mipLevels = numberOfMipLevels;
			info.arrayLayers = ( image->flags & IT_CUBEMAP ) ? 6 : 1;
			info.samples = 1;
			info.tiling = VK_IMAGE_TILING_OPTIMAL;
			info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

			info.pQueueFamilyIndices = queueFamilies;
			VK_ConfigureImageQueueFamilies( &info, rsh.device.queues, RI_QUEUE_LEN, queueFamilies, RI_QUEUE_LEN );
			info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			VmaAllocationCreateInfo mem_reqs = { 0 };
			mem_reqs.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

			if( !VK_WrapResult( vmaCreateImage( rsh.device.vk.vmaAllocator, &info, &mem_reqs, &image->handle.vk.image, &image->handle.vk.allocation, NULL ) ) ) {
				goto error;
			}
			if( vkSetDebugUtilsObjectNameEXT ) {
				VkDebugUtilsObjectNameInfoEXT debugName = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT, NULL, VK_OBJECT_TYPE_IMAGE, (uint64_t)image->handle.vk.image, image->name.buf };
				VK_WrapResult( vkSetDebugUtilsObjectNameEXT( rsh.device.vk.device, &debugName ) );
			}

			VkImageViewUsageCreateInfo usageInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO };
			usageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;

			VkImageSubresourceRange subresource = {
				VK_IMAGE_ASPECT_COLOR_BIT, 0, info.mipLevels, 0, info.arrayLayers,
			};

			VkImageViewCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
			createInfo.pNext = &usageInfo;
			createInfo.viewType = ( image->flags & IT_CUBEMAP ) ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
			createInfo.format = RIFormatToVK( dstFormat );
			createInfo.subresourceRange = subresource;
			createInfo.image = image->handle.vk.image;

			image->handle.cookie = hash_random();
			image->view.cookie = hash_random();
			VK_WrapResult( vkCreateImageView( rsh.device.vk.device, &createInfo, NULL, &image->view.vk.image ) );
			image->binding = RIDescriptorSampledImage( &rsh.device, &image->view, RI_RESOURCE_STATE_SHADER_RESOURCE );
			image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );
			assert( !RI_IsEmptyDescriptor( &image->samplerBinding ) );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL || DEVICE_IMPL_D3D12 )
	if( !RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			__R_CreateNativeTexture( image, dstFormat, numberOfMipLevels, image->width, image->height );
			image->binding = RIDescriptorSampledImage( &rsh.device, &image->view, RI_RESOURCE_STATE_SHADER_RESOURCE );
			image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );
			assert( !RI_IsEmptyDescriptor( &image->samplerBinding ) );
		}
	}
#endif

	if( R_KTXIsCompressed( &ktxContext ) ) {
		struct texture_buf_s uncomp = { 0 };
		for( uint16_t mipIndex = 0; mipIndex < numberOfMipLevels; mipIndex++ ) {
			for( size_t faceIdx = 0; faceIdx < numFaces; ++faceIdx ) {
				struct texture_buf_s *tex = R_KTXResolveBuffer( &ktxContext, mipIndex, faceIdx, 0 );
				struct texture_buf_desc_s desc = { .width = tex->width, .height = tex->height, .def = R_BaseFormatDef( R_FORMAT_RGB8_UNORM ), .alignment = 4 };
				T_ReallocTextureBuf( &uncomp, &desc );
				DecompressETC1( tex->buffer, tex->width, tex->height, uncomp.buffer, false );
				__R_CopyTextureDataTexture( image, faceIdx, mipIndex, 0, 0, uncomp.width, uncomp.height, R_FORMAT_RGB8_UNORM, uncomp.buffer, uncomp.rowPitch, RI_RESOURCE_STATE_SHADER_RESOURCE );
			}
		}
		T_FreeTextureBuf( &uncomp );
		image->samples = 3;

	} else {
		const enum texture_logical_channel_e expectBGR[] = { R_LOGICAL_C_BLUE, R_LOGICAL_C_GREEN, R_LOGICAL_C_RED };
		const enum texture_logical_channel_e expectBGRA[] = { R_LOGICAL_C_BLUE, R_LOGICAL_C_GREEN, R_LOGICAL_C_RED, R_LOGICAL_C_ALPHA };
		const enum texture_logical_channel_e expectA[] = { R_LOGICAL_C_ALPHA };
		const bool isBGRTexture = RT_ExpectChannelsMatch( definition, expectBGR, Q_ARRAY_COUNT( expectBGR ) ) || RT_ExpectChannelsMatch( definition, expectBGRA, Q_ARRAY_COUNT( expectBGRA ) );
		image->flags |= ( ( RT_ExpectChannelsMatch( definition, expectA, Q_ARRAY_COUNT( expectA ) ) ? IT_ALPHAMASK : 0 ) );
		image->samples = RT_NumberChannels( definition );

		enum texture_logical_channel_e swizzleChannel[R_LOGICAL_C_MAX] = { 0 };
		// R_ResourceTransitionTexture(image->texture, (NriAccessLayoutStage){} );

		for( uint16_t mipIndex = 0; mipIndex < numberOfMipLevels; mipIndex++ ) {
			for( uint32_t faceIndex = 0; faceIndex < numberOfFaces; faceIndex++ ) {
				struct texture_buf_s *texBuffer = R_KTXResolveBuffer( &ktxContext, mipIndex, faceIndex, 0 );
				assert( texBuffer );
				if( isBGRTexture ) {
					const size_t numberChannels = RT_NumberChannels( definition );
					assert( numberChannels >= 3 && numberChannels <= Q_ARRAY_COUNT( swizzleChannel ) );
					memcpy( swizzleChannel, RT_Channels( definition ), numberChannels );
					swizzleChannel[0] = R_LOGICAL_C_RED;
					swizzleChannel[1] = R_LOGICAL_C_GREEN;
					swizzleChannel[2] = R_LOGICAL_C_BLUE;
					T_SwizzleInplace( texBuffer, swizzleChannel );
				}

				__R_CopyTextureDataTexture( image, faceIndex, mipIndex, 0, 0, texBuffer->width, texBuffer->height, definition->format, texBuffer->buffer, texBuffer->rowPitch, RI_RESOURCE_STATE_SHADER_RESOURCE );
			}
		}
	}

	image->uploadedLayers = ( 1u << image->layers ) - 1;
	R_KTXFreeContext( &ktxContext );
	R_FreeFile( buffer );
	R_DeferDataSync();
	TracyCZoneEnd( ctx );
	return true;
error: // must not be reached after actually starting uploading the texture
	R_KTXFreeContext( &ktxContext );
	R_FreeFile( buffer );
	TracyCZoneEnd( ctx );
	return false;
}

static struct image_s *__R_AllocImage( const struct QStrSpan name )
{
	if( !free_images ) {
		return NULL;
	}
	const unsigned hashIndex = hash_data_hsieh( HASH_INITIAL_VALUE, name.buf, name.len ) % IMAGES_HASH_SIZE;
	ri.Mutex_Lock( r_imagesLock );
	image_t *image = free_images;
	free_images = image->next;

	memset( image, 0, sizeof( *image ) );

	// link to the list of active images
	image->prev = &images_hash_headnode[hashIndex];
	image->next = images_hash_headnode[hashIndex].next;
	image->next->prev = image;
	image->prev->next = image;

	ri.Mutex_Unlock( r_imagesLock );

	if( !image ) {
		ri.Com_Error( ERR_DROP, "R_LoadImage: r_numImages == MAX_GLIMAGES" );
	}
	struct QStr value = { 0 };
	qStrAppendSlice( &value, name );
	image->name = value;
	image->registrationSequence = rsh.registrationSequence;
	image->extension = NULL;
	image->loaded = true;
	image->missing = false;

	return image;
}

static enum RI_Format_e __R_ResolveDataFormat( int flags, int samples )
{
	assert( ( flags & ( IT_FRAMEBUFFER | IT_DEPTHRB | IT_DEPTH ) ) == 0 );
	if( samples == 4 ) {
		return RI_FORMAT_RGBA8_UNORM;
	} else if( samples == 3 ) {
		return RI_FORMAT_RGB8_UNORM;
	} else if( samples == 2 ) {
		return RI_FORMAT_RG8_UNORM;
	} else if( flags & IT_ALPHAMASK ) {
		return RI_FORMAT_A8_UNORM;
	}
	return RI_FORMAT_R8_UNORM;
}

static enum RI_Format_e __R_GetImageFormat( struct image_s *image )
{
	assert( ( image->flags & ( IT_FRAMEBUFFER | IT_DEPTHRB | IT_DEPTH ) ) == 0 );
	return RI_FORMAT_RGBA8_UNORM;
}

#if ( DEVICE_IMPL_MTL || DEVICE_IMPL_D3D12 )
// Shared Metal and D3D12 texture creation for every sampled-image path (R_LoadImage, R_ReplaceImage,
// R_FindImage, __R_LoadKTX) — the counterpart of the per-site Vulkan vmaCreateImage blocks.
// TODO(metal): usage beyond sampled and 2D-array textures are deferred. The uploader blits into these, so
// they can be GPU-only.
static void __R_CreateNativeTexture( struct image_s *image, enum RI_Format_e destFormat, uint32_t mipLevels, int width, int height )
{
	image->handle.cookie = hash_random();
	image->view.cookie = hash_random();
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		struct mtlc_texture_descriptor td = mtlc_texture_descriptor_texture_2d( RIFormatToMTL( destFormat ), width, height, mipLevels > 1 );
		// A cubemap is the same square 2D descriptor retyped to Cube; its 6 faces are addressed as slices
		// 0..5 by the per-face upload loop (mirrors the Vulkan CUBE view/arrayLayers=6).
		if( image->flags & IT_CUBEMAP )
			mtlc_texture_descriptor_set_texture_type( td, MTLC_TEXTURE_TYPE_CUBE );
		// Allocate exactly the levels we upload (mirrors the Vulkan info.mipLevels). The mipmapped: flag above
		// would otherwise allocate a full floor(log2(max))+1 chain, leaving the smallest levels uninitialized.
		mtlc_texture_descriptor_set_mipmap_level_count( td, mipLevels );
		mtlc_texture_descriptor_set_usage( td, MTLC_TEXTURE_USAGE_SHADER_READ );
		mtlc_texture_descriptor_set_storage_mode( td, MTLC_STORAGE_MODE_PRIVATE );
		struct mtlc_texture tex = mtlc_device_new_texture( rsh.device.mtl.device, td );
		if( mtlc_texture_is_nil( tex ) )
			ri.Com_Printf( S_COLOR_YELLOW "Metal: texture create failed '%s' (%dx%d fmt=%d)\n", image->name.buf, width, height, (int)RIFormatToMTL( destFormat ) );
		image->handle.mtl.texture = tex;
		image->handle.mtl.fmt = RIFormatToMTL( destFormat );
		image->view.mtl.texture = tex; // view == texture for the basic 2D case
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		const bool cube = ( image->flags & IT_CUBEMAP ) != 0;
		const struct RID3D12TextureDesc_s desc = {
			.width = (uint32_t)width,
			.height = (uint32_t)height,
			.format = destFormat,
			.usage = RI_USAGE_SHADER_RESOURCE,
			.mipNum = (uint16_t)mipLevels,
			.layerNum = cube ? 6 : 1,
			.cube = cube,
			.name = image->name.buf,
		};
		if( RI_D3D12_InitTexture( &rsh.device, &desc, &image->handle ) != RI_SUCCESS || RI_D3D12_InitTextureView( &rsh.device, &image->handle, -1, &image->view ) != RI_SUCCESS )
			ri.Com_Printf( S_COLOR_YELLOW "D3D12: texture create failed '%s' (%dx%d fmt=%d)\n", image->name.buf, width, height, (int)destFormat );
	}
#endif
}
#endif

// Records the upload of one mip of one layer, leaving it in postState.
static void __R_CopyTextureDataTexture( struct image_s *image, int layer, int mipOffset, int x, int y, int w, int h, enum RI_Format_e srcFormat, uint8_t *data, size_t srcRowPitch, uint32_t postState )
{
	const struct RIFormatProps_s *srcDef = GetRIFormatProps( srcFormat );
	const struct RIFormatProps_s *destDef = GetRIFormatProps( __R_GetImageFormat( image ) );
	const size_t rowPitchBytes = ( srcRowPitch > 0 ) ? srcRowPitch : ( (size_t)w * srcDef->stride );
	struct RIResourceTextureTransaction_s uploadDesc = { .target = image->handle,
														 .sliceNum = h,
														 .rowPitch = w * destDef->stride,
														 .arrayOffset = layer,
														 .mipOffset = mipOffset,
														 .x = x,
														 .y = y,
														 .depth = 1,
														 .width = w,
														 .height = h,
														 .format = __R_GetImageFormat( image ) };

	// A partial update has to keep the texels around it, so only a full overwrite may discard. Either way an
	// earlier frame may still be sampling a layer that was uploaded before.
	const bool live = ( image->uploadedLayers & ( 1u << layer ) ) != 0;
	const bool full = x == 0 && y == 0 && w == Q_MAX( image->width >> mipOffset, 1 ) && h == Q_MAX( image->height >> mipOffset, 1 );
	uploadDesc.currentState = ( live && !full ) ? RI_RESOURCE_STATE_SHADER_RESOURCE : RI_RESOURCE_STATE_UNDEFINED;
	uploadDesc.currentStages = live ? RI_BARRIER_STAGE_FRAGMENT : RI_BARRIER_STAGE_NONE;
	uploadDesc.postState = postState;
	uploadDesc.postStages = RI_BARRIER_STAGE_FRAGMENT;

	RI_ResourceBeginCopyTexture( &rsh.device, &rsh.uploader, &uploadDesc );
	for( size_t slice = 0; uploadDesc.mapped.data && slice < uploadDesc.height; slice++ ) {
		const size_t dstRowStart = uploadDesc.alignRowPitch * slice;
		const size_t srcRowStart = rowPitchBytes * slice;
		memset( &( (uint8_t *)uploadDesc.mapped.data )[dstRowStart], 255, uploadDesc.rowPitch );
		for( size_t column = 0; column < uploadDesc.width; column++ ) {
			const size_t srcPixel = srcRowStart + ( column * srcDef->stride );
			switch( srcFormat ) {
				case RI_FORMAT_L8_A8_UNORM: {
					const uint8_t luminance = data[srcPixel];
					const uint8_t alpha = data[srcPixel + 1];
					uint8_t color[4] = { luminance, luminance, luminance, alpha };
					memcpy( &( (uint8_t *)uploadDesc.mapped.data )[dstRowStart + ( destDef->stride * column )], color, Q_MIN( sizeof( color ), destDef->stride ) );
					break;
				}
				case RI_FORMAT_RG8_UNORM: {
					uint8_t color[4] = { data[srcPixel], data[srcPixel + 1], 0, 255 };
					memcpy( &( (uint8_t *)uploadDesc.mapped.data )[dstRowStart + ( destDef->stride * column )], color, Q_MIN( sizeof( color ), destDef->stride ) );
					break;
				}
				case RI_FORMAT_L8_UNORM: {
					const uint8_t lum = data[srcPixel];
					uint8_t color[4] = { lum, lum, lum, 255 };
					memcpy( &( (uint8_t *)uploadDesc.mapped.data )[dstRowStart + ( destDef->stride * column )], color, Q_MIN( sizeof( color ), destDef->stride ) );
					break;
				}
				case RI_FORMAT_A8_UNORM:
				case RI_FORMAT_R8_UNORM: {
					const uint8_t c1 = data[srcPixel];
					uint8_t color[4]; //= { c1, c1, c1, c1 };
					if( image->flags & IT_ALPHAMASK ) {
						color[0] = color[1] = color[2] = 0;
						color[3] = c1;
					} else {
						color[0] = color[1] = color[2] = c1;
						color[3] = 255;
					}
					memcpy( &( (uint8_t *)uploadDesc.mapped.data )[dstRowStart + ( destDef->stride * column )], color, min( 4, destDef->stride ) );
					break;
				}
				default:
					memcpy( &( (uint8_t *)uploadDesc.mapped.data )[dstRowStart + ( destDef->stride * column )], &data[srcPixel],
							min( srcDef->stride, destDef->stride ) );
					break;
			}
		}
	}
	RI_ResourceEndCopyTexture( &rsh.device, &rsh.uploader, &uploadDesc );
}

// Uploads a rectangle of one layer and refreshes the mips below it. data is used as scratch and comes back
// overwritten.
static void __R_UploadMipChain( struct image_s *image, int layer, int x, int y, int width, int height, int samples, enum RI_Format_e srcFormat, uint8_t *data, size_t srcRowPitch )
{
	// the GPU rebuilds whole levels, so a sub-rectangle stays on the CPU path
	const bool full = x == 0 && y == 0 && width == image->width && height == image->height;
	const bool gpuMips = r_gpuMips->integer && full && image->mipNum > 1 && RI_FormatSupportsMipGeneration( &rsh.device, __R_GetImageFormat( image ) );

	if( gpuMips ) {
		__R_CopyTextureDataTexture( image, layer, 0, 0, 0, width, height, srcFormat, data, srcRowPitch, RI_RESOURCE_STATE_COPY_DST );
		RI_ResourceGenerateMips( &rsh.device, &rsh.uploader, &( struct RIGenerateMipsDesc_s ){
			.target = image->handle,
			.width = width,
			.height = height,
			.mipNum = image->mipNum,
			.arrayOffset = layer,
			.currentState = RI_RESOURCE_STATE_COPY_DST,
			.currentStages = RI_BARRIER_STAGE_COPY,
			.postState = RI_RESOURCE_STATE_SHADER_RESOURCE,
			.postStages = RI_BARRIER_STAGE_FRAGMENT,
		} );
	} else {
		int w = width, h = height;
		for( int i = 0; i < image->mipNum; i++ ) {
			__R_CopyTextureDataTexture( image, layer, i, x >> i, y >> i, w, h, srcFormat, data, ( i == 0 ) ? srcRowPitch : 0, RI_RESOURCE_STATE_SHADER_RESOURCE );
			if( i + 1 < image->mipNum )
				R_MipMap( data, w, h, samples, 1 );
			w = Q_MAX( w >> 1, 1 );
			h = Q_MAX( h >> 1, 1 );
		}
	}
	image->uploadedLayers |= 1u << layer;
}

static uint16_t __R_calculateMipMapLevel( int flags, int width, int height, uint32_t minMipSize )
{
	if( flags & IT_NOMIPMAP )
		return 1;
	uint32_t w = ( width > 0 ) ? (uint32_t)width : 1u;
	uint32_t h = ( height > 0 ) ? (uint32_t)height : 1u;
	uint16_t levels = 1;
	const uint32_t minDim = ( minMipSize > 1 ) ? minMipSize : 1u;
	while( ( w > 1 || h > 1 ) && ( w >> 1 ) >= minDim && ( h >> 1 ) >= minDim ) {
		w >>= 1;
		h >>= 1;
		levels++;
	}
	return levels;
}

struct image_s *R_LoadImage( const char *name, uint8_t **pic, int width, int height, int flags, int minmipsize, int tags, int samples )
{
	TracyCZoneN( ctx, "R_LoadImage", 1 );
	struct image_s *image = __R_AllocImage( qCToStrRef( name ) );

	image->width = width;
	image->height = height;
	image->layers = 1;
	image->flags = flags;
	image->minmipsize = minmipsize;
	image->tags = tags;
	image->samples = samples;
	image->width = width;
	image->height = height;
	image->mipNum = __R_calculateMipMapLevel( flags, width, height, minmipsize );

	enum RI_Format_e srcFormat = __R_ResolveDataFormat( flags, samples );
	enum RI_Format_e destFormat = __R_GetImageFormat( image );

	const uint32_t arrayLayers = ( image->flags & IT_CUBEMAP ) ? 6 : 1;
	const uint32_t mipLevels = image->mipNum;
	image->handle.cookie = hash_random();
	image->view.cookie = hash_random();
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		uint32_t queueFamilies[RI_QUEUE_LEN] = { 0 };
		VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
		info.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT; // typeless
		const struct RIFormatProps_s *formatProps = GetRIFormatProps( destFormat );
		if( formatProps->blockWidth > 1 )
			info.flags |= VK_IMAGE_CREATE_BLOCK_TEXEL_VIEW_COMPATIBLE_BIT; // format can be used to create a view with an uncompressed format (1 texel covers 1 block)
		if( image->flags & IT_CUBEMAP )
			info.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT; // allow cube maps
		info.imageType = VK_IMAGE_TYPE_2D;
		info.format = RIFormatToVK( destFormat );
		info.extent.width = image->width;
		info.extent.height = image->height;
		info.extent.depth = 1;
		info.mipLevels = image->mipNum;
		info.arrayLayers = ( image->flags & IT_CUBEMAP ) ? 6 : 1;
		info.samples = 1;
		info.tiling = VK_IMAGE_TILING_OPTIMAL;
		info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

		info.pQueueFamilyIndices = queueFamilies;
		VK_ConfigureImageQueueFamilies( &info, rsh.device.queues, RI_QUEUE_LEN, queueFamilies, RI_QUEUE_LEN );
		info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		VmaAllocationCreateInfo memCreateInfo = { 0 };
		memCreateInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
		if( !VK_WrapResult( vmaCreateImage( rsh.device.vk.vmaAllocator, &info, &memCreateInfo, &image->handle.vk.image, &image->handle.vk.allocation, NULL ) ) ) {
			ri.Com_Printf( S_COLOR_YELLOW "Failed to Create Image: %s\n", image->name.buf );
			__FreeImage( image );
			image = NULL;
			return NULL;
		}
		if( vkSetDebugUtilsObjectNameEXT ) {
			VkDebugUtilsObjectNameInfoEXT debugName = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT, NULL, VK_OBJECT_TYPE_IMAGE, (uint64_t)image->handle.vk.image, name };
			VK_WrapResult( vkSetDebugUtilsObjectNameEXT( rsh.device.vk.device, &debugName ) );
		}

		// create desctipror
		VkImageViewUsageCreateInfo usageInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO };
		usageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;

		VkImageSubresourceRange subresource = {
			VK_IMAGE_ASPECT_COLOR_BIT, 0, info.mipLevels, 0, info.arrayLayers,
		};

		VkImageViewCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		createInfo.pNext = &usageInfo;
		createInfo.viewType = ( image->flags & IT_CUBEMAP ) ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
		createInfo.format = RIFormatToVK( destFormat );
		createInfo.subresourceRange = subresource;
		createInfo.image = image->handle.vk.image;

		VK_WrapResult( vkCreateImageView( rsh.device.vk.device, &createInfo, NULL, &image->view.vk.image ) );
	}
#endif
#if ( DEVICE_IMPL_MTL || DEVICE_IMPL_D3D12 )
	if( !RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		__R_CreateNativeTexture( image, destFormat, mipLevels, image->width, image->height );
	}
#endif
	image->binding = RIDescriptorSampledImage( &rsh.device, &image->view, RI_RESOURCE_STATE_SHADER_RESOURCE );
	image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );

	// RI_VK_InitImageView(&rsh.device, &createInfo, &image->binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);

	const size_t reservedSize = width * height * samples;
	uint8_t *tmpBuffer = NULL;
	if( pic ) {
		for( size_t index = 0; index < arrayLayers; index++ ) {
			if( !pic[index] ) {
				continue;
			}
			uint8_t *buf = pic[index];
			if( !( flags & IT_CUBEMAP ) && ( flags & ( IT_FLIPX | IT_FLIPY | IT_FLIPDIAGONAL ) ) ) {
				arrsetlen( tmpBuffer, reservedSize );
				R_FlipTexture( buf, tmpBuffer, width, height, samples, ( flags & IT_FLIPX ) ? true : false, ( flags & IT_FLIPY ) ? true : false, ( flags & IT_FLIPDIAGONAL ) ? true : false );
				buf = tmpBuffer;
			}

			__R_UploadMipChain( image, index, 0, 0, width, height, samples, srcFormat, buf, 0 );
		}
	}
	arrfree( tmpBuffer );

	// Confirm the full GPU upload landed: valid backend handle + the mip/face counts we intended to fill.
	// Gated on `developer` (Com_DPrintf) so it is silent in normal play. Enable with `developer 1`.
	bool __handleValid = true;
#if ( DEVICE_IMPL_MTL || DEVICE_IMPL_D3D12 )
	if( !RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		__handleValid = IsRITextureValid( &image->handle );
	}
#endif
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		__handleValid = ( image->handle.vk.image != VK_NULL_HANDLE );
	}
#endif
	ri.Com_DPrintf( "image load: %s %dx%d mips=%d faces=%d%s handle=%s\n", image->name.buf, image->width, image->height, (int)mipLevels,
					(int)arrayLayers, ( flags & IT_CUBEMAP ) ? " cube" : "", __handleValid ? "ok" : S_COLOR_RED "NIL" );

	TracyCZoneEnd( ctx );
	return image;
}

/*
 * R_InitCubemapTexture
 *
 * Creates (or resizes) a cube-map render-target image. The cube is sampled as a whole
 * through its cube view; the cubemap capture renders each face through a per-face 2D
 * view (InitRITextureFaceView) with separate per-face depth textures (r_cubemaps.c).
 * The image is freed by the registration system like any other generic-tag image.
 */
image_t *R_InitCubemapTexture( image_t **texture, const char *name, int id,
	int size, int flags, int tags, int samples )
{
	image_t *image;
	char uploadName[128];
	int width, height;

	// keep it square, power of two, capped by the requested size
	for( width = 1; width <= size; width <<= 1 );
	if( width > size )
		width >>= 1;
	height = width;

	if( *texture && ( *texture )->width == width && ( *texture )->height == height )
		return *texture;

	if( *texture ) {
		// size change: drop the reference; the registration tags free the old image
		*texture = NULL;
	}

	Q_snprintfz( uploadName, sizeof( uploadName ), "***%s_%i***", name, id );
	image = R_CreateImage( uploadName, width, height, 1, flags | IT_CUBEMAP, 1, tags, samples );
	if( !image ) {
		*texture = NULL;
		return NULL;
	}

	image->mipNum = 1;
	image->handle.cookie = hash_random();
	image->view.cookie = hash_random();

	{
		const struct RITextureDesc_s desc = {
			.width = width,
			.height = height,
			.format = RI_FORMAT_RGBA8_UNORM,
			.usage = RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
			.cube = 1,
		};

		if( InitRITexture( &rsh.device, &desc, &image->handle ) != RI_SUCCESS ||
			InitRITextureView( &rsh.device, &desc, &image->handle, &image->view ) != RI_SUCCESS ) {
			ri.Com_Printf( S_COLOR_YELLOW "R_InitCubemapTexture: failed to create %ix%i cube '%s'\n", width, height, uploadName );
			__FreeImage( image );
			*texture = NULL;
			return NULL;
		}
	}

	image->binding = RIDescriptorSampledImage( &rsh.device, &image->view, RI_RESOURCE_STATE_SHADER_RESOURCE );
	image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );

	*texture = image;
	return image;
}

image_t *R_CreateImage( const char *name, int width, int height, int layers, int flags, int minmipsize, int tags, int samples )
{
	image_t *image = __R_AllocImage( qCToStrRef( name ) );
	if( !image ) {
		ri.Com_Error( ERR_DROP, "R_LoadImage: r_numImages == MAX_GLIMAGES" );
	}

	image->width = width;
	image->height = height;
	image->layers = layers;
	image->flags = flags;
	image->minmipsize = minmipsize;
	image->samples = samples;
	image->registrationSequence = rsh.registrationSequence;
	image->tags = tags;
	image->loaded = true;
	image->missing = false;
	image->extension = '\0';

	return image;
}

static void __FreeImage( struct image_s *image )
{
	TracyCZoneN( ctx, "__FreeImage", 1 );
	{
		__FreeGPUImageData( image );
		// R_ReleaseNriTexture(image);
		memset( &image->binding, 0, sizeof( struct RIDescriptor_s ) );
		// memset(&image->samplerDescriptor, 0, sizeof(struct  nri_descriptor_s));

		qStrFree( &image->name );
		image->flags = 0;
		image->loaded = false;
		image->tags = 0;
		image->registrationSequence = 0;
		memset( &image->samplerBinding, 0, sizeof( image->samplerBinding ) );
		// image->texture = NULL;
		// image->descriptor = (struct nri_descriptor_s){0};
		// image->samplerDescriptor= (struct nri_descriptor_s){0};
		// image->numAllocations = 0;
	}
	{
		ri.Mutex_Lock( r_imagesLock );
		// remove from linked active list
		image->prev->next = image->next;
		image->next->prev = image->prev;

		// insert into linked free list
		image->next = free_images;
		free_images = image;
		image->prev = NULL;
		ri.Mutex_Unlock( r_imagesLock );
	}
	TracyCZoneEnd( ctx );
}

void R_ReplaceImage( image_t *image, uint8_t **pic, int width, int height, int flags, int minmipsize, int samples )
{
	TracyCZoneN( ctx, "R_ReplaceImage", 1 );
	assert( image );
	// const NriTextureDesc *textureDesc = rsh.nri.coreI.GetTextureDesc( image->texture );
	uint32_t mipNum = __R_calculateMipMapLevel( flags, width, height, minmipsize );
	if( image->width != width || image->height != height || image->samples != samples || image->mipNum != mipNum ) {
		// struct frame_cmd_buffer_s *cmd = R_ActiveFrameCmd();
		__FreeGPUImageData( image );
		image->uploadedLayers = 0;
		enum RI_Format_e destFormat = __R_GetImageFormat( image );
#if ( DEVICE_IMPL_VULKAN )
		if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
			uint32_t queueFamilies[RI_QUEUE_LEN] = { 0 };
			VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
			VkImageCreateFlags imageCreateFlags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT; // typeless
			const struct RIFormatProps_s *formatProps = GetRIFormatProps( destFormat );
			if( formatProps->blockWidth > 1 )
				imageCreateFlags |= VK_IMAGE_CREATE_BLOCK_TEXEL_VIEW_COMPATIBLE_BIT; // format can be used to create a view with an uncompressed format (1 texel covers 1 block)
			if( flags & IT_CUBEMAP )
				imageCreateFlags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT; // allow cube maps
			info.flags = imageCreateFlags;
			info.imageType = VK_IMAGE_TYPE_2D;
			info.format = RIFormatToVK( destFormat );
			info.extent.width = width;
			info.extent.height = height;
			info.extent.depth = 1;
			info.mipLevels = mipNum;
			info.arrayLayers = ( flags & IT_CUBEMAP ) ? 6 : 1;
			info.samples = 1;
			info.tiling = VK_IMAGE_TILING_OPTIMAL;
			info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

			info.pQueueFamilyIndices = queueFamilies;
			VK_ConfigureImageQueueFamilies( &info, rsh.device.queues, RI_QUEUE_LEN, queueFamilies, RI_QUEUE_LEN );
			VmaAllocationCreateInfo mem_reqs = { 0 };
			mem_reqs.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
			if( !VK_WrapResult( vmaCreateImage( rsh.device.vk.vmaAllocator, &info, &mem_reqs, &image->handle.vk.image, &image->handle.vk.allocation, NULL ) ) ) {
				ri.Com_Printf( S_COLOR_YELLOW "Failed to Create Image: %s\n", image->name.buf );
				__FreeImage( image );
				image = NULL;
				return;
			}

			// create desctipror
			VkImageViewUsageCreateInfo usageInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO };
			usageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;

			VkImageSubresourceRange subresource = {
				VK_IMAGE_ASPECT_COLOR_BIT, 0, mipNum, 0, info.arrayLayers,
			};

			VkImageViewCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
			createInfo.pNext = &usageInfo;
			createInfo.viewType = ( flags & IT_CUBEMAP ) ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
			createInfo.format = RIFormatToVK( destFormat );
			createInfo.subresourceRange = subresource;
			createInfo.image = image->handle.vk.image;

			image->flags = flags;
			image->handle.cookie = hash_random();
			image->view.cookie = hash_random();
			VK_WrapResult( vkCreateImageView( rsh.device.vk.device, &createInfo, NULL, &image->view.vk.image ) );
			image->binding = RIDescriptorSampledImage( &rsh.device, &image->view, RI_RESOURCE_STATE_SHADER_RESOURCE );
			image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );
			assert( !RI_IsEmptyDescriptor( &image->samplerBinding ) );

			// RI_VK_InitImageView( &rsh.device, &createInfo, &image->binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE );
		}
#endif
#if ( DEVICE_IMPL_MTL || DEVICE_IMPL_D3D12 )
		if( !RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
			// The IT_CUBEMAP retype inside the helper keys off image->flags, which is only assigned below —
			// sync it first so a flat->cube (or reverse) replace creates the right texture type.
			image->flags = flags;
			__R_CreateNativeTexture( image, destFormat, mipNum, width, height );
			image->binding = RIDescriptorSampledImage( &rsh.device, &image->view, RI_RESOURCE_STATE_SHADER_RESOURCE );
			image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );
		}
#endif
	} else if( image->flags != flags ) {
		image->flags = flags;
		image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );
	}
	image->flags = flags;
	image->samples = samples;
	image->mipNum = mipNum;
	image->layers = ( flags & IT_CUBEMAP ) ? 6 : 1;
	image->minmipsize = minmipsize;

	R_ReplaceSubImage( image, 0, 0, 0, pic, width, height );
	TracyCZoneEnd( ctx );
}

/*
 * R_ReplaceSubImage
 */
void R_ReplaceSubImage( image_t *image, int layer, int x, int y, uint8_t **pic, int width, int height )
{
	TracyCZoneN( ctx, "R_ReplaceSubImage", 1 );
	assert( image );

	const size_t reservedSize = width * height * image->samples;
	uint8_t *buf = NULL;
	arrsetlen( buf, reservedSize );
	memcpy( buf, pic[0], reservedSize );

	// uint8_t *buf = tmpBuffer;
	enum RI_Format_e srcFormat = __R_ResolveDataFormat( image->flags, image->samples );

	uint8_t *tmpBuffer = NULL;
	uint8_t *src = buf;
	if( !( image->flags & IT_CUBEMAP ) && ( image->flags & ( IT_FLIPX | IT_FLIPY | IT_FLIPDIAGONAL ) ) ) {
		arrsetlen( tmpBuffer, reservedSize );
		R_FlipTexture( buf, tmpBuffer, width, height, image->samples, ( image->flags & IT_FLIPX ) ? true : false, ( image->flags & IT_FLIPY ) ? true : false,
					   ( image->flags & IT_FLIPDIAGONAL ) ? true : false );
		src = tmpBuffer;
	}

	__R_UploadMipChain( image, layer, x, y, width, height, image->samples, srcFormat, src, 0 );
	arrfree( tmpBuffer );
	arrfree( buf );

	if( !( image->flags & IT_NO_DATA_SYNC ) )
		R_DeferDataSync();

	image->registrationSequence = rsh.registrationSequence;
	TracyCZoneEnd( ctx );
}

/*
 * R_ReplaceImageLayer
 */
void R_ReplaceImageLayer( image_t *image, int layer, uint8_t **pic )
{
	TracyCZoneN( ctx, "R_ReplaceImageLayer", 1 );
	assert( image );
	// assert( image->texture );

	const size_t reservedSize = image->width * image->height * image->samples;
	uint8_t *buf = NULL;
	arrsetlen( buf, reservedSize );
	memcpy( buf, pic[0], reservedSize );

	// uint8_t *buf = tmpBuffer;
	enum RI_Format_e srcFormat = __R_ResolveDataFormat( image->flags, image->samples );

	uint8_t *tmpBuffer = NULL;
	uint8_t *src = buf;
	if( !( image->flags & IT_CUBEMAP ) && ( image->flags & ( IT_FLIPX | IT_FLIPY | IT_FLIPDIAGONAL ) ) ) {
		arrsetlen( tmpBuffer, reservedSize );
		R_FlipTexture( buf, tmpBuffer, image->width, image->height, image->samples, ( image->flags & IT_FLIPX ) ? true : false, ( image->flags & IT_FLIPY ) ? true : false,
					   ( image->flags & IT_FLIPDIAGONAL ) ? true : false );
		src = tmpBuffer;
	}

	__R_UploadMipChain( image, layer, 0, 0, image->width, image->height, image->samples, srcFormat, src, 0 );
	arrfree( tmpBuffer );
	arrfree( buf );

	if( !( image->flags & IT_NO_DATA_SYNC ) )
		R_DeferDataSync();

	image->registrationSequence = rsh.registrationSequence;
	TracyCZoneEnd( ctx );
}

/*
 * R_FindImage
 *
 * Finds and loads the given image. IT_SYNC images are loaded synchronously.
 * For synchronous missing images, NULL is returned.
 */
image_t *R_FindImage( const char *name, const char *suffix, int flags, int minmipsize, int tags )
{
	TracyCZoneN( ctx, "R_FindImage", 1 );
	assert( name );
	assert( name[0] );
	struct UploadImgBuffer {
		struct texture_buf_s buffer;
		int flags;
	} uploads[6] = { 0 };
	size_t uploadCount = 0;

	const size_t reserveSize = strlen( name ) + ( suffix ? strlen( suffix ) : 0 ) + 15;

	struct QStr resolvedPath = { 0 };
	qStrSetResv( &resolvedPath, reserveSize );
	{
		size_t lastDot = (size_t)-1;
		size_t lastSlash = (size_t)-1;
		for( size_t i = ( name[0] == '/' || name[0] == '\\' ); name[i]; i++ ) {
			const char c = name[i];
			if( c == '\\' ) {
				qStrAppendChar( &resolvedPath, '/' );
			} else {
				qStrAppendChar( &resolvedPath, tolower( c ) );
			}
			switch( c ) {
				case '.':
					lastDot = resolvedPath.len - 1;
					break;
				case '/':
				case '\\':
					lastSlash = resolvedPath.len - 1;
					break;
			}
		}
		// don't confuse paths such as /ui/xyz.cache/123 with file extensions
		if( lastDot != (size_t)-1 && lastDot >= lastSlash ) {
			// truncate string omitting the extension
			qStrSetLen( &resolvedPath, lastDot );
			qStrSetNullTerm( &resolvedPath );
		}
	}
	if( suffix ) {
		for( size_t i = 0; suffix[i]; i++ ) {
			qStrAppendChar( &resolvedPath, tolower( suffix[i] ) );
		}
	}

	const uint32_t basePathLen = resolvedPath.len;
	qStrSetLen( &resolvedPath, basePathLen );
	qStrSetNullTerm( &resolvedPath );

	image_t *image = NULL;

	const unsigned key = hash_data_hsieh( HASH_INITIAL_VALUE, resolvedPath.buf, resolvedPath.len ) % IMAGES_HASH_SIZE;
	const image_t *hnode = &images_hash_headnode[key];
	const int searchFlags = flags & ~IT_LOADFLAGS;
	for( image = hnode->prev; image != hnode; image = image->prev ) {
		if( ( ( image->flags & ~IT_LOADFLAGS ) == searchFlags ) && !qStrCompare( qToStrRef( image->name ), qToStrRef( resolvedPath ) ) && ( image->minmipsize == minmipsize ) ) {
			R_TouchImage( image, tags );
			goto done;
		}
	}

	qStrSetLen( &resolvedPath, basePathLen );
	qStrSetNullTerm( &resolvedPath );

	image = __R_AllocImage( qToStrRef( resolvedPath ) );
	image->layers = 1;
	image->flags = flags;
	image->minmipsize = minmipsize;
	image->tags = tags;

	const char *extensions[] = { extensionTGA, extensionJPG, extensionPNG, extensionWAL, extensionKTX };

	qStrSetNullTerm( &resolvedPath );
	const char *ext = FS_FirstExtension2( resolvedPath.buf, extensions, Q_ARRAY_COUNT( extensions ) ); // last is KTX
	if( ext != NULL ) {
		qStrAppendSlice( &resolvedPath, qCToStrRef( ext ) );
		image->extension = ext;
	}

	qStrSetNullTerm( &resolvedPath );
	if( ext == extensionKTX && __R_LoadKTX( image, resolvedPath.buf ) ) {
		goto done;
	}

	if( flags & IT_CUBEMAP ) {
		static struct cubemapSufAndFlip {
			char *suf;
			int flags;
		} cubemapSides[2][6] = {
			{ { "px", 0 }, { "nx", 0 }, { "py", 0 }, { "ny", 0 }, { "pz", 0 }, { "nz", 0 } },
			{ { "rt", IT_FLIPDIAGONAL }, { "lf", IT_FLIPX | IT_FLIPY | IT_FLIPDIAGONAL }, { "bk", IT_FLIPY }, { "ft", IT_FLIPX }, { "up", IT_FLIPDIAGONAL }, { "dn", IT_FLIPDIAGONAL } } };

		for( size_t i = 0; i < 2; i++ ) {
			for( size_t u = 0; u < 6; u++ ) {
				qStrSetLen( &resolvedPath, basePathLen );
				qstrcatfmt( &resolvedPath, "_%s.tga", cubemapSides[i][u].suf );
				qStrSetNullTerm( &resolvedPath );
				if( !T_LoadImageSTBI( resolvedPath.buf, &uploads[u].buffer ) ) {
					ri.Com_DPrintf( S_COLOR_YELLOW "failed to load image %s\n", resolvedPath );
					break;
				}

				if( uploads[u].buffer.width != uploads[u].buffer.height ) {
					ri.Com_DPrintf( S_COLOR_YELLOW "Not square cubemap image %s\n", resolvedPath );
					break;
				}
				if( uploads[u].buffer.width != uploads[u].buffer.width ) {
					ri.Com_DPrintf( S_COLOR_YELLOW "Different cubemap image size: %s\n", resolvedPath );
					break;
				}

				image->width = image->width = T_PixelW( &uploads[u].buffer );
				image->height = image->height = T_PixelH( &uploads[u].buffer );
				image->samples = RT_NumberChannels( uploads[u].buffer.def );
				image->extension = extensionTGA;

				uploads[u].flags = cubemapSides[i][u].flags;
				uploadCount++;
			}
		}
		qStrSetLen( &resolvedPath, basePathLen ); // truncate the pathext + cubemap
		qStrSetNullTerm( &resolvedPath );
		if( uploadCount != 6 ) {
			ri.Com_DPrintf( S_COLOR_YELLOW "Missing image: %s\n", image->name.buf );
			__FreeImage( image );
			image = NULL;
			goto done;
		}
	} else {
		struct UploadImgBuffer *upload = &uploads[uploadCount++];
		upload->flags = flags;
		qStrSetNullTerm( &resolvedPath );
		if( ( ext == extensionPNG || ext == extensionJPG || ext == extensionTGA ) && T_LoadImageSTBI( resolvedPath.buf, &upload->buffer ) ) {
			image->width = image->width = T_PixelW( &upload->buffer );
			image->height = image->height = T_PixelH( &upload->buffer );
			image->samples = RT_NumberChannels( upload->buffer.def );
		} else if( ext == extensionWAL && T_LoadImageWAL( resolvedPath.buf, &upload->buffer ) ) {
			image->width = image->width = T_PixelW( &upload->buffer );
			image->height = image->height = T_PixelH( &upload->buffer );
			image->samples = RT_NumberChannels( upload->buffer.def );
		} else {
			ri.Com_Printf( S_COLOR_YELLOW "Missing image: %s\n", image->name.buf );
			__FreeImage( image );
			image = NULL;
			goto done;
		}
	}
	assert( uploadCount <= 6 );
	assert( ( flags & IT_CUBEMAP && uploadCount == 6 ) || ( !( flags & IT_CUBEMAP ) && uploadCount == 1 ) );

	const uint32_t mipSize = __R_calculateMipMapLevel( flags, uploads[0].buffer.width, uploads[0].buffer.height, minmipsize );
	image->mipNum = mipSize;
	const uint32_t destFormat = __R_GetImageFormat( image );

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			uint32_t queueFamilies[RI_QUEUE_LEN] = { 0 };
			VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
			VkImageCreateFlags flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT; // typeless
			const struct RIFormatProps_s *formatProps = GetRIFormatProps( destFormat );
			if( formatProps->blockWidth > 1 )
				flags |= VK_IMAGE_CREATE_BLOCK_TEXEL_VIEW_COMPATIBLE_BIT; // format can be used to create a view with an uncompressed format (1 texel covers 1 block)
			if( image->flags & IT_CUBEMAP )
				flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT; // allow cube maps
			info.flags = flags;
			info.imageType = VK_IMAGE_TYPE_2D;
			info.format = RIFormatToVK( destFormat );
			info.extent.width = image->width;
			info.extent.height = image->height;
			info.extent.depth = 1;
			info.mipLevels = mipSize;
			info.arrayLayers = ( image->flags & IT_CUBEMAP ) ? 6 : 1;
			info.samples = 1;
			info.tiling = VK_IMAGE_TILING_OPTIMAL;
			info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

			info.pQueueFamilyIndices = queueFamilies;
			VK_ConfigureImageQueueFamilies( &info, rsh.device.queues, RI_QUEUE_LEN, queueFamilies, RI_QUEUE_LEN );
			info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			// allocate vma and bind dedicated VMA
			VmaAllocationCreateInfo mem_reqs = { 0 };
			mem_reqs.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
			if( !VK_WrapResult( vmaCreateImage( rsh.device.vk.vmaAllocator, &info, &mem_reqs, &image->handle.vk.image, &image->handle.vk.allocation, NULL ) ) ) {
				ri.Com_Printf( S_COLOR_YELLOW "Failed to Create Image: %s\n", image->name.buf );
				__FreeImage( image );
				image = NULL;
				goto done;
			}
			if( vkSetDebugUtilsObjectNameEXT ) {
				VkDebugUtilsObjectNameInfoEXT debugName = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT, NULL, VK_OBJECT_TYPE_IMAGE, (uint64_t)image->handle.vk.image, name };
				VK_WrapResult( vkSetDebugUtilsObjectNameEXT( rsh.device.vk.device, &debugName ) );
			}

			// create desctipror
			VkImageViewUsageCreateInfo usageInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO };
			usageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;

			VkImageSubresourceRange subresource = {
				VK_IMAGE_ASPECT_COLOR_BIT, 0, info.mipLevels, 0, info.arrayLayers,
			};

			VkImageViewCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
			createInfo.pNext = &usageInfo;
			createInfo.viewType = ( image->flags & IT_CUBEMAP ) ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
			createInfo.format = info.format;
			createInfo.subresourceRange = subresource;
			createInfo.image = image->handle.vk.image;

			image->handle.cookie = hash_random();
			image->view.cookie = hash_random();
			VK_WrapResult( vkCreateImageView( rsh.device.vk.device, &createInfo, NULL, &image->view.vk.image ) );
			image->binding = RIDescriptorSampledImage( &rsh.device, &image->view, RI_RESOURCE_STATE_SHADER_RESOURCE );
			image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );
			assert( !RI_IsEmptyDescriptor( &image->samplerBinding ) );

			// RI_VK_InitImageView( &rsh.device, &createInfo, &image->binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL || DEVICE_IMPL_D3D12 )
	if( !RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			__R_CreateNativeTexture( image, destFormat, mipSize, image->width, image->height );
			image->binding = RIDescriptorSampledImage( &rsh.device, &image->view, RI_RESOURCE_STATE_SHADER_RESOURCE );
			image->samplerBinding = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( image->flags ) );
			assert( !RI_IsEmptyDescriptor( &image->samplerBinding ) );
		}
	}
#endif

	struct texture_buf_s transformBuffer = { 0 };
	for( size_t index = 0; index < uploadCount; index++ ) {
		const uint8_t channelCount = RT_NumberChannels( uploads[index].buffer.def );
		assert( image->samples == 0 || image->samples == channelCount );
		image->samples = channelCount;

		struct texture_buf_s *src = &uploads[index].buffer;
		if( uploads[index].flags & ( IT_FLIPX | IT_FLIPY | IT_FLIPDIAGONAL ) ) {
			struct texture_buf_desc_s desc = { .width = uploads[index].buffer.width, .height = uploads[index].buffer.height, .def = uploads[index].buffer.def, .alignment = 1 };
			T_ReallocTextureBuf( &transformBuffer, &desc );
			R_FlipTexture( uploads[index].buffer.buffer, transformBuffer.buffer, uploads[index].buffer.width, uploads[index].buffer.height, channelCount,
						   ( uploads[index].flags & IT_FLIPX ) ? true : false, ( uploads[index].flags & IT_FLIPY ) ? true : false, ( uploads[index].flags & IT_FLIPDIAGONAL ) ? true : false );
			src = &transformBuffer;
		}

		__R_UploadMipChain( image, index, 0, 0, src->width, src->height, channelCount, src->def->format, src->buffer, src->rowPitch );
	}

done:
	assert( uploadCount <= 6 );
	for( size_t i = 0; i < uploadCount; i++ ) {
		T_FreeTextureBuf( &uploads[i].buffer );
	}
	qStrFree( &resolvedPath );
	TracyCZoneEnd( ctx );
	return image;
}

//=======================================================

/*
 * R_InitNoTexture
 */
static void R_InitNoTexture( int *w, int *h, int *flags, int *samples )
{
	int x, y;
	uint8_t *data;
	uint8_t dottexture[8][8] = {
		{ 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 1, 1, 0, 0, 0, 0 }, { 0, 1, 1, 1, 1, 0, 0, 0 }, { 0, 1, 1, 1, 1, 0, 0, 0 },
		{ 0, 0, 1, 1, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0, 0, 0 },
	};

	//
	// also use this for bad textures, but without alpha
	//
	*w = *h = 8;
	*flags = 0;
	*samples = 3;

	// ch : check samples
	data = R_PrepareImageBuffer( QGL_CONTEXT_MAIN, TEXTURE_LOADING_BUF0, 8 * 8 * 3 );
	for( x = 0; x < 8; x++ ) {
		for( y = 0; y < 8; y++ ) {
			data[( y * 8 + x ) * 3 + 0] = dottexture[x & 3][y & 3] * 127;
			data[( y * 8 + x ) * 3 + 1] = dottexture[x & 3][y & 3] * 127;
			data[( y * 8 + x ) * 3 + 2] = dottexture[x & 3][y & 3] * 127;
		}
	}
}

/*
 * R_InitSolidColorTexture
 */
static uint8_t *R_InitSolidColorTexture( int *w, int *h, int *flags, int *samples, int color )
{
	uint8_t *data;

	//
	// solid color texture
	//
	*w = *h = 1;
	*flags = IT_NOPICMIP | IT_NOCOMPRESS;
	*samples = 3;

	// ch : check samples
	data = R_PrepareImageBuffer( QGL_CONTEXT_MAIN, TEXTURE_LOADING_BUF0, 1 * 1 * 3 );
	data[0] = data[1] = data[2] = color;
	return data;
}

/*
 * R_InitParticleTexture
 */
static void R_InitParticleTexture( int *w, int *h, int *flags, int *samples )
{
	int x, y;
	int dx2, dy, d;
	float dd2;
	uint8_t *data;

	//
	// particle texture
	//
	*w = *h = 16;
	*flags = IT_NOPICMIP | IT_NOMIPMAP;
	*samples = 4;

	data = R_PrepareImageBuffer( QGL_CONTEXT_MAIN, TEXTURE_LOADING_BUF0, 16 * 16 * 4 );
	for( x = 0; x < 16; x++ ) {
		dx2 = x - 8;
		dx2 = dx2 * dx2;

		for( y = 0; y < 16; y++ ) {
			dy = y - 8;
			dd2 = dx2 + dy * dy;
			d = 255 - 35 * sqrt( dd2 );
			data[( y * 16 + x ) * 4 + 3] = bound( 0, d, 255 );
		}
	}
}

/*
 * R_InitWhiteTexture
 */
static void R_InitWhiteTexture( int *w, int *h, int *flags, int *samples )
{
	R_InitSolidColorTexture( w, h, flags, samples, 255 );
}

/*
 * R_InitWhiteCubemapTexture
 */
static void R_InitWhiteCubemapTexture( int *w, int *h, int *flags, int *samples )
{
	int i;

	*w = *h = 1;
	*flags = IT_NOPICMIP | IT_NOCOMPRESS | IT_CUBEMAP;
	*samples = 3;

	for( i = 0; i < 6; i++ ) {
		uint8_t *data;
		data = R_PrepareImageBuffer( QGL_CONTEXT_MAIN, TEXTURE_LOADING_BUF0 + i, 1 * 1 * 3 );
		data[0] = data[1] = data[2] = 255;
	}
}

/*
 * R_InitGreyCubemapTexture
 */
static void R_InitGreyCubemapTexture( int *w, int *h, int *flags, int *samples )
{
	int i;

	*w = *h = 1;
	*flags = IT_NOPICMIP | IT_NOCOMPRESS | IT_CUBEMAP;
	*samples = 3;

	for( i = 0; i < 6; i++ ) {
		uint8_t *data;
		data = R_PrepareImageBuffer( QGL_CONTEXT_MAIN, TEXTURE_LOADING_BUF0 + i, 1 * 1 * 3 );
		data[0] = data[1] = data[2] = 127;
	}
}

/*
 * R_InitBlackTexture
 */
static void R_InitBlackTexture( int *w, int *h, int *flags, int *samples )
{
	R_InitSolidColorTexture( w, h, flags, samples, 0 );
}

/*
 * R_InitGreyTexture
 */
static void R_InitGreyTexture( int *w, int *h, int *flags, int *samples )
{
	R_InitSolidColorTexture( w, h, flags, samples, 127 );
}

/*
 * R_InitBlankBumpTexture
 */
static void R_InitBlankBumpTexture( int *w, int *h, int *flags, int *samples )
{
	uint8_t *data = R_InitSolidColorTexture( w, h, flags, samples, 128 );

	/*
		data[0] = 128;	// normal X
		data[1] = 128;	// normal Y
	*/
	data[2] = 255; // normal Z
	data[3] = 128; // height
}

/*
 * R_InitCoronaTexture
 */
static void R_InitCoronaTexture( int *w, int *h, int *flags, int *samples )
{
	int x, y, a;
	float dx, dy;
	uint8_t *data;

	//
	// light corona texture
	//
	*w = *h = 32;
	*flags = IT_SPECIAL;
	*samples = 4;

	data = R_PrepareImageBuffer( QGL_CONTEXT_MAIN, TEXTURE_LOADING_BUF0, 32 * 32 * 4 );
	for( y = 0; y < 32; y++ ) {
		dy = ( y - 15.5f ) * ( 1.0f / 16.0f );
		for( x = 0; x < 32; x++ ) {
			dx = ( x - 15.5f ) * ( 1.0f / 16.0f );
			a = (int)( ( ( 1.0f / ( dx * dx + dy * dy + 0.2f ) ) - ( 1.0f / ( 1.0f + 0.2 ) ) ) * 32.0f / ( 1.0f / ( 1.0f + 0.2 ) ) );
			clamp( a, 0, 255 );
			data[( y * 32 + x ) * 4 + 0] = data[( y * 32 + x ) * 4 + 1] = data[( y * 32 + x ) * 4 + 2] = a;
		}
	}
}

/*
 * R_ReleaseBuiltinImages
 */
static void R_ReleaseBuiltinImages( void )
{
	rsh.rawTexture = NULL;
	rsh.rawYUVTextures[0] = rsh.rawYUVTextures[1] = rsh.rawYUVTextures[2] = NULL;
	rsh.noTexture = NULL;
	rsh.whiteTexture = rsh.blackTexture = rsh.greyTexture = NULL;
	rsh.whiteCubemapTexture = NULL;
rsh.greyCubemapTexture = NULL;
	rsh.blankBumpTexture = NULL;
	rsh.particleTexture = NULL;
	rsh.coronaTexture = NULL;
}

void R_InitImages( void )
{
	assert( !r_imagesPool );

	r_imagesPool = Q_CreatePool( r_mempool, "Images" );
	r_imagesLock = ri.Mutex_Create();

	memset( images, 0, sizeof( images ) );

	// link images
	free_images = images;
	for( size_t i = 0; i < IMAGES_HASH_SIZE; i++ ) {
		images_hash_headnode[i].prev = &images_hash_headnode[i];
		images_hash_headnode[i].next = &images_hash_headnode[i];
	}
	for( size_t i = 0; i < MAX_GLIMAGES - 1; i++ ) {
		images[i].next = &images[i + 1];
	}

	rsh.rawTexture = R_CreateImage( "*** raw ***", 0, 0, 1, IT_SPECIAL, 1, IMAGE_TAG_BUILTIN, 3 );
	rsh.rawYUVTextures[0] = R_CreateImage( "*** rawyuv0 ***", 0, 0, 1, IT_SPECIAL, 1, IMAGE_TAG_BUILTIN, 1 );
	rsh.rawYUVTextures[1] = R_CreateImage( "*** rawyuv1 ***", 0, 0, 1, IT_SPECIAL, 1, IMAGE_TAG_BUILTIN, 1 );
	rsh.rawYUVTextures[2] = R_CreateImage( "*** rawyuv2 ***", 0, 0, 1, IT_SPECIAL, 1, IMAGE_TAG_BUILTIN, 1 );
	const struct {
		char *name;
		image_t **image;
		void ( *init )( int *w, int *h, int *flags, int *samples );
	} textures[] = { { "***r_notexture***", &rsh.noTexture, &R_InitNoTexture },
					 { "***r_whitetexture***", &rsh.whiteTexture, &R_InitWhiteTexture },
		{ "***r_whitecubemaptexture***", &rsh.whiteCubemapTexture, &R_InitWhiteCubemapTexture },
		{ "***r_greycubemaptexture***", &rsh.greyCubemapTexture, &R_InitGreyCubemapTexture },
					 { "***r_blacktexture***", &rsh.blackTexture, &R_InitBlackTexture },
					 { "***r_greytexture***", &rsh.greyTexture, &R_InitGreyTexture },
					 { "***r_blankbumptexture***", &rsh.blankBumpTexture, &R_InitBlankBumpTexture },
					 { "***r_particletexture***", &rsh.particleTexture, &R_InitParticleTexture },
					 { "***r_coronatexture***", &rsh.coronaTexture, &R_InitCoronaTexture } };

	for( size_t i = 0; i < Q_ARRAY_COUNT( textures ); i++ ) {
		int w, h, flags, samples;
		textures[i].init( &w, &h, &flags, &samples );

		image_t *image = R_LoadImage( textures[i].name, r_imageBuffers[QGL_CONTEXT_MAIN], w, h, flags, 1, IMAGE_TAG_BUILTIN, samples );

		if( textures[i].image ) {
			*( textures[i].image ) = image;
		}
	}
}

/*
 * R_TouchImage
 */
void R_TouchImage( image_t *image, int tags )
{
	if( !image ) {
		return;
	}

	image->tags |= tags;

	if( image->registrationSequence == rsh.registrationSequence ) {
		return;
	}

	image->registrationSequence = rsh.registrationSequence;
}

/*
 * R_FreeUnusedImagesByTags
 */
void R_FreeUnusedImagesByTags( int tags )
{
	TracyCZoneN( ctx, "R_FreeUnusedImagesByTags", 1 );
	int i;
	image_t *image;
	int keeptags = ~tags;

	for( i = 0, image = images; i < MAX_GLIMAGES; i++, image++ ) {
		if( qStrEmpty( image->name ) ) {
			// free image
			continue;
		}
		if( image->registrationSequence == rsh.registrationSequence ) {
			// we need this image
			continue;
		}

		image->tags &= keeptags;
		if( image->tags ) {
			// still used for a different purpose
			continue;
		}

		__FreeImage( image );
	}
	TracyCZoneEnd( ctx );
}

/*
 * R_FreeUnusedImages
 */
void R_FreeUnusedImages( void )
{
	R_FreeUnusedImagesByTags( ~IMAGE_TAG_BUILTIN );

	memset( rsh.cubemapGroups, 0, sizeof( rsh.cubemapGroups ) );
	rsh.numCubemapGroups = 0;
	rsh.fallbackCubemapTexture = NULL;	// freed by the tags pass above; kill the stale pointer
}

/*
 * R_ShutdownImages
 */
void R_ShutdownImages( void )
{
	TracyCZoneN( ctx, "R_ShutdownImages", 1 );
	int i;
	image_t *image;

	if( !r_imagesPool )
		return;

	for( size_t i = 0; i < IMAGE_SAMPLER_CACHE_SIZE; i++ ) {
		FreeRISampler( &rsh.device, &samplerCache[i] );
	}
	memset( samplerCache, 0, sizeof( samplerCache ) );
	memset( samplerConfigHash, 0, sizeof( samplerConfigHash ) );

	R_ReleaseBuiltinImages();

	for( i = 0, image = images; i < MAX_GLIMAGES; i++, image++ ) {
		if( qStrEmpty( image->name ) ) {
			// free texture
			continue;
		}
		__FreeImage( image );
	}

	R_FreeImageBuffers();

	ri.Mutex_Destroy( &r_imagesLock );

	Q_FreePool( r_imagesPool );
	r_imagesPool = NULL;
	TracyCZoneEnd( ctx );
}
