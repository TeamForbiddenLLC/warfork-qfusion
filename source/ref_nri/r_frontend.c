/*
Copyright (C) 2016 Victor Luchits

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

#include "r_frame_cmd_buffer.h"
#include "r_image.h"
#include "r_local.h"
#include "r_frontend.h"
#include "r_capture.h"

#include "ri_resource_upload.h"
#include "ri_types.h"
#include "ri_conversion.h"
#include "ri_swapchain.h"
#include "ri_renderer.h"
#include "ri_vk.h"
#include "ri_mtl.h"
#include "ri_d3d12.h"

#if ( DEVICE_IMPL_MTL )
// The game drives its own main loop (no Cocoa run loop), so nothing drains the thread's autorelease pool.
// Each frame is wrapped in an explicit pool: CAMetalDrawables from nextDrawable are autoreleased, and
// without draining they are never returned to the layer's drawable pool, so nextDrawable eventually blocks
// forever (the classic CAMetalLayer starvation hang). Push at frame begin, pop at frame end.
static void *s_mtlFramePool = NULL;
#endif

#include "stb_ds.h"
#include "tracy/TracyC.h"

static ref_frontend_t rrf;

static void __ShutdownSwapchainTexture();

static void __R_InitVolatileAssets( void )
{
	// init volatile data
	R_InitSkeletalCache();
	R_InitCoronas();
	R_InitCustomColors();

	rsh.envShader = R_LoadShader( "$environment", SHADER_TYPE_OPAQUE_ENV, true );
	rsh.skyShader = R_LoadShader( "$skybox", SHADER_TYPE_SKYBOX, true );
	rsh.whiteShader = R_LoadShader( "$whiteimage", SHADER_TYPE_2D, true );
	rsh.emptyFogShader = R_LoadShader( "$emptyfog", SHADER_TYPE_FOG, true );

	if( !rsh.nullVBO ) {
		rsh.nullVBO = R_InitNullModelVBO();
	}
	else {
		R_TouchMeshVBO( rsh.nullVBO );
	}

	if( !rsh.postProcessingVBO ) {
		rsh.postProcessingVBO = R_InitPostProcessingVBO();
	}
	else {
		R_TouchMeshVBO( rsh.postProcessingVBO );
	}
}

// Destroy the per-swapchain-image attachments (pogo buffers + depth image/view). Kept separate from
// the swapchain teardown so the resize path can rebuild attachments without recreating the surface.
static void __R_ShutdownSwapchainAttachments()
{
	// Iterate what was created, not the current image count: a resize can change the count before this runs.
	for( uint32_t i = 0; i < rsh.swapchainAttachmentNum; i++ ) {
		RI_PogoBufferDestroy( &rsh.device, &rsh.pogoBuffer[i] );
		FreeRITextureView( &rsh.device, &rsh.depthView[i] );
		FreeRITexture( &rsh.device, &rsh.depthTextures[i] );
	}
	rsh.swapchainAttachmentNum = 0;
	FreeRITextureView( &rsh.device, &rsh.fallbackBackbufferView );
	FreeRITexture( &rsh.device, &rsh.fallbackBackbuffer );
}

// Create the per-swapchain-image attachments (pogo buffers + depth image/view), sized to the current
// swapchain dimensions and count.
static void __R_CreateSwapchainAttachments()
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		uint32_t queueFamilies[RI_QUEUE_LEN] = { 0 };

		assert( RISwapchainGetImageCount( &rsh.swapchain ) > 0 );
		rsh.swapchainAttachmentNum = RISwapchainGetImageCount( &rsh.swapchain );
		for( uint32_t i = 0; i < RISwapchainGetImageCount( &rsh.swapchain ); i++ ) {
			RI_PogoBufferInit( &rsh.device, &rsh.pogoBuffer[i], rsh.swapchain.width, rsh.swapchain.height, POGO_BUFFER_TEXTURE_FORMAT );

			{
				VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
				info.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
				info.imageType = VK_IMAGE_TYPE_2D;
				info.extent.width = rsh.swapchain.width;
				info.extent.height = rsh.swapchain.height;
				info.extent.depth = 1;
				info.mipLevels = 1;
				info.arrayLayers = 1;
				info.samples = 1;
				info.tiling = VK_IMAGE_TILING_OPTIMAL;
				info.pQueueFamilyIndices = queueFamilies;
				VK_ConfigureImageQueueFamilies( &info, rsh.device.queues, RI_QUEUE_LEN, queueFamilies, RI_QUEUE_LEN );
				info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
				info.format = RIFormatToVK( RI_FORMAT_D32_SFLOAT );
				info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
				VmaAllocationCreateInfo mem_reqs = { 0 };
				mem_reqs.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
				VK_WrapResult( vmaCreateImage( rsh.device.vk.vmaAllocator, &info, &mem_reqs, &rsh.depthTextures[i].vk.image, &rsh.depthTextures[i].vk.allocation, NULL ) );
				RI_VK_SetObjectName( rsh.device.vk.device, VK_OBJECT_TYPE_IMAGE, (uint64_t)rsh.depthTextures[i].vk.image, "swapchain depth" );
			}
			{
				VkImageViewCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
				createInfo.format = RIFormatToVK( RI_FORMAT_D32_SFLOAT );
				createInfo.subresourceRange = (VkImageSubresourceRange){
					VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1,
				};
				createInfo.image = rsh.depthTextures[i].vk.image;
				createInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;

				VK_WrapResult( vkCreateImageView( rsh.device.vk.device, &createInfo, NULL, &rsh.depthView[i].vk.image ) );
			}
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		assert( RISwapchainGetImageCount( &rsh.swapchain ) > 0 );
		rsh.swapchainAttachmentNum = RISwapchainGetImageCount( &rsh.swapchain );
		for( uint32_t i = 0; i < RISwapchainGetImageCount( &rsh.swapchain ); i++ ) {
			RI_PogoBufferInit( &rsh.device, &rsh.pogoBuffer[i], rsh.swapchain.width, rsh.swapchain.height, POGO_BUFFER_TEXTURE_FORMAT );

			// Private depth attachment (GPU-only). The "view" is the texture itself for a plain 2D depth target.
			struct mtlc_texture_descriptor td = mtlc_texture_descriptor_texture_2d( RIFormatToMTL( RI_FORMAT_D32_SFLOAT ), rsh.swapchain.width, rsh.swapchain.height, false );
			mtlc_texture_descriptor_set_usage( td, MTLC_TEXTURE_USAGE_RENDER_TARGET );
			mtlc_texture_descriptor_set_storage_mode( td, MTLC_STORAGE_MODE_PRIVATE );
			struct mtlc_texture depth = mtlc_device_new_texture( rsh.device.mtl.device, td );
			rsh.depthTextures[i].mtl.texture = depth;
			rsh.depthTextures[i].mtl.fmt = RIFormatToMTL( RI_FORMAT_D32_SFLOAT );
			rsh.depthView[i].mtl.texture = depth;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		assert( RISwapchainGetImageCount( &rsh.swapchain ) > 0 );
		rsh.swapchainAttachmentNum = RISwapchainGetImageCount( &rsh.swapchain );
		const struct RITextureDesc_s depthDesc = { .width = rsh.swapchain.width, .height = rsh.swapchain.height, .format = RI_FORMAT_D32_SFLOAT, .usage = RI_USAGE_DEPTH_STENCIL_ATTACHMENT };
		for( uint32_t i = 0; i < rsh.swapchainAttachmentNum; i++ ) {
			RI_PogoBufferInit( &rsh.device, &rsh.pogoBuffer[i], rsh.swapchain.width, rsh.swapchain.height, POGO_BUFFER_TEXTURE_FORMAT );
			if( InitRITexture( &rsh.device, &depthDesc, &rsh.depthTextures[i] ) != RI_SUCCESS ||
				InitRITextureView( &rsh.device, &depthDesc, &rsh.depthTextures[i], &rsh.depthView[i] ) != RI_SUCCESS )
				ri.Com_Error( ERR_FATAL, "D3D12: could not create the swapchain depth buffer" );
		}
	}
#endif
}

#if ( DEVICE_IMPL_VULKAN )
// Lazily created the first time an acquire fails, sized and formatted like the swapchain images so every
// pipeline built against the swapchain format stays valid. Freed with the other swapchain attachments.
static void __R_EnsureFallbackBackbuffer()
{
	if( rsh.fallbackBackbuffer.vk.image )
		return;
	uint32_t queueFamilies[RI_QUEUE_LEN] = { 0 };
	VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	info.imageType = VK_IMAGE_TYPE_2D;
	info.format = rsh.swapchain.vk.imageFormat;
	info.extent.width = rsh.swapchain.width;
	info.extent.height = rsh.swapchain.height;
	info.extent.depth = 1;
	info.mipLevels = 1;
	info.arrayLayers = 1;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	info.pQueueFamilyIndices = queueFamilies;
	VK_ConfigureImageQueueFamilies( &info, rsh.device.queues, RI_QUEUE_LEN, queueFamilies, RI_QUEUE_LEN );
	info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	VmaAllocationCreateInfo memReqs = { 0 };
	memReqs.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
	VK_WrapResult( vmaCreateImage( rsh.device.vk.vmaAllocator, &info, &memReqs, &rsh.fallbackBackbuffer.vk.image, &rsh.fallbackBackbuffer.vk.allocation, NULL ) );
	RI_VK_SetObjectName( rsh.device.vk.device, VK_OBJECT_TYPE_IMAGE, (uint64_t)rsh.fallbackBackbuffer.vk.image, "fallback backbuffer" );

	VkImageViewCreateInfo viewInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	viewInfo.image = rsh.fallbackBackbuffer.vk.image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = rsh.swapchain.vk.imageFormat;
	viewInfo.subresourceRange = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
	VK_WrapResult( vkCreateImageView( rsh.device.vk.device, &viewInfo, NULL, &rsh.fallbackBackbufferView.vk.image ) );
}

// Rebuilds an out-of-date swapchain in place. Attachments are only recreated when the swapchain
// actually was (a zero-sized, e.g. minimized, surface leaves everything as-is and stays out of date).
static void __R_RebuildSwapchain()
{
	WaitRIQueueIdle( &rsh.device, &rsh.device.queues[RI_QUEUE_GRAPHICS] );
	const uint16_t oldWidth = rsh.swapchain.width;
	const uint16_t oldHeight = rsh.swapchain.height;
	const uint32_t oldImageCount = RISwapchainGetImageCount( &rsh.swapchain );
	if( RISwapchainResize( &rsh.device, &rsh.swapchain, rsh.swapchain.width, rsh.swapchain.height ) <= 0 )
		return;
	if( oldWidth != rsh.swapchain.width || oldHeight != rsh.swapchain.height || oldImageCount != RISwapchainGetImageCount( &rsh.swapchain ) ||
		rsh.swapchainAttachmentNum == 0 ) {
		__R_ShutdownSwapchainAttachments();
		__R_CreateSwapchainAttachments();
	}
}
#endif

static void __ShutdownSwapchainTexture()
{
	if( IsRISwapchainValid( &rsh.swapchain ) ) {
		__R_ShutdownSwapchainAttachments();
		FreeRISwapchain( &rsh.device, &rsh.swapchain );
	}
}

#if ( DEVICE_IMPL_VULKAN )

static int __VK_OrderPhysicaAdapter( const void *a, const void *b )
{
	const struct RIPhysicalAdapter_s *a1 = a;
	const struct RIPhysicalAdapter_s *b2 = b;
	if( a1->type > b2->type )
		return 1;
	if( a1->type < b2->type )
		return -1;
	if( a1->presetLevel > b2->presetLevel )
		return 1;
	if( a1->presetLevel < b2->presetLevel )
		return -1;
	return a1->videoMemorySize > b2->videoMemorySize;
}

#endif

rserr_t RF_Init( const char *applicationName, const char *screenshotPrefix, int startupColor,
	int iconResource, const int *iconXPM,
	void *hinstance, void *wndproc, void *parenthWnd, 
	bool verbose )
{
	memset( &rsh, 0, sizeof( rsh ) );
	memset( &rf, 0, sizeof( rf ) );
	memset( &rrf, 0, sizeof( rrf ) );

	rsh.registrationSequence = 1;
	rsh.registrationOpen = false;

	rsh.worldModelSequence = 1;

	rf.swapInterval = -1;
	rf.speedsMsgLock = ri.Mutex_Create();
	rf.debugSurfaceLock = ri.Mutex_Create();

	r_mempool = R_AllocPool( NULL, "Rendering Frontend" );
	rserr_t err = R_Init( applicationName, screenshotPrefix, startupColor,
		iconResource, iconXPM, hinstance, wndproc, parenthWnd, verbose );

	if( !applicationName ) applicationName = "Qfusion";
	if( !screenshotPrefix ) screenshotPrefix = "";

	R_WIN_Init(applicationName, hinstance, wndproc, parenthWnd, iconResource, iconXPM);

#ifndef NDEBUG
	const uint32_t enableValidation = 1;
#else
	const uint32_t enableValidation = 0;
#endif
	struct RIBackendInit_s backendInit = { 0 };
	backendInit.applicationName = applicationName;
#if ( DEVICE_IMPL_MTL )
	backendInit.api = RI_DEVICE_API_MTL;
	backendInit.mtl.enableValidationLayer = enableValidation;
#elif ( DEVICE_IMPL_D3D12 )
	backendInit.api = RI_DEVICE_API_D3D12;
	backendInit.d3d12.enableValidationLayer = enableValidation;
#else
	backendInit.api = RI_DEVICE_API_VK;
	backendInit.vk.enableValidationLayer = enableValidation;
#endif

	if( InitRIRenderer( &backendInit ) != RI_SUCCESS ) {
		Com_Printf( S_COLOR_RED "RF_Init: failed to initialize RI renderer backend\n" );
		R_WIN_Shutdown();
		return rserr_unknown;
	}

	uint32_t numAdapters = 0;
	if( EnumerateRIAdapters( NULL, &numAdapters ) != RI_SUCCESS ) {
		Com_Printf( S_COLOR_RED "RF_Init: failed to enumerate GPU adapters\n" );
		ShutdownRIRenderer();
		R_WIN_Shutdown();
		return rserr_unknown;
	}
	if( numAdapters == 0 ) {
		Com_Printf( S_COLOR_RED "RF_Init: no compatible GPU adapters found\n" );
		ShutdownRIRenderer();
		R_WIN_Shutdown();
		return rserr_unknown;
	}
	struct RIPhysicalAdapter_s *physicalAdapters = alloca( sizeof( struct RIPhysicalAdapter_s ) * numAdapters );
	if( EnumerateRIAdapters( physicalAdapters, &numAdapters ) != RI_SUCCESS ) {
		Com_Printf( S_COLOR_RED "RF_Init: failed to query GPU adapter details\n" );
		ShutdownRIRenderer();
		R_WIN_Shutdown();
		return rserr_unknown;
	}

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		for( uint32_t i = 0; i < numAdapters; i++ ) {
			const struct RIPhysicalAdapter_s *a = &physicalAdapters[i];
			Com_Printf( "RI Adapter[%u]: %s (vendor=%u, device=0x%04x, type=%u, VK %u.%u.%u, swapchain=%u, vk13=%u)\n",
						i, a->name, (unsigned)a->vendor, (unsigned)a->deviceId, (unsigned)a->type,
						VK_API_VERSION_MAJOR( a->vk.apiVersion ),
						VK_API_VERSION_MINOR( a->vk.apiVersion ),
						VK_API_VERSION_PATCH( a->vk.apiVersion ),
						(unsigned)a->vk.isSwapChainSupported,
						(unsigned)a->vk.isVulkan13Supported );
		}
	}
#endif

	uint32_t selectedAdapterIdx = 0;
	for( uint32_t i = 1; i < numAdapters; i++ ) {
		const struct RIPhysicalAdapter_s *cand = &physicalAdapters[i];
		const struct RIPhysicalAdapter_s *best = &physicalAdapters[selectedAdapterIdx];
#if ( DEVICE_IMPL_VULKAN )
		if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
			const bool candEligible = cand->vk.isSwapChainSupported && cand->vk.isVulkan13Supported;
			const bool bestEligible = best->vk.isSwapChainSupported && best->vk.isVulkan13Supported;
			if( candEligible != bestEligible ) {
				if( candEligible )
					selectedAdapterIdx = i;
				continue;
			}
		}
#endif
		if( cand->type != best->type ) {
			if( cand->type > best->type )
				selectedAdapterIdx = i;
			continue;
		}
		if( cand->presetLevel != best->presetLevel ) {
			if( cand->presetLevel > best->presetLevel )
				selectedAdapterIdx = i;
			continue;
		}
		if( cand->videoMemorySize != best->videoMemorySize ) {
			if( cand->videoMemorySize > best->videoMemorySize )
				selectedAdapterIdx = i;
			continue;
		}
#if ( DEVICE_IMPL_VULKAN )
		if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
			if( cand->vk.apiVersion != best->vk.apiVersion ) {
				if( cand->vk.apiVersion > best->vk.apiVersion )
					selectedAdapterIdx = i;
				continue;
			}
		}
#endif
		if( cand->systemMemorySize > best->systemMemorySize )
			selectedAdapterIdx = i;
	}
	Com_Printf( "RI Selected Adapter[%u]: %s\n", selectedAdapterIdx, physicalAdapters[selectedAdapterIdx].name );

	struct RIDeviceDesc_s deviceInit = { 0 };
	deviceInit.physicalAdapter = &physicalAdapters[selectedAdapterIdx];
	deviceInit.enableAccelStructures = r_accelStructures->integer != 0;
	if( InitRIDevice( &deviceInit, &rsh.device ) != RI_SUCCESS ) {
		Com_Printf( S_COLOR_RED "RF_Init: failed to initialize device for adapter '%s'\n", physicalAdapters[selectedAdapterIdx].name );
		ShutdownRIRenderer();
		R_WIN_Shutdown();
		return rserr_unknown;
	}

	rf.applicationName = R_CopyString( applicationName );
	rf.screenshotPrefix = R_CopyString( screenshotPrefix );
	rf.startupColor = startupColor;

	// create the render window with a surface matching the compiled backend
	win_init_t winInit = {
#if ( DEVICE_IMPL_MTL )
		.backend = VID_WINDOW_METAL,
#elif ( DEVICE_IMPL_D3D12 )
		.backend = VID_WINDOW_D3D12,
#else
		.backend = VID_WINDOW_VULKAN,
#endif
		.x = vid_xpos->integer,
		.y = vid_ypos->integer,
		.width = vid_width->integer,
		.height = vid_height->integer,
	};
	if( !R_WIN_InitWindow( &winInit ) ) {
		ri.Com_Error( ERR_DROP, "failed to create window" );
		return rserr_unknown;
	}

	rsh.shadowSamplerDescriptor = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( IT_DEPTHCOMPARE | IT_SPECIAL | IT_DEPTH ) );

	struct RIScratchAllocDesc_s scratchDesc = { .blockSize = UBOBlockerBufferSize, .alignmentReq = UBOBlockerBufferAlignmentReq, .alloc = RIUniformScratchAllocHandler };
	for( size_t i = 0; i < NUMBER_FRAMES_FLIGHT; i++ ) {
		InitRIScratchAlloc( &rsh.device, &rsh.frameSets[i].uboScratchAlloc, &scratchDesc );
	}

	if( err != rserr_ok ) {
		return err;
	}

	RI_InitResourceUploader( &rsh.device, &rsh.uploader );

	InitRICommandRingBuffer( &rsh.device, &rsh.device.queues[RI_QUEUE_GRAPHICS], &rsh.graphicsCmdRing, NUMBER_FRAMES_FLIGHT, NUMBER_SUBFRAMES_FLIGHT, true );
	if( InitRITimeline( &rsh.device, &rsh.frameTimeline ) != RI_SUCCESS ) {
		Com_Printf( S_COLOR_RED "RF_Init: failed to initialize frame timeline\n" );
		FreeRICommandRingBuffer( &rsh.device, &rsh.graphicsCmdRing );
		RI_FreeResourceUploader( &rsh.device, &rsh.uploader );
		for( size_t i = 0; i < NUMBER_FRAMES_FLIGHT; i++ ) {
			FreeRIScratchAlloc( &rsh.device, &rsh.frameSets[i].uboScratchAlloc );
		}
		R_WIN_Shutdown();
		FreeRIDevice( &rsh.device );
		ShutdownRIRenderer();
		return rserr_unknown;
	}
	
	RP_Init();

	R_InitVBO();

	R_InitImages();

	R_InitShaders();

	R_InitCinematics();

	R_InitSkinFiles();

	R_InitModels();

	R_ClearScene();

	__R_InitVolatileAssets();

	R_ClearRefInstStack();

	R_InitDrawLists();

	return rserr_ok;
}

rserr_t RF_SetMode( int x, int y, int width, int height, int displayFrequency, bool fullScreen, bool stereo )
{
	WaitRIQueueIdle( &rsh.device, &rsh.device.queues[RI_QUEUE_GRAPHICS] );
	TracyCZoneN( ctx, "RF_SetMode", 1 );

	if( fullScreen ) {
		if( !R_WIN_SetFullscreen( displayFrequency, width, height ) ) {
			fullScreen = false;
		}
	}
	if( !fullScreen )
		R_WIN_SetWindowed( x, y, width, height );

	win_handle_t handle = { 0 };
	if( !R_WIN_GetWindowHandle( &handle ) ) {
		ri.Com_Error( ERR_DROP, "failed to resolve window handle" );
		return rserr_unknown;
	}
	{
		struct RIWindowHandle_s windowHandle = { 0 };

		switch( handle.winType ) {
			case VID_WINDOW_WAYLAND:
				windowHandle.type = RI_WINDOW_WAYLAND;
				windowHandle.wayland.surface = handle.window.wayland.surface;
				windowHandle.wayland.display = handle.window.wayland.display;
				break;
			case VID_WINDOW_TYPE_X11:
				windowHandle.type = RI_WINDOW_X11;
				windowHandle.x11.window = handle.window.x11.window;
				windowHandle.x11.dpy = handle.window.x11.dpy;
				break;
			case VID_WINDOW_WIN32:
				windowHandle.type = RI_WINDOW_WIN32;
				windowHandle.windows.hwnd = handle.window.win.hwnd;
				break;
			case VID_WINDOW_OSX:
				windowHandle.type = RI_WINDOW_METAL;
				windowHandle.metal.caMetalLayer = handle.window.osx.metalLayer;
				break;
			default:
				assert( false );
				break;
		}

		__ShutdownSwapchainTexture();
		struct RISwapchainDesc_s swapchainInit = { 0 };
		swapchainInit.windowHandle = &windowHandle;
		swapchainInit.requestImageCount = 3;
		swapchainInit.queue = &rsh.device.queues[RI_QUEUE_GRAPHICS];
		swapchainInit.width = width;
		swapchainInit.height = height;
		swapchainInit.format = RI_SWAPCHAIN_BT709_G22_8BIT;
		swapchainInit.vsync = r_swapinterval->integer != 0;
		rf.swapInterval = swapchainInit.vsync ? 1 : 0;
		if( InitRISwapchain( &rsh.device, &swapchainInit, &rsh.swapchain ) != RI_SUCCESS ) {
			Com_Printf( S_COLOR_RED "RF_SetMode: failed to create the swapchain\n" );
			return rserr_unknown;
		}
		rsh.postProcessingSampler = RIDescriptorSampler( &rsh.device, R_ResolveSamplerDescriptor( IT_NOFILTERING ) );

		__R_CreateSwapchainAttachments();
	}

	memset( rrf.customColors, 0, sizeof( rrf.customColors ) );

	RB_Shutdown();
	RB_Init();

	TracyCZoneEnd( ctx );
	return rserr_ok;
}

rserr_t RF_SetWindow( void *hinstance, void *wndproc, void *parenthWnd )
{
	assert( false );
	return rserr_ok;
}

void RF_AppActivate( bool active, bool destroy ) {}

void RF_Shutdown( bool verbose )
{
	// RF_AdapterShutdown( &rrf.adapter );
	memset( &rrf, 0, sizeof( rrf ) );
	WaitRIQueueIdle( &rsh.device, &rsh.device.queues[RI_QUEUE_GRAPHICS] );
	WaitRIQueueIdle( &rsh.device, &rsh.device.queues[RI_QUEUE_COPY] );

	Cmd_RemoveCommand( "modellist" );
	Cmd_RemoveCommand( "screenshot" );
	Cmd_RemoveCommand( "envshot" );
	Cmd_RemoveCommand( "imagelist" );
	Cmd_RemoveCommand( "gfxinfo" );
	Cmd_RemoveCommand( "shaderdump" );
	Cmd_RemoveCommand( "shaderlist" );
	Cmd_RemoveCommand( "glslprogramlist" );
	Cmd_RemoveCommand( "cinlist" );

	// kill volatile data
	RI_FreeResourceUploader( &rsh.device, &rsh.uploader );

	// drain any in-flight frame work before tearing the timeline down
	RITimelineWait( &rsh.device, &rsh.frameTimeline, RITimelinePending( &rsh.frameTimeline ) );
	FreeRITimeline( &rsh.device, &rsh.frameTimeline );
	FreeRIGpuProfiler( &rsh.device, &rsh.gpuProfiler );
	FreeRICommandRingBuffer( &rsh.device, &rsh.graphicsCmdRing );

	R_DestroyVolatileAssets();

	R_ShutdownModels();

	R_ShutdownSkinFiles();

	R_ShutdownVBO();

	R_ShutdownShaders();

	R_ShutdownCinematics();

	R_ShutdownImages();

	R_ShutdownPortals();

	R_ShutdownShadows();

	RP_Shutdown();

	RB_Shutdown();

	R_DisposeScene( &rsc );

	for( size_t i = 0; i < NUMBER_FRAMES_FLIGHT; i++ ) {
		struct r_frame_set_s *frameSet = &rsh.frameSets[i];
		FreeRIScratchAlloc( &rsh.device, &frameSet->uboScratchAlloc );
		RIDrainFreeList( &rsh.device, &frameSet->freeList );
		arrfree( frameSet->freeList );
		memset( frameSet, 0, sizeof( struct r_frame_set_s ) );
	}
	__ShutdownSwapchainTexture();

	ri.Mutex_Destroy( &rf.speedsMsgLock );
	ri.Mutex_Destroy( &rf.debugSurfaceLock );

	R_FreePool( &r_mempool );

	R_WIN_Shutdown();
	FreeRIDevice( &rsh.device );
	ShutdownRIRenderer();
}

static void RF_CheckCvars( void )
{
	TracyCZoneN( ctx, "RF_CheckCvars", 1 );
	// disallow bogus r_maxfps values, reset to default value instead
	if( r_maxfps->modified ) {
		if( r_maxfps->integer <= 0 ) {
			Cvar_ForceSet( r_maxfps->name, r_maxfps->dvalue );
		}
		r_maxfps->modified = false;
	}

	// update gamma
	// if( r_gamma->modified )
	// {
	// 	r_gamma->modified = false;
	// 	rrf.adapter.cmdPipe->SetGamma( rrf.adapter.cmdPipe, r_gamma->value );
	// }
	//
	if( r_texturefilter->modified ) {
		r_texturefilter->modified = false;
		R_AnisotropicFilter( r_texturefilter->integer );
		// rrf.adapter.cmdPipe->SetTextureFilter( rrf.adapter.cmdPipe, r_texturefilter->integer );
	}

	if( r_wallcolor->modified || r_floorcolor->modified ) {
		vec3_t wallColor, floorColor;

		sscanf( r_wallcolor->string, "%3f %3f %3f", &wallColor[0], &wallColor[1], &wallColor[2] );
		sscanf( r_floorcolor->string, "%3f %3f %3f", &floorColor[0], &floorColor[1], &floorColor[2] );

		r_wallcolor->modified = r_floorcolor->modified = false;

		for( size_t i = 0; i < 3; i++ ) {
			rsh.wallColor[i] = bound( 0, floor( wallColor[i] ) / 255.0, 1.0 );
			rsh.floorColor[i] = bound( 0, floor( floorColor[i] ) / 255.0, 1.0 );
		}
		// rrf.adapter.cmdPipe->SetWallFloorColors( rrf.adapter.cmdPipe, wallColor, floorColor );
	}

	// texturemode stuff
	if( r_texturemode->modified ) {
		r_texturemode->modified = false;
		R_TextureMode( r_texturemode->string );
	}

	// keep r_outlines_cutoff value in sane bounds to prevent wallhacking
	if( r_outlines_scale->modified ) {
		if( r_outlines_scale->value < 0 ) {
			Cvar_ForceSet( r_outlines_scale->name, "0" );
		} else if( r_outlines_scale->value > 3 ) {
			Cvar_ForceSet( r_outlines_scale->name, "3" );
		}
		r_outlines_scale->modified = false;
	}
	TracyCZoneEnd( ctx );
}

// Reports the newest finished frame and opens the profiler for this one. The caller has already waited for
// this frame set's previous submit, so its queries are free to reuse.
static void __R_GpuProfilerBeginFrame( void )
{
	if( !r_gpuProfiler->integer )
		return;

	if( rsh.gpuProfiler.numSlots == 0 ) {
		InitRIGpuProfiler( &rsh.device, NUMBER_FRAMES_FLIGHT, &rsh.gpuProfiler );
		if( !rsh.gpuProfiler.enabled )
			Com_Printf( S_COLOR_YELLOW "r_gpuProfiler: GPU timestamps are not supported on this device\n" );
	}

	RIGpuProfilerResolve( &rsh.device, &rsh.gpuProfiler, RITimelineCompleted( &rsh.device, &rsh.frameTimeline ) );

	const unsigned int time = ri.Sys_Milliseconds();
	if( time - rsh.gpuProfilerPrintTime >= 1000 ) {
		rsh.gpuProfilerPrintTime = time;
		if( rsh.gpuProfiler.resultsTimeline )
			Com_Printf( "GPU frame %.2f ms, idle gap %.2f ms\n", rsh.gpuProfiler.frameMs, rsh.gpuProfiler.gapMs );
		if( r_gpuProfiler->integer > 1 ) {
			for( size_t i = 0; i < arrlen( rsh.gpuProfiler.results ); i++ ) {
				const struct RIGpuPassTiming_s *pass = &rsh.gpuProfiler.results[i];
				Com_Printf( "  %*s%-16s %.3f ms\n", (int)pass->depth * 2, "", pass->name, pass->ms );
			}
		}
		struct RIMemoryStats_s mem;
		if( RIQueryMemoryStats( &rsh.device, &mem ) ) {
			const double toMiB = 1.0 / ( 1024.0 * 1024.0 );
			Com_Printf( "VRAM %.0f / %.0f MiB, system %.0f / %.0f MiB, allocator %.0f MiB used of %.0f MiB held%s\n", mem.localUsage * toMiB, mem.localBudget * toMiB,
						mem.nonLocalUsage * toMiB, mem.nonLocalBudget * toMiB, mem.allocatorAllocationBytes * toMiB, mem.allocatorBlockBytes * toMiB,
						mem.estimated ? " (estimated)" : "" );
		}
	}

	// the submit in RF_EndFrame takes the next timeline value
	RIGpuProfilerBeginFrame( &rsh.device, &rsh.gpuProfiler, rsh.frameSetCount % NUMBER_FRAMES_FLIGHT, RITimelinePending( &rsh.frameTimeline ) + 1 );
	RIGpuProfilerBeginScope( &rsh.device, &rsh.gpuProfiler, &rsh.primary.cmds[0], "Frame" );
}

void RF_BeginFrame( float cameraSeparation, bool forceClear, bool forceVsync )
{
	TracyCZoneN( ctx, "RF_BeginFrame", 1 );
	RF_CheckCvars();

	// A screenshot recorded in an earlier frame is saved once the GPU has actually run the copy. Polling
	// here keeps the capture off the frame's critical path.
	if( rsh.screenshot.state == CAPTURE_STATE_FINISH_SCREENSHOT &&
		RITimelineCompleted( &rsh.device, &rsh.frameTimeline ) >= rsh.screenshot.single.frameCnt ) {
		R_CaptureFinishScreenshot();
	}

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		// A prior acquire/present reported the swapchain out of date (e.g. a compositor/DPI change that
		// bypassed RF_SetMode). Rebuild it in place before starting the frame. WaitRIQueueIdle guarantees
		// the GPU is done with the retiring images/views; attachments are rebuilt to match the new count.
		const int swapInterval = ( r_swapinterval->integer || forceVsync ) ? 1 : 0;
		if( swapInterval != rf.swapInterval ) {
			rf.swapInterval = swapInterval;
			RISwapchainSetVsync( &rsh.swapchain, swapInterval != 0 );
		}
		if( rsh.swapchain.vk.outOfDate && IsRISwapchainValid( &rsh.swapchain ) ) {
			__R_RebuildSwapchain();
		}
	}
#endif

#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		const int swapInterval = ( r_swapinterval->integer || forceVsync ) ? 1 : 0;
		if( swapInterval != rf.swapInterval ) {
			rf.swapInterval = swapInterval;
			RISwapchainSetVsync( &rsh.swapchain, swapInterval != 0 );
		}
	}
#endif

	AdvanceRICommandRingBuffer(&rsh.graphicsCmdRing);

	// run cinematic passes on shaders
	R_RunAllCinematics();
	struct r_frame_set_s *activeSet = R_GetActiveFrameSet();

	arrsetlen( rsh.secondary, 0 );
	rsh.primary = GetRICommandRingElement(&rsh.device, &rsh.graphicsCmdRing, 1);
	WaitRICommandRingElement(&rsh.device, &rsh.primary);
	if( !RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		// No per-element fences on Metal and D3D12: wait for the frame that last used this frame set instead. Everything
		// recycled below (free list, uniform scratch, profiler samples) depends on it.
		const uint64_t nextValue = RITimelinePending( &rsh.frameTimeline ) + 1;
		if( nextValue > NUMBER_FRAMES_FLIGHT )
			RITimelineWait( &rsh.device, &rsh.frameTimeline, nextValue - NUMBER_FRAMES_FLIGHT );
	}
	ResetRIPool(&rsh.device, rsh.primary.pool);
	BeginRICmd(&rsh.device, &rsh.primary.cmds[0]);
	rsh.frameActive = true;
	__R_GpuProfilerBeginFrame();

	memset( &rsh.frame, 0, sizeof( rsh.frame ) ); // reset the primary cmd buffer
	rsh.frame.handle = rsh.primary.cmds[0];
#if ( DEVICE_IMPL_VULKAN || DEVICE_IMPL_D3D12 )
	if( !RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			RIDrainFreeList( &rsh.device, &activeSet->freeList );
			RIResetScratchAlloc( &rsh.device, &activeSet->uboScratchAlloc );
			rsh.swapchainIndex = RISwapchainAcquireNextTexture( &rsh.device, &rsh.swapchain );
#if ( DEVICE_IMPL_VULKAN )
			if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
				if( rsh.swapchain.vk.acquireFailed && rsh.swapchain.vk.outOfDate ) {
					// Rebuild and retry once so an ordinary resize doesn't cost a frame.
					__R_RebuildSwapchain();
					if( !rsh.swapchain.vk.outOfDate )
						rsh.swapchainIndex = RISwapchainAcquireNextTexture( &rsh.device, &rsh.swapchain );
				}
				if( rsh.swapchain.vk.acquireFailed ) {
					// Still no image: record the frame into an image we own. The submit skips the acquire wait
					// and the present, so nothing reaches the screen, but nothing touches an unowned image either.
					__R_EnsureFallbackBackbuffer();
				}
			}
#endif
			const struct RITexture_s backbuffer = R_FrameBackbufferTexture();
			const struct RITextureView_s backbufferView = R_FrameBackbufferView();

			{
				const struct RITexture_s depth = rsh.depthTextures[rsh.swapchainIndex];
				struct RIImageBarrier_s barriers[4] = {
					{
						.texture = &backbuffer,
						.before = RI_RESOURCE_STATE_UNDEFINED,
						// Must match the acquire semaphore's wait stage so the layout transition is ordered after it.
						// It also covers a previous frame's writes when this is the fallback image.
						.beforeStages = RI_BARRIER_STAGE_COLOR_ATTACHMENT,
						.after = RI_RESOURCE_STATE_RENDER_TARGET_READ,
						.aspect = RI_BARRIER_ASPECT_COLOR,
					},
					{
						// Reused by later frames on the same queue; order this frame's clear after the previous
						// user's depth writes (the acquire semaphore only gates COLOR_ATTACHMENT_OUTPUT).
						.texture = &depth,
						.before = RI_RESOURCE_STATE_UNDEFINED,
						.beforeStages = RI_BARRIER_STAGE_DEPTH_STENCIL,
						.after = RI_RESOURCE_STATE_DEPTH_WRITE,
						.aspect = RI_BARRIER_ASPECT_DEPTH,
					},
				};
				RI_PogoBufferResetBarriers( rsh.pogoBuffer + rsh.swapchainIndex, barriers + 2 );
				RICmdBarrier( &rsh.device, &rsh.frame.handle, &( struct RIBarrierGroupDesc_s ){ .imageBarriers = barriers, .numImageBarriers = Q_ARRAY_COUNT( barriers ) } );
			}
			{

				enum RI_Format_e attachments[] = { rsh.swapchain.format };
				FR_ConfigurePipelineAttachment( &rsh.frame.pipeline, attachments, Q_ARRAY_COUNT( attachments ), RI_FORMAT_D32_SFLOAT );

				struct RIViewport_s viewport = { 0 };
				viewport.x = 0;
				viewport.y = 0;
				viewport.width = rsh.swapchain.width;
				viewport.height = rsh.swapchain.height;
				viewport.depthMax = 1.0f;
				viewport.originBottomLeft = true;
				FR_CmdSetViewport( &rsh.frame, viewport );

				struct RIRect_s rect = { 0 };
				rect.width = viewport.width;
				rect.height = viewport.height;
				FR_CmdSetScissor( &rsh.frame, rect );

				FR_CmdBeginRendering( &rsh.device, &rsh.frame, &( struct RIRenderingDesc_s ){
					.width = rsh.swapchain.width,
					.height = rsh.swapchain.height,
					.colorNum = 1,
					.colors = { { .view = backbufferView, .clear = true } },
					.hasDepth = true,
					.depth = { .view = rsh.depthView[rsh.swapchainIndex], .clear = true },
				} );
			}
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			// Balances objc_autoreleasePoolPop in RF_EndFrame; must wrap nextDrawable (see s_mtlFramePool note).
			s_mtlFramePool = objc_autoreleasePoolPush();
			RIDrainFreeList( &rsh.device, &activeSet->freeList );
			RIResetScratchAlloc( &rsh.device, &activeSet->uboScratchAlloc );
			rsh.swapchainIndex = RISwapchainAcquireNextTexture( &rsh.device, &rsh.swapchain );

			enum RI_Format_e attachments[] = { rsh.swapchain.format };
			FR_ConfigurePipelineAttachment( &rsh.frame.pipeline, attachments, Q_ARRAY_COUNT( attachments ), RI_FORMAT_D32_SFLOAT );

			struct RIViewport_s viewport = { 0 };
			viewport.width = rsh.swapchain.width;
			viewport.height = rsh.swapchain.height;
			viewport.depthMax = 1.0f;
			viewport.originBottomLeft = true;
			FR_CmdSetViewport( &rsh.frame, viewport );

			struct RIRect_s rect = { 0 };
			rect.width = viewport.width;
			rect.height = viewport.height;
			FR_CmdSetScissor( &rsh.frame, rect );

			// Metal barriers are implicit (automatic hazard tracking); the color/depth attachments are cleared
			// via the render pass loadAction.
			FR_CmdBeginRendering( &rsh.device, &rsh.frame, &( struct RIRenderingDesc_s ){
				.width = rsh.swapchain.width,
				.height = rsh.swapchain.height,
				.colorNum = 1,
				.colors = { { .view = RISwapchainGetTextureView( &rsh.swapchain, rsh.swapchainIndex ), .clear = true } },
				.hasDepth = true,
				.depth = { .view = rsh.depthView[rsh.swapchainIndex], .clear = true },
			} );
		}
	}
#endif
	rrf.cameraSeparation = cameraSeparation;

	memset( &rf.stats, 0, sizeof( rf.stats ) );

	// update fps meter
	// copy in changes from R_BeginFrame
	const unsigned int time = ri.Sys_Milliseconds();
	rf.fps.count++;
	rf.fps.time = time;
	if( rf.fps.time - rf.fps.oldTime >= 250 ) {
		rf.fps.average = time - rf.fps.oldTime;
		rf.fps.average = 1000.0f * (rf.fps.count - rf.fps.oldCount) / (float)rf.fps.average + 0.5f;
		rf.fps.oldTime = time;
		rf.fps.oldCount = rf.fps.count;
	}
	rf.width2D = -1;
	rf.height2D = -1;
	R_Set2DMode( &rsh.frame, true );
	TracyCZoneEnd( ctx );
}

static inline void __R_PolyBlendPostPass(struct FrameState_s* frame) {
	if( !r_polyblend->integer )
		return;
	if( rsc.refdef.blend[3] < 0.01f )
		return;

	R_Set2DMode( frame, true );
	R_DrawStretchPic(frame, 0, 0, 
									rsh.swapchain.width, 
									rsh.swapchain.height, 0, 0, 1, 1, rsc.refdef.blend, rsh.whiteShader );
	RB_FlushDynamicMeshes( frame );
}

static inline void __R_ApplyBrightnessBlend(struct FrameState_s* frame) {

	float c = r_brightness->value;
	if( c < 0.005 )
		return;
	else if( c > 1.0 )
		c = 1.0;

	vec4_t color;
	color[0] = color[1] = color[2] = c;
	color[3] = 1;


	R_Set2DMode( frame, true );
	R_DrawStretchQuick(frame, 0, 0, rsh.swapchain.width, rsh.swapchain.height, 0, 0, 1, 1,
		color, GLSL_PROGRAM_TYPE_NONE, rsh.whiteTexture, GLSTATE_SRCBLEND_ONE|GLSTATE_DSTBLEND_ONE );
}

void RF_EndFrame( void )
{
	TracyCZoneN( ctx, "RF_EndFrame", 1 );
	// render previously batched 2D geometry, if any
	RB_FlushDynamicMeshes( &rsh.frame );

	__R_PolyBlendPostPass( &rsh.frame );

	__R_ApplyBrightnessBlend( &rsh.frame );

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			RICmdEndRendering( &rsh.device, &rsh.frame.handle );

			// A pending screenshot copies the backbuffer out on its way to present and transitions the image
			// to PRESENT_SRC itself; the plain transition below is for ordinary frames.
			const bool captured = R_CaptureRecordScreenshot( &rsh.frame.handle );
			if( !captured ) {
				const struct RITexture_s backbuffer = R_FrameBackbufferTexture();
				RICmdImageBarrier( &rsh.device, &rsh.frame.handle, &( struct RIImageBarrier_s ){
					.texture = &backbuffer,
					.before = RI_RESOURCE_STATE_RENDER_TARGET_READ,
					.after = RI_RESOURCE_STATE_PRESENT,
					.aspect = RI_BARRIER_ASPECT_COLOR,
				} );
			}
			RIGpuProfilerEndScope( &rsh.device, &rsh.gpuProfiler, &rsh.primary.cmds[0] );
			RIGpuProfilerEndFrame( &rsh.gpuProfiler );
			EndRICmd( &rsh.device, &rsh.primary.cmds[0]);
			rsh.frameActive = false;

			struct RIQueue_s *graphicsQueue = &rsh.device.queues[RI_QUEUE_GRAPHICS];

			// Uploads go first: a shadow or portal pass may sample a texture that was loaded this frame. All of
			// this is one queue, so the uploads' own barriers order the copies before the submits that follow.
			struct RIResourceUploaderVKResult_s flush = RI_VKFlushResourceUpdate( &rsh.device, &rsh.uploader, 0, NULL );

			for (size_t i = 0; i < arrlen(rsh.secondary); i++) {

				VkCommandBufferSubmitInfo secondarySubmitInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
				secondarySubmitInfo.commandBuffer = rsh.secondary[i].cmds[0].vk.cmd;

				VkSemaphoreSubmitInfo secondarySignal = {
					.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
					.semaphore = rsh.secondary[i].vk.semaphore,
					.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
				};

				VkSubmitInfo2 submitInfo = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
				submitInfo.pCommandBufferInfos = &secondarySubmitInfo;
				submitInfo.commandBufferInfoCount = 1;
				submitInfo.pSignalSemaphoreInfos = &secondarySignal;
				submitInfo.signalSemaphoreInfoCount = 1;

				assert(vkGetFenceStatus(rsh.device.vk.device, rsh.secondary[i].vk.fence) == VK_SUCCESS);
				VkFence reset_fence[] = { rsh.secondary[i].vk.fence };
				VK_WrapResult(vkResetFences(rsh.device.vk.device, 1, reset_fence));
				VK_WrapResult(vkQueueSubmit2(graphicsQueue->vk.queue, 1, &submitInfo, rsh.secondary[i].vk.fence));
			}

			// Assemble the extra submit waits (resource-upload flush + secondary cmd semaphores). The
			// swapchain acquire semaphore is prepended, and the present semaphore signalled, inside
			// RISwapchainFrameSubmit.
			VkSemaphoreSubmitInfo *extraWaits = alloca( sizeof( VkSemaphoreSubmitInfo ) * ( 1 + arrlen( rsh.secondary ) ) );
			size_t numExtraWaits = 0;

			if( flush.signaled ) {
				extraWaits[numExtraWaits++] = (VkSemaphoreSubmitInfo){
					.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
					.semaphore = flush.vk.semaphore,
					.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT
				};
			}
			for( size_t i = 0; i < arrlen( rsh.secondary ); i++ ) {
				extraWaits[numExtraWaits++] = (VkSemaphoreSubmitInfo){
					.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
					.semaphore = rsh.secondary[i].vk.semaphore,
					.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT
				};
			}

			struct RISwapchainFrameSubmitDesc_s submitDesc = {
				.imageIndex = rsh.swapchainIndex,
				.cmd = &rsh.primary.cmds[0],
				.ringElement = &rsh.primary,
				.timeline = &rsh.frameTimeline,
				.vk = { .numWaitSemaphores = numExtraWaits, .waitSemaphores = extraWaits },
			};
			RISwapchainFrameSubmit( &rsh.device, &rsh.swapchain, graphicsQueue, &submitDesc );

			// RISwapchainFrameSubmit reserves the timeline value it signals, so this has to be read after it.
			// The save is picked up by RF_BeginFrame once the GPU reaches that value.
			if( captured ) {
				rsh.screenshot.single.frameCnt = RITimelinePending( &rsh.frameTimeline );
				rsh.screenshot.state = CAPTURE_STATE_FINISH_SCREENSHOT;
			}
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			RICmdEndRendering( &rsh.device, &rsh.frame.handle );
			RIGpuProfilerEndScope( &rsh.device, &rsh.gpuProfiler, &rsh.primary.cmds[0] );
			RIGpuProfilerEndFrame( &rsh.gpuProfiler );
			EndRICmd( &rsh.device, &rsh.primary.cmds[0] );
			rsh.frameActive = false;

			// uploads first, everything after may read them
			RI_MTLFlushResourceUpdate( &rsh.device, &rsh.uploader );

			// Commit the recorded secondary command buffers (shadowmap and portal sub-passes) BEFORE the
			// primary: Metal executes command buffers in commit order on a queue, and automatic hazard
			// tracking makes the primary's sampling of their render targets wait on the writes. This is the
			// Metal counterpart of the Vulkan arm's secondary submits + wait semaphores above -- without it
			// the sub-passes never reach the GPU and the primary samples uninitialized attachments (shadows
			// rendered as full-frustum dark blobs, portal surfaces showing garbage).
			for( size_t i = 0; i < arrlen( rsh.secondary ); i++ ) {
				mtlc_command_buffer_commit( rsh.secondary[i].cmds[0].mtl.cmd );
			}

			// present the drawable + commit the command buffer (no explicit color->present barrier: Metal's
			// present handles the transition). RF_BeginFrame paces on the timeline value this signals.
			struct RIQueue_s *graphicsQueue = &rsh.device.queues[RI_QUEUE_GRAPHICS];
			struct RISwapchainFrameSubmitDesc_s submitDesc = {
				.imageIndex = rsh.swapchainIndex,
				.cmd = &rsh.primary.cmds[0],
				.ringElement = &rsh.primary,
				.timeline = &rsh.frameTimeline,
			};
			RISwapchainFrameSubmit( &rsh.device, &rsh.swapchain, graphicsQueue, &submitDesc );

			// Drain the frame's autorelease pool. The presented drawable is still retained by the committed
			// command buffer until the GPU finishes, so it returns to the layer's pool on completion, not here.
			if( s_mtlFramePool ) {
				objc_autoreleasePoolPop( s_mtlFramePool );
				s_mtlFramePool = NULL;
			}
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RICmdEndRendering( &rsh.device, &rsh.frame.handle );
		// as on Vulkan, a pending screenshot takes the backbuffer to present itself
		const bool captured = R_CaptureRecordScreenshot( &rsh.frame.handle );
		if( !captured ) {
			const struct RITexture_s backbuffer = R_FrameBackbufferTexture();
			RICmdImageBarrier( &rsh.device, &rsh.frame.handle, &( struct RIImageBarrier_s ){
				.texture = &backbuffer,
				.before = RI_RESOURCE_STATE_RENDER_TARGET_READ,
				.after = RI_RESOURCE_STATE_PRESENT,
				.aspect = RI_BARRIER_ASPECT_COLOR,
			} );
		}
		RIGpuProfilerEndScope( &rsh.device, &rsh.gpuProfiler, &rsh.primary.cmds[0] );
		RIGpuProfilerEndFrame( &rsh.gpuProfiler );
		EndRICmd( &rsh.device, &rsh.primary.cmds[0] );
		rsh.frameActive = false;

		// One queue runs these in the order they are submitted: uploads, the shadow and portal passes that may
		// sample them, then the frame that samples those.
		struct RIQueue_s *graphicsQueue = &rsh.device.queues[RI_QUEUE_GRAPHICS];
		RI_D3D12FlushResourceUpdate( &rsh.device, &rsh.uploader );
		for( size_t i = 0; i < arrlen( rsh.secondary ); i++ )
			RI_D3D12_Submit( &rsh.device, graphicsQueue, &rsh.secondary[i].cmds[0], NULL, 0 );
		struct RISwapchainFrameSubmitDesc_s submitDesc = {
			.imageIndex = rsh.swapchainIndex,
			.cmd = &rsh.primary.cmds[0],
			.ringElement = &rsh.primary,
			.timeline = &rsh.frameTimeline,
		};
		RISwapchainFrameSubmit( &rsh.device, &rsh.swapchain, graphicsQueue, &submitDesc );
		if( captured ) {
			rsh.screenshot.single.frameCnt = RITimelinePending( &rsh.frameTimeline );
			rsh.screenshot.state = CAPTURE_STATE_FINISH_SCREENSHOT;
		}
	}
#endif
	rsh.frameSetCount++;
	TracyCZoneEnd(ctx);
}

void RF_BeginRegistration( void )
{
	TracyCZoneN( ctx, "RF_BeginRegistration", 1 );
	// sync to the backend thread to ensure it's not using old assets for drawing
	// RF_AdapterWait( &rrf.adapter );
	R_BeginRegistration();
	RB_BeginRegistration();

	// rrf.adapter.cmdPipe->BeginRegistration( rrf.adapter.cmdPipe );
	// RF_AdapterWait( &rrf.adapter );
	TracyCZoneEnd( ctx );
}

void RF_EndRegistration( void )
{
	TracyCZoneN( ctx, "RF_EndRegistration", 1 );
	R_EndRegistration();
	RB_EndRegistration();
	// RFB_FreeUnusedObjects(); // todo: redo fbo logic
	//  reset the cache of custom colors, otherwise RF_SetCustomColor might fail to do anything
	memset( rrf.customColors, 0, sizeof( rrf.customColors ) );
	TracyCZoneEnd( ctx );
}

void RF_RegisterWorldModel( const char *model, const dvis_t *pvsData )
{
	TracyCZoneN( ctx, "RF_RegisterWorldModel", 1 );
	R_RegisterWorldModel( model, pvsData );
	TracyCZoneEnd( ctx );
}

void RF_ClearScene( void )
{
	TracyCZoneN( ctx, "RF_ClearScene", 1 );
	R_ClearScene();
	TracyCZoneEnd( ctx );
}

void RF_AddEntityToScene( const entity_t *ent )
{
	TracyCZoneN( ctx, "RF_AddEntityToScene", 1 );
	R_AddEntityToScene( ent );
	TracyCZoneEnd( ctx );
}

void RF_AddLightToScene( const vec3_t org, float intensity, float r, float g, float b )
{
	TracyCZoneN( ctx, "RF_AddLightToScene", 1 );
	R_AddLightToScene( org, intensity, r, g, b );
	TracyCZoneEnd( ctx );
}

void RF_AddPolyToScene( const poly_t *poly )
{
	TracyCZoneN( ctx, "RF_AddPolyToScene", 1 );
	R_AddPolyToScene( poly );
	TracyCZoneEnd( ctx );
}

void RF_AddLightStyleToScene( int style, float r, float g, float b )
{
	TracyCZoneN( ctx, "RF_AddLightStyleToScene", 1 );
	R_AddLightStyleToScene( style, r, g, b );
	TracyCZoneEnd( ctx );
}

void RF_RenderScene( const refdef_t *fd )
{
	TracyCZoneN( ctx, "RF_RenderScene", 1 );
	R_RenderScene( fd );
	TracyCZoneEnd( ctx );
}

void RF_DrawStretchPic( int x, int y, int w, int h, float s1, float t1, float s2, float t2, const vec4_t color, const shader_t *shader )
{
	TracyCZoneN( ctx, "RF_DrawStretchPic", 1 );
	if( !rsh.frameActive ) {
		TracyCZoneEnd( ctx );
		return;
	}
	R_DrawRotatedStretchPic( &rsh.frame, x, y, w, h, s1, t1, s2, t2, 0, color, shader );
	TracyCZoneEnd( ctx );
}

void RF_DrawRotatedStretchPic( int x, int y, int w, int h, float s1, float t1, float s2, float t2, float angle, const vec4_t color, const shader_t *shader )
{
	TracyCZoneN( ctx, "RF_DrawRotatedStretchPic", 1 );
	if( !rsh.frameActive ) {
		TracyCZoneEnd( ctx );
		return;
	}
	R_DrawRotatedStretchPic( &rsh.frame, x, y, w, h, s1, t1, s2, t2, 0, color, shader );
	TracyCZoneEnd( ctx );
}

void RF_DrawStretchRaw( int x, int y, int w, int h, int cols, int rows, float s1, float t1, float s2, float t2, uint8_t *data )
{
	assert( false ); // eeh doesn't need to implement this yet
					 // if( !cols || !rows )
					 //	return;

	// if( data )
	//	R_UploadRawPic( rsh.rawTexture, cols, rows, data );

	// rrf.frame->DrawStretchRaw( rrf.frame, x, y, w, h, s1, t1, s2, t2 );
}

void RF_DrawStretchRawYUV( int x, int y, int w, int h, float s1, float t1, float s2, float t2, ref_img_plane_t *yuv )
{
	// if( yuv )
	//	R_UploadRawYUVPic( rsh.rawYUVTextures, yuv );

	// rrf.frame->DrawStretchRawYUV( rrf.frame, x, y, w, h, s1, t1, s2, t2 );
}

void RF_DrawStretchPoly( const poly_t *poly, float x_offset, float y_offset )
{
	TracyCZoneN( ctx, "RF_DrawStretchPoly", 1 );
	if( !rsh.frameActive ) {
		TracyCZoneEnd( ctx );
		return;
	}
	R_DrawStretchPoly( &rsh.frame, poly, x_offset, y_offset );
	TracyCZoneEnd( ctx );
}

void RF_SetScissor( int x, int y, int w, int h )
{
	struct RIRect_s rect;
	TracyCZoneN( ctx, "RF_SetScissor", 1 );
	rect.x = max( 0, x );
	rect.y = max( 0, y );
	rect.width = w;
	rect.height = h;
	FR_CmdSetScissor( &rsh.frame, rect );
	Vector4Set( rrf.scissor, x, y, w, h );
	TracyCZoneEnd( ctx );
}

void R_InitSubpass( struct FrameState_s *parent, struct FrameState_s *child, const char *name )
{
	if( parent ) {
		( *child ) = *parent;
	} else {
		memset( child, 0, sizeof( struct FrameState_s ) );
	}
	child->parent = parent;

	struct RICommandRingElement_s cmdElem = GetRICommandRingElement(&rsh.device, &rsh.graphicsCmdRing, 1);
	WaitRICommandRingElement(&rsh.device, &cmdElem);
	BeginRICmd(&rsh.device, &cmdElem.cmds[0]);
	child->handle = cmdElem.cmds[0];
	arrpush( rsh.secondary, cmdElem);
	RIGpuProfilerBeginScope( &rsh.device, &rsh.gpuProfiler, &child->handle, name );
}

void R_EndSubpass( struct FrameState_s *child )
{
	RIGpuProfilerEndScope( &rsh.device, &rsh.gpuProfiler, &child->handle );
	EndRICmd( &rsh.device, &child->handle );
}

void RF_GetScissor( int *x, int *y, int *w, int *h )
{
	if( x )
		*x = rrf.scissor[0];
	if( y )
		*y = rrf.scissor[1];
	if( w )
		*w = rrf.scissor[2];
	if( h )
		*h = rrf.scissor[3];
}

void RF_ResetScissor( void )
{
	// struct frame_cmd_buffer_s *cmd = R_ActiveFrameCmd();
	struct RIRect_s rect;
	TracyCZoneN( ctx, "RF_ResetScissor", 1 );
	rect.x = 0;
	rect.y = 0;
	rect.width = rsh.swapchain.width;
	rect.height = rsh.swapchain.height;
	FR_CmdSetScissor( &rsh.frame, rect );
	Vector4Set( rrf.scissor, 0, 0, rsh.swapchain.width, rsh.swapchain.height );
	TracyCZoneEnd( ctx );
}

void RF_SetCustomColor( int num, int r, int g, int b )
{
	if( num < 0 || num >= NUM_CUSTOMCOLORS )
		return;
	Vector4Set( rsh.customColors[num], (uint8_t)r, (uint8_t)g, (uint8_t)b, 255 );
	// *(int *)rrf.customColors[num] = *(int *)rgba;

	// byte_vec4_t rgba;

	// Vector4Set( rgba, r, g, b, 255 );
	//
	// if( *(int *)rgba != *(int *)rrf.customColors[num] ) {
	// 	rrf.adapter.cmdPipe->SetCustomColor( rrf.adapter.cmdPipe, num, r, g, b );
	// 	*(int *)rrf.customColors[num] = *(int *)rgba;
	// }
}

static struct tm *__Localtime( const time_t time, struct tm* _tm )
{
#ifdef _WIN32
	struct tm* __tm = localtime( &time );
	*_tm = *__tm;
#else
	localtime_r( &time, _tm );
#endif
	return _tm;
}



void RF_ScreenShot( const char *path, const char *name, const char *fmtstring, bool silent )
{
	if( !R_IsRenderingToScreen() ) {
		return;
	}

	// a capture is already in flight; the readback buffer and path are single-slot
	if(rsh.screenshot.state != CAPTURE_STATE_NONE) {
		return;
	}

	const char *extension;
	char *checkname = NULL;
	size_t checkname_size = 0;

	switch(r_screenshot_format->integer) 
	{
		case 2:
			extension = ".jpg";
			break;
		case 3:
			extension = ".tga";
			break;
		default:
			extension = ".png";
			break;
	}

	if( name && name[0] && Q_stricmp(name, "*") )
	{
		if( !COM_ValidateRelativeFilename( name) )
		{
			Com_Printf( "Invalid filename\n" );
			return;
		}

		const size_t checkname_size =  strlen(path) + strlen( name) + strlen( extension ) + 1;
		checkname = alloca( checkname_size );
		Q_snprintfz( checkname, checkname_size, "%s%s", path, name);
		COM_DefaultExtension( checkname, extension, checkname_size );
	}

  if( !checkname )
	{
		const int maxFiles = 100000;
		static int lastIndex = 0;
		bool addIndex = false;
		char timestampString[MAX_QPATH];
		static char lastFmtString[MAX_QPATH];
		struct tm newtime;

		__Localtime( time( NULL ), &newtime );
		strftime( timestampString, sizeof( timestampString ), fmtstring, &newtime );

		checkname_size = strlen(path) + strlen( timestampString ) + 5 + 1 + strlen( extension );
		checkname = alloca( checkname_size );

		// if the string format is a constant or file already exists then iterate
		if( !*fmtstring || !strcmp( timestampString, fmtstring  ) )
		{
			addIndex = true;

			// force a rescan in case some vars have changed..
			if( strcmp( lastFmtString, fmtstring) )
			{
				lastIndex = 0;
				Q_strncpyz( lastFmtString, fmtstring, sizeof( lastFmtString ) );
				r_screenshot_fmtstr->modified = false;
			}

		}
		else
		{
			Q_snprintfz( checkname, checkname_size, "%s%s%s", path, timestampString, extension );
			if( FS_FOpenAbsoluteFile( checkname, NULL, FS_READ ) != -1 )
			{
				lastIndex = 0;
				addIndex = true;
			}
		}

		for( ; addIndex && lastIndex < maxFiles; lastIndex++ ) {
			Q_snprintfz( checkname, checkname_size, "%s%s%05i%s", path, timestampString, lastIndex, extension );
			if( FS_FOpenAbsoluteFile( checkname, NULL, FS_READ ) == -1 )
				break; // file doesn't exist
		}

		if( lastIndex == maxFiles ) {
			Com_Printf( "Couldn't create a file\n" );
			return;
		}
		lastIndex++;
	}

	qStrAssign( &rsh.screenshot.single.path, qCToStrRef( checkname ) );
	rsh.screenshot.single.silent = silent;
	rsh.screenshot.state = CAPTURE_STATE_RECORD_SCREENSHOT;
}

void RF_EnvShot( const char *path, const char *name, unsigned pixels, bool sky )
{
	if( RF_RenderingEnabled() ) {
		R_TakeEnvShot( &rsh.frame, path, name, pixels, sky );
	}
	// rrf.adapter.cmdPipe->EnvShot( rrf.adapter.cmdPipe, path, name, pixels );
}

void RF_EnvShotSky( const char *path, const char *name, unsigned pixels )
{
	if( RF_RenderingEnabled() ) {
		R_TakeEnvShot( &rsh.frame, path, name, pixels, true );
	}
}

bool RF_RenderingEnabled( void )
{
	return true;
	// return GLimp_RenderingEnabled();
}

const char *RF_GetSpeedsMessage( char *out, size_t size )
{
	ri.Mutex_Lock( rf.speedsMsgLock );
	Q_strncpyz( out, rf.speedsMsg, size );
	ri.Mutex_Unlock( rf.speedsMsgLock );
	return out;
}

int RF_GetAverageFramerate( void )
{
	return rf.fps.average;
}

void RF_ReplaceRawSubPic( shader_t *shader, int x, int y, int width, int height, uint8_t *data )
{
	R_ReplaceRawSubPic( shader, x, y, width, height, data );
}

void RF_BeginAviDemo( void )
{
	assert( false );
	// RF_AdapterWait( &rrf.adapter );
}

void RF_WriteAviFrame( int frame, bool scissor )
{
	int x, y, w, h;
	const char *writedir, *gamedir;
	size_t path_size;
	char *path;
	char name[32];

	if( !R_IsRenderingToScreen() )
		return;

	if( scissor ) {
		x = rsc.refdef.x;

		y = rsh.swapchain.height - rsc.refdef.height - rsc.refdef.y;
		w = rsc.refdef.width;
		h = rsc.refdef.height;
	} else {
		x = 0;
		y = 0;
		w = rsh.swapchain.width;
		h = rsh.swapchain.height;
	}

	writedir = FS_WriteDirectory();
	gamedir = FS_GameDirectory();
	path_size = strlen( writedir ) + 1 + strlen( gamedir ) + strlen( "/avi/" ) + 1;
	path = alloca( path_size );
	Q_snprintfz( path, path_size, "%s/%s/avi/", writedir, gamedir );
	Q_snprintfz( name, sizeof( name ), "%06i", frame );

	//	RF_AdapterWait( &rrf.adapter );

	// rrf.adapter.cmdPipe->AviShot( rrf.adapter.cmdPipe, path, name, x, y, w, h );
}

void RF_StopAviDemo( void )
{
	//	RF_AdapterWait( &rrf.adapter );
}

void RF_TransformVectorToScreen( const refdef_t *rd, const vec3_t in, vec2_t out )
{
	mat4_t p, m;
	vec4_t temp, temp2;
	TracyCZoneN( ctx, "RF_TransformVectorToScreen", 1 );

	if( !rd || !in || !out ) {
		TracyCZoneEnd( ctx );
		return;
	}

	temp[0] = in[0];
	temp[1] = in[1];
	temp[2] = in[2];
	temp[3] = 1.0f;

	if( rd->rdflags & RDF_USEORTHO ) {
		Matrix4_OrthogonalProjection( rd->ortho_x, rd->ortho_x, rd->ortho_y, rd->ortho_y,
			-4096.0f, 4096.0f, p );
	}
	else {
		Matrix4_InfinitePerspectiveProjection( rd->fov_x, rd->fov_y, Z_NEAR, rrf.cameraSeparation,
			p, DEPTH_EPSILON );
	}

	if( rd->rdflags & RDF_FLIPPED ) {
		p[0] = -p[0];
	}

	Matrix4_Modelview( rd->vieworg, rd->viewaxis, m );

	Matrix4_Multiply_Vector( m, temp, temp2 );
	Matrix4_Multiply_Vector( p, temp2, temp );

	if( !temp[3] ) {
		TracyCZoneEnd( ctx );
		return;
	}

	out[0] = rd->x + ( temp[0] / temp[3] + 1.0f ) * rd->width * 0.5f;
	out[1] = rsh.swapchain.height - ( rd->y + ( temp[1] / temp[3] + 1.0f ) * rd->height * 0.5f );
	TracyCZoneEnd( ctx );
}

bool RF_LerpTag( orientation_t *orient, const model_t *mod, int oldframe, int frame, float lerpfrac, const char *name )
{
	bool ret;
	TracyCZoneN( ctx, "RF_LerpTag", 1 );

	if( !orient ) {
		TracyCZoneEnd( ctx );
		return false;
	}

	VectorClear( orient->origin );
	Matrix3_Identity( orient->axis );

	if( !name ) {
		TracyCZoneEnd( ctx );
		return false;
	}

	if( mod->type == mod_alias ) {
		ret = R_AliasModelLerpTag( orient, (const maliasmodel_t *)mod->extradata, oldframe, frame, lerpfrac, name );
		TracyCZoneEnd( ctx );
		return ret;
	}

	TracyCZoneEnd( ctx );
	return false;
}

void RF_LightForOrigin( const vec3_t origin, vec3_t dir, vec4_t ambient, vec4_t diffuse, float radius )
{
	TracyCZoneN( ctx, "RF_LightForOrigin", 1 );
	R_LightForOrigin( origin, dir, ambient, diffuse, radius, false );
	TracyCZoneEnd( ctx );
}

/*
 * RF_GetShaderForOrigin
 *
 * Trace 64 units in all axial directions to find the closest surface
 */
shader_t *RF_GetShaderForOrigin( const vec3_t origin )
{
	int i, j;
	vec3_t dir, end;
	rtrace_t tr;
	shader_t *best = NULL;
	float best_frac = 1000.0f;

	for( i = 0; i < 3; i++ ) {
		VectorClear( dir );

		for( j = -1; j <= 1; j += 2 ) {
			dir[i] = j;
			VectorMA( origin, 64, dir, end );

			R_TraceLine( &tr, origin, end, 0 );
			if( !tr.shader ) {
				continue;
			}

			if( tr.fraction < best_frac ) {
				best = tr.shader;
				best_frac = tr.fraction;
			}
		}
	}

	return best;
}

struct cinematics_s *RF_GetShaderCinematic( shader_t *shader )
{
	if( !shader ) {
		return NULL;
	}
	return R_GetCinematicById( shader->cin );
}
