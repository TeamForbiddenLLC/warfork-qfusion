#include "ri_query.h"

#include "../qcommon/qcommon.h"

#include "ri_accel.h"
#include "ri_mtl.h"
#include "ri_vk.h"
#include "ri_d3d12.h"

// Metal attaches one visibility buffer to a render pass, so every pool is a range of the same buffer. 64 KiB
// is the offset limit on the oldest GPUs.
#define RI_MTL_VISIBILITY_BUFFER_SIZE 65536

static bool __RI_QueryRangeValid( const struct RIQueryPool_s *pool, uint32_t first, uint32_t num )
{
	return num > 0 && first < pool->queryNum && num <= pool->queryNum - first;
}

int InitRIQueryPool( struct RIDevice_s *dev, enum RIQueryType_e type, uint32_t queryNum, struct RIQueryPool_s *pool )
{
	memset( pool, 0, sizeof( *pool ) );
	if( queryNum == 0 )
		return RI_FAIL;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( type == RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE && !dev->accelStructures )
			return RI_FAIL;
		if( type == RI_QUERY_TYPE_OCCLUSION && !dev->vk.occlusionQueryPrecise )
			type = RI_QUERY_TYPE_OCCLUSION_BINARY;
		VkQueryPoolCreateInfo createInfo = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
		createInfo.queryType = type == RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE ? VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR : VK_QUERY_TYPE_OCCLUSION;
		createInfo.queryCount = queryNum;
		if( !VK_WrapResult( vkCreateQueryPool( dev->vk.device, &createInfo, NULL, &pool->vk.pool ) ) )
			return RI_FAIL;
		pool->queryNum = queryNum;
		pool->resolvedNum = queryNum; // always host-readable
		pool->type = type;
		return RI_SUCCESS;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( type == RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE )
			return RI_FAIL;
		if( mtlc_buffer_is_nil( dev->mtl.visibilityBuffer ) ) {
			// Shared on every GPU, so results need no copy
			dev->mtl.visibilityBuffer = mtlc_device_new_buffer( dev->mtl.device, RI_MTL_VISIBILITY_BUFFER_SIZE, MTLC_RESOURCE_STORAGE_MODE_SHARED );
			if( mtlc_buffer_is_nil( dev->mtl.visibilityBuffer ) )
				return RI_FAIL;
		}
		const uint64_t size = (uint64_t)queryNum * sizeof( uint64_t );
		if( size > RI_MTL_VISIBILITY_BUFFER_SIZE - dev->mtl.visibilityUsed ) {
			Com_Printf( S_COLOR_YELLOW "MTL: no room for %u more occlusion queries\n", queryNum );
			return RI_FAIL;
		}
		pool->mtl.base = dev->mtl.visibilityUsed;
		dev->mtl.visibilityUsed += (uint32_t)size;
		pool->queryNum = queryNum;
		pool->type = type;
		return RI_SUCCESS;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		if( type == RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE && !dev->accelStructures )
			return RI_FAIL;
		pool->d3d12.pool = RI_D3D12_CreateQueryPool( dev, type, queryNum );
		if( !pool->d3d12.pool )
			return RI_FAIL;
		pool->queryNum = queryNum;
		pool->type = type;
		return RI_SUCCESS;
	}
#endif
	return RI_FAIL;
}

void FreeRIQueryPool( struct RIDevice_s *dev, struct RIQueryPool_s *pool )
{
	if( pool->queryNum == 0 )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkDestroyQueryPool( dev->vk.device, pool->vk.pool, NULL );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// ranges are handed out in order; only the last one can be given back
		if( pool->mtl.base + pool->queryNum * sizeof( uint64_t ) == dev->mtl.visibilityUsed )
			dev->mtl.visibilityUsed = pool->mtl.base;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_FreeQueryPool( pool->d3d12.pool );
	}
#endif
	memset( pool, 0, sizeof( *pool ) );
}

void RICmdResetQueryPool( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t first, uint32_t num )
{
	if( !__RI_QueryRangeValid( pool, first, num ) )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkCmdResetQueryPool( cmd->vk.cmd, pool->vk.pool, first, num );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// a query nothing is drawn under never writes its slot
		struct mtlc_blit_command_encoder blit = mtlc_command_buffer_blit_command_encoder( cmd->mtl.cmd );
		const struct ns_range range = { pool->mtl.base + first * sizeof( uint64_t ), num * sizeof( uint64_t ) };
		mtlc_blit_command_encoder_fill_buffer( blit, dev->mtl.visibilityBuffer, range, 0 );
		mtlc_blit_command_encoder_end_encoding( blit );
		pool->resolvedNum = 0;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		pool->resolvedNum = 0; // beginning a query resets it
	}
#endif
}

void RICmdBeginQuery( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t index )
{
	(void)dev;
	if( !__RI_QueryRangeValid( pool, index, 1 ) )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkCmdBeginQuery( cmd->vk.cmd, pool->vk.pool, index, pool->type == RI_QUERY_TYPE_OCCLUSION ? VK_QUERY_CONTROL_PRECISE_BIT : 0 );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		mtlc_render_command_encoder_set_visibility_result_mode( cmd->mtl.encoder,
			pool->type == RI_QUERY_TYPE_OCCLUSION ? MTLC_VISIBILITY_RESULT_MODE_COUNTING : MTLC_VISIBILITY_RESULT_MODE_BOOLEAN,
			pool->mtl.base + index * sizeof( uint64_t ) );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdBeginQuery( cmd, pool->d3d12.pool, index );
	}
#endif
}

void RICmdEndQuery( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t index )
{
	(void)dev;
	if( !__RI_QueryRangeValid( pool, index, 1 ) )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkCmdEndQuery( cmd->vk.cmd, pool->vk.pool, index );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		mtlc_render_command_encoder_set_visibility_result_mode( cmd->mtl.encoder, MTLC_VISIBILITY_RESULT_MODE_DISABLED, 0 );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdEndQuery( cmd, pool->d3d12.pool, index );
	}
#endif
}

void RICmdResolveQueryPool( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t first, uint32_t num )
{
	(void)dev;
	(void)cmd;
	if( !__RI_QueryRangeValid( pool, first, num ) )
		return;
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		pool->resolvedNum = Q_MAX( pool->resolvedNum, first + num );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdResolveQueries( cmd, pool->d3d12.pool, first, num );
		pool->resolvedNum = Q_MAX( pool->resolvedNum, first + num );
	}
#endif
}

void RICmdWriteAccelCompactedSize( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t index, const struct RIAccelStructure_s *as )
{
	(void)dev;
	assert( pool->type == RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE );
	assert( as->flags & RI_ACCEL_BUILD_ALLOW_COMPACTION );
	if( !__RI_QueryRangeValid( pool, index, 1 ) )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkCmdWriteAccelerationStructuresPropertiesKHR( cmd->vk.cmd, 1, &as->vk.handle, VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, pool->vk.pool, index );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdWriteAccelCompactedSize( cmd, pool->d3d12.pool, index, as );
	}
#endif
}

bool RIGetQueryResults( struct RIDevice_s *dev, const struct RIQueryPool_s *pool, uint32_t first, uint32_t num, uint64_t *results )
{
	if( !__RI_QueryRangeValid( pool, first, num ) || first + num > pool->resolvedNum )
		return false;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		// VK_NOT_READY is an answer rather than an error, but anything negative is one
		const VkResult result = vkGetQueryPoolResults( dev->vk.device, pool->vk.pool, first, num, sizeof( uint64_t ) * num, results, sizeof( uint64_t ), VK_QUERY_RESULT_64_BIT );
		return result == VK_NOT_READY ? false : VK_WrapResult( result );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		const uint8_t *data = mtlc_buffer_contents( dev->mtl.visibilityBuffer );
		memcpy( results, data + pool->mtl.base + first * sizeof( uint64_t ), num * sizeof( uint64_t ) );
		return true;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		memcpy( results, RI_D3D12_QueryResults( pool->d3d12.pool ) + first, num * sizeof( uint64_t ) );
		return true;
	}
#endif
	return false;
}
