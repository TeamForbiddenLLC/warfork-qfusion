#include "../qcommon/qcommon.h"
#include "ri_resource_upload.h"
#include "qtypes.h"
#include "ri_format.h"
#include "ri_renderer.h"
#include "ri_types.h"
#include "ri_vk.h"
#include "ri_mtl.h"
#include "ri_d3d12.h"
#include "ri_timeline.h"

#include <stb_ds.h>

/*
 * __AcquireCmd
 *
 * Mirrors acquire_cmd() in resource_loader.zig.
 * If the group is not yet recording, waits for the fence of the active set,
 * resets the staging offset, frees temporary buffers, resets the pool, and
 * begins the command buffer.  Returns the active VkCommandBuffer.
 */
// Metal keeps a blit encoder open for the whole recording (group->mtl.blit) and paces on a timeline.
static struct RICmd_s *__AcquireCmd( struct RIDevice_s *device, struct RITransferCommandGroup_s *group )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( !group->is_recording ) {
			/* wait for GPU to finish using this set */
			VkFence fence = group->vk.fences[group->active_set];
			if( vkGetFenceStatus( device->vk.device, fence ) == VK_NOT_READY ) {
				VK_WrapResult( vkWaitForFences( device->vk.device, 1, &fence, VK_TRUE, UINT64_MAX ) );
			}

			/* free overflow temporary buffers from the previous use of this set */
			group->staging_buffer_offset = 0;
			for( size_t j = 0; j < (size_t)arrlen( group->temporary_buffers[group->active_set] ); j++ ) {
				vkDestroyBuffer( device->vk.device, group->temporary_buffers[group->active_set][j].vk.buffer, NULL );
				vmaFreeMemory( device->vk.vmaAllocator, group->temporary_buffers[group->active_set][j].vk.allocation );
			}
			arrsetlen( group->temporary_buffers[group->active_set], 0 );

			ResetRIPool( device, &group->cmd_pool[group->active_set] );
			BeginRICmd( device, &group->cmd[group->active_set] );

			group->is_recording = true;
		}
		return &group->cmd[group->active_set];
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		const size_t set = group->active_set;
		if( !group->is_recording ) {
			if( group->mtl.signalValues[set] > 0 )
				RITimelineWait( device, &group->mtl.timeline, group->mtl.signalValues[set] );

			group->staging_buffer_offset = 0;
			for( size_t j = 0; j < (size_t)arrlen( group->temporary_buffers[set] ); j++ )
				FreeRIBuffer( device, &group->temporary_buffers[set][j] );
			arrsetlen( group->temporary_buffers[set], 0 );

			// Both objects are autoreleased, but a recording can start outside a frame (map loading) and be
			// committed inside one, so they are held explicitly until the flush.
			void *pool = objc_autoreleasePoolPush();
			group->cmd[set].mtl.cmd = mtlc_command_queue_command_buffer( group->queue->mtl.queue );
			mtlc_command_buffer_retain( group->cmd[set].mtl.cmd );
			group->mtl.blit = mtlc_command_buffer_blit_command_encoder( group->cmd[set].mtl.cmd );
			mtlc_blit_command_encoder_retain( group->mtl.blit );
			objc_autoreleasePoolPop( pool );
			group->is_recording = true;
		}
		return &group->cmd[set];
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		const size_t set = group->active_set;
		if( !group->is_recording ) {
			RITimelineWait( device, &group->d3d12.timeline, group->d3d12.signalValues[set] );
			group->staging_buffer_offset = 0;
			for( size_t j = 0; j < (size_t)arrlen( group->temporary_buffers[set] ); j++ )
				FreeRIBuffer( device, &group->temporary_buffers[set][j] );
			arrsetlen( group->temporary_buffers[set], 0 );
			RI_D3D12_ReclaimMips( device, (uint32_t)set );
			BeginRICmd( device, &group->cmd[set] );
			group->is_recording = true;
		}
		return &group->cmd[set];
	}
#endif
	return NULL;
}

#if ( DEVICE_IMPL_MTL )
// Ends the recording; the command buffer has to be committed or dropped by the caller first.
static void __MTL_ReleaseRecording( struct RITransferCommandGroup_s *group )
{
	mtlc_blit_command_encoder_release( group->mtl.blit );
	mtlc_command_buffer_release( group->cmd[group->active_set].mtl.cmd );
	group->mtl.blit = mtlc_blit_command_encoder_from_id( NULL );
	group->cmd[group->active_set].mtl.cmd = mtlc_command_buffer_from_id( NULL );
	group->is_recording = false;
}

// A discrete GPU doesn't see a CPU write to Managed memory until it is announced.
static void __MTL_PublishStaging( struct RIDevice_s *device, const struct RIMappedMemoryRange *range )
{
	if( !device->physicalAdapter.mtl.hasUnifiedMemory )
		mtlc_buffer_did_modify_range( range->mtlBuffer, (struct ns_range){ range->offset, range->size } );
}
#endif

/*
 * __InitTransferCommandGroup
 *
 * Mirrors init_resource_copy_queue() in resource_loader.zig.
 * Allocates RI_RESOURCE_MAX_SETS command pools, command buffers, host-mapped
 * staging buffers, binary fences (starting signalled), and binary semaphores.
 */
static void __InitTransferCommandGroup( struct RIDevice_s *device, struct RITransferCommandGroup_s *group, struct RIQueue_s *queue )
{
	memset( group, 0, sizeof( *group ) );
	group->queue = queue;
	group->active_set = 0;
	group->is_recording = false;

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		for( size_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ ) {
			/* command pool + command buffer */
			{
				VkCommandPoolCreateInfo info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
				info.queueFamilyIndex = queue->vk.queueFamilyIdx;
				info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
				group->cmd_pool[i].vk.queue = queue->vk.queue;
				VK_WrapResult( vkCreateCommandPool( device->vk.device, &info, NULL, &group->cmd_pool[i].vk.pool ) );

				VkCommandBufferAllocateInfo allocInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
				allocInfo.commandPool = group->cmd_pool[i].vk.pool;
				allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
				allocInfo.commandBufferCount = 1;
				VK_WrapResult( vkAllocateCommandBuffers( device->vk.device, &allocInfo, &group->cmd[i].vk.cmd ) );
			}

			/* host-visible, persistently-mapped staging buffer */
			{
				VmaAllocationCreateInfo allocInfo = { 0 };
				allocInfo.usage = VMA_MEMORY_USAGE_AUTO;
				allocInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;

				VkBufferCreateInfo bufInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
				bufInfo.size = RI_RESOURCE_STAGE_BUFFER_SIZE;
				bufInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
				bufInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;

				VmaAllocationInfo vmaInfo = { 0 };
				VK_WrapResult( vmaCreateBuffer( device->vk.vmaAllocator, &bufInfo, &allocInfo, &group->staging_buffer[i].vk.buffer, &group->staging_buffer[i].vk.allocation, &vmaInfo ) );
				/* store mapped pointer alongside the buffer index for __AllocateFromStageBuffer */
				/* we stash it in a local per-group array; extend the union if needed */
				/* for now use vmaInfo.pMappedData at acquire time via vmaGetAllocationInfo */
				(void)vmaInfo; /* mapped data retrieved via vmaGetAllocationInfo at runtime */
			}

			/* binary fence – start signalled so first acquire doesn't wait */
			{
				VkFenceCreateInfo info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
				info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
				VK_WrapResult( vkCreateFence( device->vk.device, &info, NULL, &group->vk.fences[i] ) );
			}

			/* binary semaphore */
			{
				VkSemaphoreCreateInfo info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
				VK_WrapResult( vkCreateSemaphore( device->vk.device, &info, NULL, &group->vk.semaphores[i] ) );
			}
		}
		for( size_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ ) {
			group->temporary_buffers[i] = NULL; /* stb_ds array, starts empty */
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		InitRITimeline( device, &group->mtl.timeline );
		const struct RIBufferDesc_s desc = { .size = RI_RESOURCE_STAGE_BUFFER_SIZE, .usage = RI_BUFFER_USAGE_NONE, .memoryLocation = RI_MEMORY_HOST_UPLOAD };
		for( size_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ ) {
			if( InitRIBuffer( device, &desc, &group->staging_buffer[i] ) != RI_SUCCESS )
				Com_Printf( S_COLOR_YELLOW "Resource upload: no staging buffer, falling back to one per upload\n" );
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		InitRITimeline( device, &group->d3d12.timeline );
		const struct RIBufferDesc_s desc = { .size = RI_RESOURCE_STAGE_BUFFER_SIZE, .usage = RI_BUFFER_USAGE_NONE, .memoryLocation = RI_MEMORY_HOST_UPLOAD };
		for( size_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ ) {
			InitRICmd( device, &group->cmd_pool[i], &group->cmd[i] );
			if( InitRIBuffer( device, &desc, &group->staging_buffer[i] ) != RI_SUCCESS )
				Com_Printf( S_COLOR_YELLOW "Resource upload: no staging buffer, falling back to one per upload\n" );
		}
	}
#endif
}

/*
 * __FreeTransferCommandGroup
 *
 * Mirrors deinit_command_group() in resource_loader.zig.
 */
static void __FreeTransferCommandGroup( struct RIDevice_s *device, struct RITransferCommandGroup_s *group )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		/* free any remaining overflow temporary buffers */
		for( size_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ ) {
			for( size_t j = 0; j < (size_t)arrlen( group->temporary_buffers[i] ); j++ ) {
				vkDestroyBuffer( device->vk.device, group->temporary_buffers[i][j].vk.buffer, NULL );
				vmaFreeMemory( device->vk.vmaAllocator, group->temporary_buffers[i][j].vk.allocation );
			}
			arrfree( group->temporary_buffers[i] );
		}

		for( size_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ ) {
			vkFreeCommandBuffers( device->vk.device, group->cmd_pool[i].vk.pool, 1, &group->cmd[i].vk.cmd );
			vkDestroyCommandPool( device->vk.device, group->cmd_pool[i].vk.pool, NULL );

			vmaDestroyBuffer( device->vk.vmaAllocator, group->staging_buffer[i].vk.buffer, group->staging_buffer[i].vk.allocation );

			vkDestroyFence( device->vk.device, group->vk.fences[i], NULL );
			vkDestroySemaphore( device->vk.device, group->vk.semaphores[i], NULL );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( group->is_recording ) {
			// never committed; an encoder still has to be ended before it goes away
			mtlc_blit_command_encoder_end_encoding( group->mtl.blit );
			__MTL_ReleaseRecording( group );
		}
		if( RITimelinePending( &group->mtl.timeline ) > 0 )
			RITimelineWait( device, &group->mtl.timeline, RITimelinePending( &group->mtl.timeline ) );
		for( size_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ ) {
			for( size_t j = 0; j < (size_t)arrlen( group->temporary_buffers[i] ); j++ )
				FreeRIBuffer( device, &group->temporary_buffers[i][j] );
			arrfree( group->temporary_buffers[i] );
			FreeRIBuffer( device, &group->staging_buffer[i] );
		}
		FreeRITimeline( device, &group->mtl.timeline );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		if( group->is_recording )
			EndRICmd( device, &group->cmd[group->active_set] ); // never submitted
		RITimelineWait( device, &group->d3d12.timeline, RITimelinePending( &group->d3d12.timeline ) );
		for( size_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ ) {
			for( size_t j = 0; j < (size_t)arrlen( group->temporary_buffers[i] ); j++ )
				FreeRIBuffer( device, &group->temporary_buffers[i][j] );
			arrfree( group->temporary_buffers[i] );
			FreeRIBuffer( device, &group->staging_buffer[i] );
			FreeRICmd( device, &group->cmd[i], &group->cmd_pool[i] );
		}
		FreeRITimeline( device, &group->d3d12.timeline );
	}
#endif
}

// Alignment helpers that, unlike Q_ALIGN_TO, accept any alignment: texel strides of 3 (RGB8) or 12
// (RGB32F) combined with a power-of-two device alignment are not powers of two.
static inline uint64_t __AlignUpAny( uint64_t value, uint64_t alignment )
{
	if( alignment <= 1 )
		return value;
	return ( ( value + alignment - 1 ) / alignment ) * alignment;
}

static inline uint64_t __LeastCommonMultiple( uint64_t a, uint64_t b )
{
	if( a == 0 )
		return b;
	if( b == 0 )
		return a;
	uint64_t x = a, y = b;
	while( y != 0 ) {
		const uint64_t r = x % y;
		x = y;
		y = r;
	}
	return ( a / x ) * b; // x is the gcd
}

/*
 * __AllocateFromStageBuffer
 *
 * Mirrors allocate_from_stage_buffer() in resource_loader.zig.
 * Tries to sub-allocate 'size' bytes (aligned to 'alignment') from the
 * active set's per-set staging buffer.  Returns true on success.
 */
static bool __AllocateFromStageBuffer( struct RIDevice_s *device, struct RITransferCommandGroup_s *group, size_t size, size_t alignment, struct RIMappedMemoryRange *out )
{
	const size_t set = group->active_set;
	const size_t alignedSize = __AlignUpAny( size, alignment );
	const size_t alignedOffset = __AlignUpAny( group->staging_buffer_offset, alignment );

	if( alignedOffset >= RI_RESOURCE_STAGE_BUFFER_SIZE )
		return false;
	if( alignedSize > RI_RESOURCE_STAGE_BUFFER_SIZE - alignedOffset )
		return false;

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VmaAllocationInfo vmaInfo = { 0 };
		vmaGetAllocationInfo( device->vk.vmaAllocator, group->staging_buffer[set].vk.allocation, &vmaInfo );
		out->data = (uint8_t *)vmaInfo.pMappedData + alignedOffset;
		out->buffer = group->staging_buffer[set].vk.buffer;
		out->alloc = NULL; /* belongs to the persistent staging buffer */
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		uint8_t *data = RIBufferMappedData( device, &group->staging_buffer[set] );
		if( !data )
			return false;
		out->data = data + alignedOffset;
		out->mtlBuffer = group->staging_buffer[set].mtl.buffer;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		uint8_t *data = RIBufferMappedData( device, &group->staging_buffer[set] );
		if( !data )
			return false;
		out->data = data + alignedOffset;
		out->d3d12Buffer = group->staging_buffer[set].d3d12.buffer;
	}
#endif
	out->offset = alignedOffset;
	out->size = alignedSize;
	group->staging_buffer_offset = alignedOffset + alignedSize;
	return true;
}

/*
 * __AllocateTemporaryBuffer
 *
 * Mirrors allocate_temporary_buffer() in resource_loader.zig.
 * Creates a brand-new host-mapped VMA buffer for uploads that exceed the
 * staging buffer.  The buffer is registered in group->temporary_buffers
 * and will be destroyed when the set is reused.
 */
static void __AllocateTemporaryBuffer( struct RIDevice_s *device, struct RITransferCommandGroup_s *group, size_t size, struct RIMappedMemoryRange *out )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VmaAllocationCreateInfo allocInfo = { 0 };
		allocInfo.usage = VMA_MEMORY_USAGE_AUTO;
		allocInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;

		VkBufferCreateInfo bufInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
		bufInfo.size = size;
		bufInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		bufInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;

		struct RIBuffer_s tmp = { 0 };
		VmaAllocationInfo vmaInfo = { 0 };
		if( !VK_WrapResult( vmaCreateBuffer( device->vk.vmaAllocator, &bufInfo, &allocInfo, &tmp.vk.buffer, &tmp.vk.allocation, &vmaInfo ) ) || !vmaInfo.pMappedData ) {
			// Leave `out` empty (data == NULL): callers skip the write and End* skips the copy.
			Com_Printf( S_COLOR_RED "Resource upload: failed to allocate a %zu byte staging buffer\n", size );
			if( tmp.vk.buffer )
				vmaDestroyBuffer( device->vk.vmaAllocator, tmp.vk.buffer, tmp.vk.allocation );
			memset( out, 0, sizeof( *out ) );
			return;
		}

		arrpush( group->temporary_buffers[group->active_set], tmp );

		out->offset = 0;
		out->size = size;
		out->data = vmaInfo.pMappedData;
		out->buffer = tmp.vk.buffer;
		out->alloc = tmp.vk.allocation;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		const struct RIBufferDesc_s desc = { .size = size, .usage = RI_BUFFER_USAGE_NONE, .memoryLocation = RI_MEMORY_HOST_UPLOAD };
		struct RIBuffer_s tmp = { 0 };
		if( InitRIBuffer( device, &desc, &tmp ) != RI_SUCCESS ) {
			Com_Printf( S_COLOR_RED "Resource upload: failed to allocate a %zu byte staging buffer\n", size );
			memset( out, 0, sizeof( *out ) );
			return;
		}
		arrpush( group->temporary_buffers[group->active_set], tmp );
		out->offset = 0;
		out->size = size;
		out->data = RIBufferMappedData( device, &tmp );
		out->mtlBuffer = tmp.mtl.buffer;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		const struct RIBufferDesc_s desc = { .size = size, .usage = RI_BUFFER_USAGE_NONE, .memoryLocation = RI_MEMORY_HOST_UPLOAD };
		struct RIBuffer_s tmp = { 0 };
		if( InitRIBuffer( device, &desc, &tmp ) != RI_SUCCESS ) {
			Com_Printf( S_COLOR_RED "Resource upload: failed to allocate a %zu byte staging buffer\n", size );
			memset( out, 0, sizeof( *out ) );
			return;
		}
		arrpush( group->temporary_buffers[group->active_set], tmp );
		out->offset = 0;
		out->size = size;
		out->data = RIBufferMappedData( device, &tmp );
		out->d3d12Buffer = tmp.d3d12.buffer;
	}
#endif
}

/*
 * __ResolveStageMemory
 *
 * Try the staging buffer first; fall back to a temporary buffer.
 */
static void __ResolveStageMemory( struct RIDevice_s *device, struct RITransferCommandGroup_s *group, size_t size, size_t alignment, struct RIMappedMemoryRange *out )
{
	if( !__AllocateFromStageBuffer( device, group, size, alignment, out ) )
		__AllocateTemporaryBuffer( device, group, size, out );
}

/* =======================================================================
 * Public API
 * ======================================================================= */

void RI_InitResourceUploader( struct RIDevice_s *device, struct RIResourceUploader_s *res )
{
	assert( res );
	memset( res, 0, sizeof( *res ) );

	/* Upload group on the graphics queue (matches Zig: upload_resource) */
	__InitTransferCommandGroup( device, &res->upload_resource, &device->queues[RI_QUEUE_GRAPHICS] );

	struct RIQueue_s *copyQueue = &device->queues[RI_QUEUE_COPY];
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( copyQueue->vk.queue == VK_NULL_HANDLE )
			copyQueue = &device->queues[RI_QUEUE_GRAPHICS];
	}
#endif
	__InitTransferCommandGroup( device, &res->copy_resource, copyQueue );
}

void RI_FreeResourceUploader( struct RIDevice_s *device, struct RIResourceUploader_s *res )
{
	assert( res );
	__FreeTransferCommandGroup( device, &res->upload_resource );
	__FreeTransferCommandGroup( device, &res->copy_resource );
	memset( res, 0, sizeof( *res ) );
}

static inline bool __NeedsPostBarrier( uint32_t postState )
{
	return postState != RI_RESOURCE_STATE_UNDEFINED && postState != RI_RESOURCE_STATE_COPY_DST;
}

/* -----------------------------------------------------------------------
 * Buffer copy
 * ----------------------------------------------------------------------- */

void RI_ResourceBeginCopyBuffer( struct RIDevice_s *device, struct RIResourceUploader_s *res, struct RIResourceBufferTransaction_s *trans )
{
	__AcquireCmd( device, &res->upload_resource );
	__ResolveStageMemory( device, &res->upload_resource, trans->size, 4, &trans->mapped );
}

void RI_ResourceEndCopyBuffer( struct RIDevice_s *device, struct RIResourceUploader_s *res, struct RIResourceBufferTransaction_s *trans )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( !trans->mapped.data )
			return; // staging allocation failed (already logged)
		VkBufferCopy region = { 0 };
		region.srcOffset = trans->mapped.offset;
		region.dstOffset = trans->offset;
		region.size = trans->size;

		struct RICmd_s *cmd = __AcquireCmd( device, &res->upload_resource );

		if( trans->currentState != RI_RESOURCE_STATE_COPY_DST ) {
			RICmdBufferBarrier( device, cmd, &( struct RIBufferBarrier_s ){
				.buffer = &trans->target,
				.before = trans->currentState,
				.beforeStages = trans->currentStages,
				.after = RI_RESOURCE_STATE_COPY_DST,
				.afterStages = RI_BARRIER_STAGE_COPY,
			} );
		}

		vkCmdCopyBuffer( cmd->vk.cmd, trans->mapped.buffer, trans->target.vk.buffer, 1, &region );

		if( __NeedsPostBarrier( trans->postState ) ) {
			RICmdBufferBarrier( device, cmd, &( struct RIBufferBarrier_s ){
				.buffer = &trans->target,
				.before = RI_RESOURCE_STATE_COPY_DST,
				.beforeStages = RI_BARRIER_STAGE_COPY,
				.after = trans->postState,
				.afterStages = trans->postStages,
			} );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( !trans->mapped.data )
			return; // staging allocation failed (already logged)
		if( trans->offset % 4 || trans->size % 4 ) {
			// Blits work in units of 4 bytes on macOS, 16 bit indices don't. The ranges written this way belong
			// to newly loaded geometry, which nothing in flight reads yet, so the CPU can write them directly.
			uint8_t *dst = RIBufferMappedData( device, &trans->target );
			assert( dst );
			if( !dst )
				return;
			memcpy( dst + trans->offset, trans->mapped.data, trans->size );
			if( !device->physicalAdapter.mtl.hasUnifiedMemory )
				mtlc_buffer_did_modify_range( trans->target.mtl.buffer, (struct ns_range){ trans->offset, trans->size } );
			return;
		}
		__MTL_PublishStaging( device, &trans->mapped );
		__AcquireCmd( device, &res->upload_resource );
		mtlc_blit_command_encoder_copy_buffer_to_buffer( res->upload_resource.mtl.blit, trans->mapped.mtlBuffer, trans->mapped.offset, trans->target.mtl.buffer, trans->offset, trans->size );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		if( !trans->mapped.data )
			return; // staging allocation failed (already logged)
		struct RICmd_s *cmd = __AcquireCmd( device, &res->upload_resource );
		struct RIBufferBarrier_s barrier = {
			.buffer = &trans->target,
			.before = trans->currentState,
			.beforeStages = trans->currentStages,
			.after = RI_RESOURCE_STATE_COPY_DST,
			.afterStages = RI_BARRIER_STAGE_COPY,
		};
		RICmdBufferBarrier( device, cmd, &barrier ); // also from COPY_DST, which a buffer doesn't stay in across submits
		RI_D3D12_CmdCopyBuffer( cmd, &trans->mapped, &trans->target, trans->offset, trans->size );
		if( __NeedsPostBarrier( trans->postState ) ) {
			barrier.before = RI_RESOURCE_STATE_COPY_DST;
			barrier.beforeStages = RI_BARRIER_STAGE_COPY;
			barrier.after = trans->postState;
			barrier.afterStages = trans->postStages;
			RICmdBufferBarrier( device, cmd, &barrier );
		}
	}
#endif
}

/* -----------------------------------------------------------------------
 * Texture copy
 * ----------------------------------------------------------------------- */

void RI_ResourceBeginCopyTexture( struct RIDevice_s *device, struct RIResourceUploader_s *res, struct RIResourceTextureTransaction_s *trans )
{
	const struct RIFormatProps_s *formatProps = GetRIFormatProps( trans->format );
	// The pitch must be a multiple of the texel block size as well as the device row alignment, or
	// alignRowPitch / stride (bufferRowLength, in EndCopyTexture) truncates and the rows skew. For RGB8
	// the two aren't related by a power of two, hence the LCM rather than Q_ALIGN_TO.
	const uint64_t rowAlignment = __LeastCommonMultiple( Q_MAX( device->physicalAdapter.uploadBufferTextureRowAlignment, 1 ), formatProps->stride );
	const uint64_t alignedRowPitch = __AlignUpAny( trans->rowPitch, rowAlignment );
	const uint64_t alignedSlicePitch = (uint64_t)trans->sliceNum * alignedRowPitch;
	// A 3D upload stages every depth slice back to back at alignSlicePitch.
	const uint64_t stagingSize = alignedSlicePitch * Q_MAX( trans->depth, 1 );

	trans->alignRowPitch = (uint32_t)alignedRowPitch;
	trans->alignSlicePitch = (uint32_t)alignedSlicePitch;

	// bufferOffset must be a multiple of the texel block size and the device's
	// optimalBufferCopyOffsetAlignment (Vulkan spec, vkCmdCopyBufferToImage), and of 4.
	const size_t offsetAlign = (size_t)__LeastCommonMultiple( __LeastCommonMultiple( Q_MAX( device->physicalAdapter.uploadBufferOffsetAlignment, 1 ), formatProps->stride ), 4 );

	__AcquireCmd( device, &res->upload_resource );
	__ResolveStageMemory( device, &res->upload_resource, stagingSize, offsetAlign, &trans->mapped );
}

void RI_ResourceEndCopyTexture( struct RIDevice_s *device, struct RIResourceUploader_s *res, struct RIResourceTextureTransaction_s *trans )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( !trans->mapped.data )
			return; // staging allocation failed (already logged)
		const struct RIFormatProps_s *formatProps = GetRIFormatProps( trans->format );

		// bufferRowLength / bufferImageHeight describe the layout of the staging
		// buffer in texels, and must match the strides used to write it. The CPU
		// writes rows at alignRowPitch (which equals rowPitch on AMD/Intel where
		// optimalBufferCopyRowPitchAlignment == 1, but is 256-aligned on NVIDIA).
		// Deriving from the unaligned rowPitch caused texture corruption on NVIDIA.
		const uint32_t rowBlockNum = trans->alignRowPitch / formatProps->stride;
		const uint32_t bufferRowLength = rowBlockNum * formatProps->blockWidth;
		const uint32_t sliceRowNum = trans->alignSlicePitch / trans->alignRowPitch;
		const uint32_t bufferImageHeight = sliceRowNum * formatProps->blockHeight;

		VkBufferImageCopy region = { 0 };
		region.bufferOffset = trans->mapped.offset;
		region.bufferRowLength = bufferRowLength;
		region.bufferImageHeight = bufferImageHeight;
		region.imageOffset.x = trans->x;
		region.imageOffset.y = trans->y;
		region.imageOffset.z = trans->z;
		region.imageExtent.width = trans->width;
		region.imageExtent.height = trans->height;
		region.imageExtent.depth = trans->depth;
		region.imageSubresource.mipLevel = trans->mipOffset;
		region.imageSubresource.baseArrayLayer = trans->arrayOffset;
		region.imageSubresource.layerCount = 1;
		region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;

		struct RICmd_s *cmd = __AcquireCmd( device, &res->upload_resource );
		struct RIImageBarrier_s barrier = {
			.texture = &trans->target,
			.aspect = RI_BARRIER_ASPECT_COLOR,
			.baseMip = (uint16_t)trans->mipOffset,
			.mipCount = 1,
			.baseLayer = (uint16_t)trans->arrayOffset,
			.layerCount = 1,
		};

		if( trans->currentState != RI_RESOURCE_STATE_COPY_DST ) {
			barrier.before = trans->currentState;
			barrier.beforeStages = trans->currentStages;
			barrier.after = RI_RESOURCE_STATE_COPY_DST;
			barrier.afterStages = RI_BARRIER_STAGE_COPY;
			RICmdImageBarrier( device, cmd, &barrier );
		}

		vkCmdCopyBufferToImage( cmd->vk.cmd, trans->mapped.buffer, trans->target.vk.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region );

		if( __NeedsPostBarrier( trans->postState ) ) {
			barrier.before = RI_RESOURCE_STATE_COPY_DST;
			barrier.beforeStages = RI_BARRIER_STAGE_COPY;
			barrier.after = trans->postState;
			barrier.afterStages = trans->postStages;
			RICmdImageBarrier( device, cmd, &barrier );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( !trans->mapped.data )
			return; // staging allocation failed (already logged)
		__MTL_PublishStaging( device, &trans->mapped );
		__AcquireCmd( device, &res->upload_resource );
		mtlc_blit_command_encoder_copy_buffer_to_texture( res->upload_resource.mtl.blit, trans->mapped.mtlBuffer, trans->mapped.offset, trans->alignRowPitch, trans->alignSlicePitch,
														  (struct mtlc_size){ .width = trans->width, .height = trans->height, .depth = Q_MAX( trans->depth, 1 ) }, trans->target.mtl.texture,
														  trans->arrayOffset, trans->mipOffset, (struct mtlc_origin){ .x = trans->x, .y = trans->y, .z = trans->z } );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		if( !trans->mapped.data )
			return; // staging allocation failed (already logged)
		struct RICmd_s *cmd = __AcquireCmd( device, &res->upload_resource );
		struct RIImageBarrier_s barrier = {
			.texture = &trans->target,
			.before = trans->currentState,
			.beforeStages = trans->currentStages,
			.after = RI_RESOURCE_STATE_COPY_DST,
			.afterStages = RI_BARRIER_STAGE_COPY,
			.aspect = RI_BARRIER_ASPECT_COLOR,
			.baseMip = (uint16_t)trans->mipOffset,
			.mipCount = 1,
			.baseLayer = (uint16_t)trans->arrayOffset,
			.layerCount = 1,
		};
		if( trans->currentState != RI_RESOURCE_STATE_COPY_DST )
			RICmdImageBarrier( device, cmd, &barrier );
		RI_D3D12_CmdCopyToTexture( cmd, trans );
		if( __NeedsPostBarrier( trans->postState ) ) {
			barrier.before = RI_RESOURCE_STATE_COPY_DST;
			barrier.beforeStages = RI_BARRIER_STAGE_COPY;
			barrier.after = trans->postState;
			barrier.afterStages = trans->postStages;
			RICmdImageBarrier( device, cmd, &barrier );
		}
	}
#endif
}

/* -----------------------------------------------------------------------
 * Mip generation
 * ----------------------------------------------------------------------- */

bool RI_FormatSupportsMipGeneration( struct RIDevice_s *device, uint32_t format )
{
	const struct RIFormatProps_s *props = GetRIFormatProps( format );
	if( !props || props->blockWidth > 1 )
		return false; // compressed images can't be blitted into
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VkFormatProperties properties = { 0 };
		vkGetPhysicalDeviceFormatProperties( device->physicalAdapter.vk.physicalDevice, RIFormatToVK( format ), &properties );
		const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
		return ( properties.optimalTilingFeatures & required ) == required;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		return RI_MTL_FormatSupportsMipmaps( format );
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_FormatSupportsMipGeneration( device, format );
	}
#endif
	return false;
}

void RI_ResourceGenerateMips( struct RIDevice_s *device, struct RIResourceUploader_s *res, const struct RIGenerateMipsDesc_s *desc )
{
	if( desc->mipNum <= 1 )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		// vkCmdBlitImage needs a graphics queue, so this has to go through upload_resource, never copy_resource
		struct RICmd_s *cmd = __AcquireCmd( device, &res->upload_resource );
		const uint32_t layerNum = Q_MAX( desc->layerNum, 1 );

		struct RIImageBarrier_s barriers[2];
		barriers[0] = (struct RIImageBarrier_s){
			.texture = &desc->target,
			.before = desc->currentState,
			.beforeStages = desc->currentStages,
			.after = RI_RESOURCE_STATE_COPY_SRC,
			.afterStages = RI_BARRIER_STAGE_BLIT,
			.aspect = RI_BARRIER_ASPECT_COLOR,
			.baseMip = 0,
			.mipCount = 1,
			.baseLayer = (uint16_t)desc->arrayOffset,
			.layerCount = (uint16_t)layerNum,
		};
		barriers[1] = barriers[0];
		barriers[1].before = RI_RESOURCE_STATE_UNDEFINED;
		// discarded, but an earlier frame may still be sampling them
		barriers[1].beforeStages = RI_BARRIER_STAGE_ALL_COMMANDS;
		barriers[1].after = RI_RESOURCE_STATE_COPY_DST;
		barriers[1].baseMip = 1;
		barriers[1].mipCount = (uint16_t)( desc->mipNum - 1 );
		RICmdBarrier( device, cmd, &( struct RIBarrierGroupDesc_s ){ .imageBarriers = barriers, .numImageBarriers = 2 } );

		for( uint32_t i = 1; i < desc->mipNum; i++ ) {
			VkImageBlit region = { 0 };
			region.srcSubresource = (VkImageSubresourceLayers){ VK_IMAGE_ASPECT_COLOR_BIT, i - 1, desc->arrayOffset, layerNum };
			region.srcOffsets[1] = (VkOffset3D){ (int32_t)Q_MAX( desc->width >> ( i - 1 ), 1 ), (int32_t)Q_MAX( desc->height >> ( i - 1 ), 1 ), 1 };
			region.dstSubresource = (VkImageSubresourceLayers){ VK_IMAGE_ASPECT_COLOR_BIT, i, desc->arrayOffset, layerNum };
			region.dstOffsets[1] = (VkOffset3D){ (int32_t)Q_MAX( desc->width >> i, 1 ), (int32_t)Q_MAX( desc->height >> i, 1 ), 1 };
			vkCmdBlitImage( cmd->vk.cmd, desc->target.vk.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, desc->target.vk.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_LINEAR );

			// this level is the next one's source
			struct RIImageBarrier_s toSrc = barriers[0];
			toSrc.before = RI_RESOURCE_STATE_COPY_DST;
			toSrc.beforeStages = RI_BARRIER_STAGE_BLIT;
			toSrc.baseMip = (uint16_t)i;
			RICmdImageBarrier( device, cmd, &toSrc );
		}

		struct RIImageBarrier_s post = barriers[0];
		post.before = RI_RESOURCE_STATE_COPY_SRC;
		post.beforeStages = RI_BARRIER_STAGE_BLIT;
		post.after = desc->postState;
		post.afterStages = desc->postStages;
		post.mipCount = (uint16_t)desc->mipNum;
		RICmdImageBarrier( device, cmd, &post );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// Rebuilds every layer, not just the requested ones. Layers whose mip 0 isn't there yet get theirs when
		// it is, so the chain is right once the last layer has been through here.
		__AcquireCmd( device, &res->upload_resource );
		mtlc_blit_command_encoder_generate_mipmaps( res->upload_resource.mtl.blit, desc->target.mtl.texture );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		struct RICmd_s *cmd = __AcquireCmd( device, &res->upload_resource );
		RI_D3D12_CmdGenerateMips( device, cmd, (uint32_t)res->upload_resource.active_set, desc );
	}
#endif
}

/* -----------------------------------------------------------------------
 * Submit
 *
 * Ends and submits the upload command buffer, signalling the set's fence and
 * semaphore, then advances to the next set. No-ops if nothing was recorded.
 * ----------------------------------------------------------------------- */

#if ( DEVICE_IMPL_VULKAN )
struct RIResourceUploaderVKResult_s RI_VKFlushResourceUpdate( struct RIDevice_s *device, struct RIResourceUploader_s *res, size_t num_semaphores, VkSemaphoreSubmitInfo *wait_semaphore_info )
{
	struct RITransferCommandGroup_s *group = &res->upload_resource;
	const size_t active_set = group->active_set;

	/* Early-out: nothing was recorded – return the current fence/semaphore
	 * with signaled = false so the caller knows no submit occurred. */
	if( !group->is_recording ) {
		return (struct RIResourceUploaderVKResult_s){
			.vk =
				{
					.fence = group->vk.fences[active_set],
					.semaphore = group->vk.semaphores[active_set],
				},
			.signaled = false,
		};
	}

	VK_WrapResult( vkEndCommandBuffer( group->cmd[active_set].vk.cmd ) );

	VkCommandBufferSubmitInfo cmdSubmit = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	cmdSubmit.commandBuffer = group->cmd[active_set].vk.cmd;
	cmdSubmit.deviceMask = 0;

	VkSemaphoreSubmitInfo signalSem = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	signalSem.semaphore = group->vk.semaphores[active_set];
	signalSem.value = 0; /* binary semaphore */
	signalSem.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
	signalSem.deviceIndex = 0;

	VkSubmitInfo2 submitInfo = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	submitInfo.commandBufferInfoCount = 1;
	submitInfo.pCommandBufferInfos = &cmdSubmit;
	submitInfo.waitSemaphoreInfoCount = (uint32_t)num_semaphores;
	submitInfo.pWaitSemaphoreInfos = wait_semaphore_info;
	submitInfo.signalSemaphoreInfoCount = 1;
	submitInfo.pSignalSemaphoreInfos = &signalSem;

	/* Fence must already be signalled before we reset it; assert to catch bugs. */
	assert( vkGetFenceStatus( device->vk.device, group->vk.fences[active_set] ) == VK_SUCCESS );
	VK_WrapResult( vkResetFences( device->vk.device, 1, &group->vk.fences[active_set] ) );
	VK_WrapResult( vkQueueSubmit2( group->queue->vk.queue, 1, &submitInfo, group->vk.fences[active_set] ) );

	group->active_set = ( active_set + 1 ) % RI_RESOURCE_MAX_SETS;
	group->is_recording = false;

	return (struct RIResourceUploaderVKResult_s){
		.vk =
			{
				.fence = group->vk.fences[active_set],
				.semaphore = group->vk.semaphores[active_set],
			},
		.signaled = true,
	};
}
#endif

#if ( DEVICE_IMPL_MTL )
void RI_MTLFlushResourceUpdate( struct RIDevice_s *device, struct RIResourceUploader_s *res )
{
	struct RITransferCommandGroup_s *group = &res->upload_resource;
	const size_t set = group->active_set;
	if( !group->is_recording )
		return;
	mtlc_blit_command_encoder_end_encoding( group->mtl.blit );
	group->mtl.signalValues[set] = RITimelineNext( &group->mtl.timeline );
	mtlc_command_buffer_encode_signal_event( group->cmd[set].mtl.cmd, group->mtl.timeline.mtl.event, group->mtl.signalValues[set] );
	mtlc_command_buffer_commit( group->cmd[set].mtl.cmd );
	__MTL_ReleaseRecording( group );
	group->active_set = ( set + 1 ) % RI_RESOURCE_MAX_SETS;
}
#endif

#if ( DEVICE_IMPL_D3D12 )
void RI_D3D12FlushResourceUpdate( struct RIDevice_s *device, struct RIResourceUploader_s *res )
{
	struct RITransferCommandGroup_s *group = &res->upload_resource;
	const size_t set = group->active_set;
	if( !group->is_recording )
		return;
	EndRICmd( device, &group->cmd[set] );
	group->d3d12.signalValues[set] = RITimelineNext( &group->d3d12.timeline );
	RI_D3D12_Submit( device, group->queue, &group->cmd[set], &group->d3d12.timeline, group->d3d12.signalValues[set] );
	group->is_recording = false;
	group->active_set = ( set + 1 ) % RI_RESOURCE_MAX_SETS;
}
#endif
