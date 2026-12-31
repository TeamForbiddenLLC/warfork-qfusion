#include "../qcommon/qcommon.h"
#include "ri_timeline.h"
#include "ri_d3d12.h"

#define RI_MTL_TIMELINE_TIMEOUT_SECONDS 10

int InitRITimeline( struct RIDevice_s *dev, struct RITimeline_s *timeline )
{
	memset( timeline, 0, sizeof( struct RITimeline_s ) );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VkSemaphoreTypeCreateInfo timelineCreateInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO };
			timelineCreateInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
			timelineCreateInfo.initialValue = 0;
			VkSemaphoreCreateInfo createInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
			R_VK_ADD_STRUCT( &createInfo, &timelineCreateInfo );
			if( !VK_WrapResult( vkCreateSemaphore( dev->vk.device, &createInfo, NULL, &timeline->vk.semaphore ) ) )
				return RI_FAIL;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		timeline->mtl.event = mtlc_device_new_shared_event( dev->mtl.device );
		if( mtlc_shared_event_is_nil( timeline->mtl.event ) )
			return RI_FAIL;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_InitTimeline( dev, timeline );
	}
#endif
	return RI_SUCCESS;
}

void FreeRITimeline( struct RIDevice_s *dev, struct RITimeline_s *timeline )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( timeline->vk.semaphore )
			vkDestroySemaphore( dev->vk.device, timeline->vk.semaphore, NULL );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( !mtlc_shared_event_is_nil( timeline->mtl.event ) )
			mtlc_shared_event_release( timeline->mtl.event );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_FreeTimeline( timeline );
	}
#endif
	memset( timeline, 0, sizeof( struct RITimeline_s ) );
}

uint64_t RITimelineNext( struct RITimeline_s *timeline )
{
	return ++timeline->signalValue;
}

uint64_t RITimelinePending( const struct RITimeline_s *timeline )
{
	return timeline->signalValue;
}

uint64_t RITimelineCompleted( struct RIDevice_s *dev, struct RITimeline_s *timeline )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			uint64_t value = 0;
			if( !VK_WrapResult( vkGetSemaphoreCounterValue( dev->vk.device, timeline->vk.semaphore, &value ) ) )
				return 0; // value is unspecified on failure (e.g. device lost)
			return value;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		return mtlc_shared_event_is_nil( timeline->mtl.event ) ? timeline->signalValue : mtlc_shared_event_signaled_value( timeline->mtl.event );
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_TimelineCompleted( dev, timeline );
	}
#endif
	return timeline->signalValue;
}

void RITimelineWait( struct RIDevice_s *dev, struct RITimeline_s *timeline, uint64_t value )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VkSemaphoreWaitInfo waitInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO };
			waitInfo.semaphoreCount = 1;
			waitInfo.pSemaphores = &timeline->vk.semaphore;
			waitInfo.pValues = &value;
			VK_WrapResult( vkWaitSemaphores( dev->vk.device, &waitInfo, UINT64_MAX ) );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( mtlc_shared_event_is_nil( timeline->mtl.event ) )
			return;
		// A command buffer that faults never runs its signal, so an unbounded wait here would freeze the game
		// with nothing in the log.
		for( uint32_t seconds = 1; !mtlc_shared_event_wait_until_signaled_value( timeline->mtl.event, value, 1000 ); seconds++ ) {
			Com_Printf( S_COLOR_YELLOW "Metal: still waiting for GPU timeline value %llu after %us (at %llu)\n", (unsigned long long)value, seconds,
						(unsigned long long)mtlc_shared_event_signaled_value( timeline->mtl.event ) );
			if( seconds >= RI_MTL_TIMELINE_TIMEOUT_SECONDS ) {
				Com_Printf( S_COLOR_RED "Metal: giving up on the GPU, a command buffer probably failed\n" );
				// let later waits through instead of timing out again on every frame
				mtlc_shared_event_set_signaled_value( timeline->mtl.event, value );
				return;
			}
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_TimelineWait( dev, timeline, value );
	}
#endif
}
