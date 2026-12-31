#ifndef RI_QUERY_H
#define RI_QUERY_H

// Pools of GPU queries with a non-blocking host read. Results are 64 bit and only mean something once the
// submit that recorded them has finished, which the caller has to track (a timeline value, or an idle wait).
//
// Record RICmdResetQueryPool before the first RICmdBeginQuery of a range and RICmdResolveQueryPool after the
// last RICmdEndQuery, both outside a render pass. Which of the two does the work depends on the backend.

#include "ri_types.h"

struct RIAccelStructure_s;

enum RIQueryType_e {
	// Exact number of samples that passed. Falls back to _BINARY where the device can't count; the type that
	// was granted is in RIQueryPool_s.type.
	RI_QUERY_TYPE_OCCLUSION,
	// Zero, or some non-zero value if any sample passed.
	RI_QUERY_TYPE_OCCLUSION_BINARY,
	// Size of an acceleration structure after compaction, written by RICmdWriteAccelCompactedSize. Not on
	// Metal: creating the pool fails there, or without acceleration structures.
	RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE,
};

struct RIQueryPool_s {
	uint32_t queryNum; // 0 => not created
	uint32_t resolvedNum; // queries that can be read back
	uint8_t type; // RIQueryType_e, as granted
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkQueryPool pool;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			uint32_t base; // byte offset of this pool in RIDevice_s.mtl.visibilityBuffer
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			struct RID3D12QueryPool_s *pool;
		} d3d12;
#endif
	};
};

int InitRIQueryPool( struct RIDevice_s *dev, enum RIQueryType_e type, uint32_t queryNum, struct RIQueryPool_s *pool );
// Immediate; the GPU must be done with it.
void FreeRIQueryPool( struct RIDevice_s *dev, struct RIQueryPool_s *pool );

void RICmdResetQueryPool( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t first, uint32_t num );
// Inside a render pass. Occlusion queries don't nest.
void RICmdBeginQuery( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t index );
void RICmdEndQuery( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t index );
void RICmdResolveQueryPool( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t first, uint32_t num );
// `as` must be built with RI_ACCEL_BUILD_ALLOW_COMPACTION, and that build made visible with a barrier.
void RICmdWriteAccelCompactedSize( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIQueryPool_s *pool, uint32_t index, const struct RIAccelStructure_s *as );

// Never blocks. Returns false, leaving results alone, when they aren't available yet.
bool RIGetQueryResults( struct RIDevice_s *dev, const struct RIQueryPool_s *pool, uint32_t first, uint32_t num, uint64_t *results );

#endif
