#include "ri_pogoBuffer.h"
#include "ri_vk.h"
#include "ri_renderer.h"

void RI_PogoBufferInit( struct RIDevice_s *device, struct RI_PogoBuffer *pogo, uint32_t width, uint32_t height, uint32_t format )
{
	// Init over a live pogo buffer would leak its images; callers destroy first (see the swapchain rebuild).
	RI_PogoBufferDestroy( device, pogo );
	const struct RITextureDesc_s desc = {
		.width = (uint16_t)width,
		.height = (uint16_t)height,
		.format = (uint8_t)format,
		.usage = RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
	};
	for( size_t p = 0; p < 2; p++ ) {
		if( InitRITexture( device, &desc, &pogo->textures[p] ) != RI_SUCCESS || InitRITextureView( device, &desc, &pogo->textures[p], &pogo->views[p] ) != RI_SUCCESS )
			continue; // already logged
#if ( DEVICE_IMPL_VULKAN )
		if( RIIsTargetSelected( RI_DEVICE_API_VK ) )
			RI_VK_SetObjectName( device->vk.device, VK_OBJECT_TYPE_IMAGE, (uint64_t)pogo->textures[p].vk.image, p == 0 ? "pogo 0" : "pogo 1" );
#endif
	}
}

void RI_PogoBufferDestroy( struct RIDevice_s *device, struct RI_PogoBuffer *pogo )
{
	for( size_t p = 0; p < 2; p++ ) {
		FreeRITextureView( device, &pogo->views[p] );
		FreeRITexture( device, &pogo->textures[p] );
	}
	memset( pogo, 0, sizeof( *pogo ) );
}

void RI_PogoBufferResetBarriers( const struct RI_PogoBuffer *pogo, struct RIImageBarrier_s barriers[2] )
{
	for( size_t p = 0; p < 2; p++ ) {
		const bool attachment = ( p == pogo->attachmentIndex );
		barriers[p] = (struct RIImageBarrier_s){
			.texture = &pogo->textures[p],
			.before = RI_RESOURCE_STATE_UNDEFINED,
			// an earlier frame may still be rendering into it or sampling it
			.beforeStages = RI_BARRIER_STAGE_COLOR_ATTACHMENT | RI_BARRIER_STAGE_FRAGMENT,
			.after = attachment ? RI_RESOURCE_STATE_RENDER_TARGET : RI_RESOURCE_STATE_SHADER_RESOURCE,
			.afterStages = attachment ? RI_BARRIER_STAGE_NONE : RI_BARRIER_STAGE_FRAGMENT,
			.aspect = RI_BARRIER_ASPECT_COLOR,
		};
	}
}

void RI_PogoBufferToggle( struct RIDevice_s *device, struct RI_PogoBuffer *pogo, struct RICmd_s *handle )
{
	const uint16_t rendered = pogo->attachmentIndex;
	pogo->attachmentIndex = ( pogo->attachmentIndex + 1 ) % 2;
	const struct RIImageBarrier_s barriers[2] = {
		{
			.texture = &pogo->textures[rendered],
			.before = RI_RESOURCE_STATE_RENDER_TARGET,
			.after = RI_RESOURCE_STATE_SHADER_RESOURCE,
			.afterStages = RI_BARRIER_STAGE_FRAGMENT,
			.aspect = RI_BARRIER_ASPECT_COLOR,
		},
		{
			.texture = &pogo->textures[pogo->attachmentIndex],
			.before = RI_RESOURCE_STATE_SHADER_RESOURCE,
			.beforeStages = RI_BARRIER_STAGE_FRAGMENT,
			.after = RI_RESOURCE_STATE_RENDER_TARGET,
			.aspect = RI_BARRIER_ASPECT_COLOR,
		},
	};
	RICmdBarrier( device, handle, &( struct RIBarrierGroupDesc_s ){ .imageBarriers = barriers, .numImageBarriers = 2 } );
}
