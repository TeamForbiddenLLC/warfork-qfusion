#include "../qcommon/qcommon.h"
#include "ri_gpu_profiler.h"
#include "ri_d3d12.h"
#include "stb_ds.h"

// Timestamps are taken at ALL_COMMANDS: TOP_OF_PIPE for the begin isn't ordered after earlier work, so a
// scope would absorb the tail of whatever was still in flight before it.
#define RI_GPU_PROFILER_TIMESTAMP_STAGE VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT

#if ( DEVICE_IMPL_MTL )
#include <time.h>

#define RI_GPU_PROFILER_MAX_ENCODERS ( RI_GPU_PROFILER_MAX_QUERIES / 2 )

// Metal doesn't publish the GPU clock rate, so it is measured against the CPU's.
static void __MTL_Calibrate( struct RIDevice_s *dev, struct RIGpuProfiler_s *p )
{
	struct timespec ts;
	uint64_t cpu = 0, gpu = 0;
	mtlc_device_sample_timestamps( dev->mtl.device, &cpu, &gpu );
	clock_gettime( CLOCK_MONOTONIC, &ts );
	const uint64_t now = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
	if( p->mtlAnchorGpu == 0 ) {
		p->mtlAnchorGpu = gpu;
		p->mtlAnchorCpuNs = now;
		return;
	}
	// too short a span measures the jitter of the two calls instead
	if( gpu > p->mtlAnchorGpu && now - p->mtlAnchorCpuNs >= 100000000ull )
		p->ticksToMs = (double)( now - p->mtlAnchorCpuNs ) / 1.0e6 / (double)( gpu - p->mtlAnchorGpu );
}
#endif

void InitRIGpuProfiler( struct RIDevice_s *dev, uint32_t numSlots, struct RIGpuProfiler_s *profiler )
{
	if( profiler->numSlots > 0 )
		FreeRIGpuProfiler( dev, profiler );
	memset( profiler, 0, sizeof( struct RIGpuProfiler_s ) );
	assert( numSlots > 0 && numSlots <= RI_GPU_PROFILER_MAX_SLOTS );
	// clamp in release too: slots[] is fixed size
	numSlots = bound( 1, numSlots, RI_GPU_PROFILER_MAX_SLOTS );
	profiler->numSlots = numSlots;
	profiler->activeSlot = 0;
	profiler->enabled = false;
	profiler->ticksToMs = 0;
	profiler->validBitsMask = ~(uint64_t)0;
	profiler->totalMs = 0;
	for( uint32_t i = 0; i < numSlots; i++ ) {
		profiler->slots[i].timelineValue = 0;
		profiler->slots[i].resolved = true;
		profiler->slots[i].queryCount = 0;
		profiler->slots[i].scopes = NULL;
	}
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			uint32_t familyCount = 0;
			vkGetPhysicalDeviceQueueFamilyProperties( dev->physicalAdapter.vk.physicalDevice, &familyCount, NULL );
			VkQueueFamilyProperties *familyProps = malloc( sizeof( VkQueueFamilyProperties ) * familyCount );
			vkGetPhysicalDeviceQueueFamilyProperties( dev->physicalAdapter.vk.physicalDevice, &familyCount, familyProps );

			const uint32_t gfxFamily = dev->queues[RI_QUEUE_GRAPHICS].vk.queueFamilyIdx;
			const uint32_t validBits = ( gfxFamily < familyCount ) ? familyProps[gfxFamily].timestampValidBits : 0;
			free( familyProps );

			profiler->validBitsMask = ( validBits >= 64 ) ? ~(uint64_t)0 : ( ( (uint64_t)1 << validBits ) - 1 );

			// A timestampValidBits of 0 means the graphics queue does not support timestamp queries.
			if( validBits == 0 || dev->physicalAdapter.timestampFrequencyHz == 0 || !dev->vk.hostQueryReset ) {
				profiler->enabled = false;
				return;
			}
			profiler->ticksToMs = 1000.0 / (double)dev->physicalAdapter.timestampFrequencyHz;

			VkQueryPoolCreateInfo createInfo = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
			createInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
			createInfo.queryCount = RI_GPU_PROFILER_MAX_QUERIES;
			for( uint32_t i = 0; i < numSlots; i++ ) {
				if( !VK_WrapResult( vkCreateQueryPool( dev->vk.device, &createInfo, NULL, &profiler->slots[i].vk.pool ) ) )
					return;
			}
			profiler->enabled = true;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( !mtlc_device_supports_stage_boundary_timestamps( dev->mtl.device ) )
			return;
		for( uint32_t i = 0; i < numSlots; i++ ) {
			profiler->slots[i].mtl.samples = mtlc_device_new_timestamp_sample_buffer( dev->mtl.device, RI_GPU_PROFILER_MAX_QUERIES, "ref_nri profiler" );
			if( mtlc_counter_sample_buffer_is_nil( profiler->slots[i].mtl.samples ) )
				return;
		}
		profiler->ticksToMs = 1.0e-6; // Apple GPUs tick in nanoseconds; refined once there is a span to measure
		__MTL_Calibrate( dev, profiler );
		profiler->enabled = true;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		if( dev->physicalAdapter.timestampFrequencyHz == 0 )
			return;
		for( uint32_t i = 0; i < numSlots; i++ ) {
			profiler->slots[i].d3d12.pool = RI_D3D12_CreateQueryPool( dev, RI_D3D12_QUERY_TIMESTAMP, RI_GPU_PROFILER_MAX_QUERIES );
			if( !profiler->slots[i].d3d12.pool )
				return;
		}
		profiler->ticksToMs = 1000.0 / (double)dev->physicalAdapter.timestampFrequencyHz;
		profiler->enabled = true;
	}
#endif
}

void FreeRIGpuProfiler( struct RIDevice_s *dev, struct RIGpuProfiler_s *profiler )
{
	for( uint32_t i = 0; i < profiler->numSlots; i++ ) {
#if ( DEVICE_IMPL_VULKAN )
		if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
			if( profiler->slots[i].vk.pool )
				vkDestroyQueryPool( dev->vk.device, profiler->slots[i].vk.pool, NULL );
		}
#endif
#if ( DEVICE_IMPL_MTL )
		if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
			if( !mtlc_counter_sample_buffer_is_nil( profiler->slots[i].mtl.samples ) )
				mtlc_counter_sample_buffer_release( profiler->slots[i].mtl.samples );
		}
#endif
#if ( DEVICE_IMPL_D3D12 )
		if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
			RI_D3D12_FreeQueryPool( profiler->slots[i].d3d12.pool );
		}
#endif
		arrfree( profiler->slots[i].scopes );
	}
	arrfree( profiler->openStack );
	arrfree( profiler->results );
	memset( profiler, 0, sizeof( struct RIGpuProfiler_s ) );
}

void RIGpuProfilerBeginFrame( struct RIDevice_s *dev, struct RIGpuProfiler_s *p, uint32_t slot, uint64_t timelineValue )
{
	if( !p->enabled )
		return;
	assert( slot < p->numSlots );
	if( slot >= p->numSlots )
		return;

	p->activeSlot = slot;
	struct RIGpuProfilerSlot_s *s = &p->slots[slot];
	s->timelineValue = timelineValue;
	s->resolved = false;
	s->queryCount = 0;
	arrsetlen( s->scopes, 0 );
	arrsetlen( p->openStack, 0 );
	p->openLabels = 0;
	p->frameOpen = true;

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkResetQueryPool( dev->vk.device, s->vk.pool, 0, RI_GPU_PROFILER_MAX_QUERIES );
	}
#endif
}

void RIGpuProfilerEndFrame( struct RIGpuProfiler_s *p )
{
	assert( !p->frameOpen || arrlen( p->openStack ) == 0 );
	p->frameOpen = false;
}

void RIGpuProfilerAbandonFrame( struct RIGpuProfiler_s *p )
{
	if( !p->enabled )
		return;
	p->frameOpen = false;
	// Its timeline value will never be signalled, so resolving it would wait forever / read unwritten queries.
	p->slots[p->activeSlot].resolved = true;
	arrsetlen( p->openStack, 0 );
	p->openLabels = 0;
}

void RIGpuProfilerBeginScope( struct RIDevice_s *dev, struct RIGpuProfiler_s *p, struct RICmd_s *cmd, const char *name )
{
	if( !p->enabled || !p->frameOpen || !cmd )
		return;

	struct RIGpuProfilerSlot_s *s = &p->slots[p->activeSlot];
	const uint32_t depth = (uint32_t)arrlen( p->openStack );
	const uint32_t scopeIdx = (uint32_t)arrlen( s->scopes );

	struct RIGpuProfilerScope_s scope = { .depth = depth, .beginIdx = RI_GPU_PROFILER_INVALID_QUERY, .endIdx = RI_GPU_PROFILER_INVALID_QUERY };
	Q_strncpyz( scope.name, name ? name : "", sizeof( scope.name ) );

	// Only the begin index is taken now; the end index is assigned when the scope closes, so every index
	// below queryCount is actually written and an unclosed scope can't leave a hole that makes the whole
	// range report VK_NOT_READY forever. Once the budget runs out the scope is still recorded (so nesting
	// stays consistent) but resolves to 0 ms.
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) && s->queryCount < RI_GPU_PROFILER_MAX_QUERIES ) {
		scope.beginIdx = s->queryCount++;
		vkCmdWriteTimestamp2( cmd->vk.cmd, RI_GPU_PROFILER_TIMESTAMP_STAGE, s->vk.pool, scope.beginIdx );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// index of the first encoder this scope covers: the open one if there is one, else the next to begin
		const bool inPass = !mtlc_render_command_encoder_is_nil( cmd->mtl.encoder ) && s->queryCount > 0;
		scope.beginIdx = inPass ? s->queryCount - 1 : s->queryCount;
		cmd->mtl.tsBuffer = s->mtl.samples;
		cmd->mtl.tsEncoderCount = &s->queryCount;
		cmd->mtl.tsEncoderCap = RI_GPU_PROFILER_MAX_ENCODERS;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		if( s->queryCount < RI_GPU_PROFILER_MAX_QUERIES ) {
			scope.beginIdx = s->queryCount++;
			RI_D3D12_CmdEndQuery( cmd, s->d3d12.pool, scope.beginIdx ); // timestamps only have an end
		}
		RI_D3D12_CmdBeginLabel( cmd, scope.name );
		p->openLabels++;
	}
#endif

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) && vkCmdBeginDebugUtilsLabelEXT ) {
		VkDebugUtilsLabelEXT label = { VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT };
		label.pLabelName = scope.name;
		vkCmdBeginDebugUtilsLabelEXT( cmd->vk.cmd, &label );
		p->openLabels++;
	}
#endif

	arrpush( s->scopes, scope );
	arrpush( p->openStack, scopeIdx );
}

void RIGpuProfilerEndScope( struct RIDevice_s *dev, struct RIGpuProfiler_s *p, struct RICmd_s *cmd )
{
	if( !p->enabled || !p->frameOpen || !cmd )
		return;
	if( arrlen( p->openStack ) == 0 )
		return;

	const uint32_t scopeIdx = arrpop( p->openStack );
	struct RIGpuProfilerSlot_s *s = &p->slots[p->activeSlot];
	struct RIGpuProfilerScope_s *scope = &s->scopes[scopeIdx];

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) && scope->beginIdx != RI_GPU_PROFILER_INVALID_QUERY && s->queryCount < RI_GPU_PROFILER_MAX_QUERIES ) {
		scope->endIdx = s->queryCount++;
		vkCmdWriteTimestamp2( cmd->vk.cmd, RI_GPU_PROFILER_TIMESTAMP_STAGE, s->vk.pool, scope->endIdx );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) && s->queryCount > scope->beginIdx )
		scope->endIdx = s->queryCount - 1; // last encoder begun while the scope was open
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		if( scope->beginIdx != RI_GPU_PROFILER_INVALID_QUERY && s->queryCount < RI_GPU_PROFILER_MAX_QUERIES ) {
			scope->endIdx = s->queryCount++;
			RI_D3D12_CmdEndQuery( cmd, s->d3d12.pool, scope->endIdx );
			RI_D3D12_CmdResolveQueries( cmd, s->d3d12.pool, scope->beginIdx, 1 );
			RI_D3D12_CmdResolveQueries( cmd, s->d3d12.pool, scope->endIdx, 1 );
		}
		if( p->openLabels > 0 ) {
			RI_D3D12_CmdEndLabel( cmd );
			p->openLabels--;
		}
	}
#endif

#if ( DEVICE_IMPL_VULKAN )
	// Only close labels this profiler opened, so begin/end stay balanced even if the extension appeared
	// between the two calls or a scope was opened while it was unavailable.
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) && p->openLabels > 0 && vkCmdEndDebugUtilsLabelEXT ) {
		vkCmdEndDebugUtilsLabelEXT( cmd->vk.cmd );
		p->openLabels--;
	}
#endif
}

// Copies out a finished slot's timestamps. False when they are unusable.
static bool __ReadTimestamps( struct RIDevice_s *dev, const struct RIGpuProfilerSlot_s *slot, uint64_t timestamps[RI_GPU_PROFILER_MAX_QUERIES] )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VkResult vkResult = vkGetQueryPoolResults( dev->vk.device, slot->vk.pool, 0, slot->queryCount, slot->queryCount * sizeof( uint64_t ), timestamps, sizeof( uint64_t ),
												   VK_QUERY_RESULT_64_BIT );
		// The timeline says the submit finished, so NOT_READY here means the data is unusable; drop it.
		if( vkResult != VK_SUCCESS && vkResult != VK_NOT_READY )
			VK_WrapResult( vkResult );
		return vkResult == VK_SUCCESS;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		return mtlc_counter_sample_buffer_resolve( slot->mtl.samples, 0, slot->queryCount * 2, timestamps ) == slot->queryCount * 2;
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		memcpy( timestamps, RI_D3D12_QueryResults( slot->d3d12.pool ), slot->queryCount * sizeof( uint64_t ) );
		return true;
	}
#endif
	return false;
}

// The ticks a scope began and ended at. False when it wasn't timed.
static bool __ScopeTicks( const struct RIGpuProfilerScope_s *scope, const uint64_t *timestamps, uint64_t *begin, uint64_t *end )
{
	if( scope->beginIdx == RI_GPU_PROFILER_INVALID_QUERY || scope->endIdx == RI_GPU_PROFILER_INVALID_QUERY )
		return false;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		*begin = timestamps[scope->beginIdx];
		*end = timestamps[scope->endIdx];
		return true;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// An encoder that did no work at a boundary leaves 0 or the error value there. Command buffers run in
		// commit order, not recording order, so take the extremes rather than the first and last encoder.
		*begin = UINT64_MAX;
		*end = 0;
		for( uint32_t i = scope->beginIdx; i <= scope->endIdx; i++ ) {
			const uint64_t b = timestamps[i * 2], e = timestamps[i * 2 + 1];
			if( b != 0 && b != MTLC_COUNTER_ERROR_VALUE )
				*begin = Q_MIN( *begin, b );
			if( e != 0 && e != MTLC_COUNTER_ERROR_VALUE )
				*end = Q_MAX( *end, e );
		}
		return *begin <= *end;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		*begin = timestamps[scope->beginIdx];
		*end = timestamps[scope->endIdx];
		return true;
	}
#endif
	return false;
}

void RIGpuProfilerResolve( struct RIDevice_s *dev, struct RIGpuProfiler_s *p, uint64_t completedTimeline )
{
	if( !p->enabled )
		return;

#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		__MTL_Calibrate( dev, p );
#endif

	// Pick the newest finished slot; older finished ones are just marked resolved. Results from the
	// previous resolve stay in place when nothing new is ready, instead of flickering to empty.
	struct RIGpuProfilerSlot_s *newest = NULL;
	for( uint32_t i = 0; i < p->numSlots; i++ ) {
		struct RIGpuProfilerSlot_s *s = &p->slots[i];
		if( s->resolved || s->timelineValue > completedTimeline )
			continue;
		s->resolved = true;
		if( s->queryCount == 0 || s->timelineValue <= p->resultsTimeline )
			continue;
		if( !newest || s->timelineValue > newest->timelineValue )
			newest = s;
	}
	if( !newest )
		return;

	uint64_t timestamps[RI_GPU_PROFILER_MAX_QUERIES];
	if( !__ReadTimestamps( dev, newest, timestamps ) )
		return;

	arrsetlen( p->results, 0 );
	double depth0Total = 0;
	uint64_t frameBegin = UINT64_MAX, frameEnd = 0;
	for( size_t j = 0; j < arrlen( newest->scopes ); j++ ) {
		const struct RIGpuProfilerScope_s *scope = &newest->scopes[j];
		struct RIGpuPassTiming_s timing = { .ms = 0, .depth = scope->depth };
		memcpy( timing.name, scope->name, sizeof( timing.name ) );
		uint64_t begin, end;
		if( __ScopeTicks( scope, timestamps, &begin, &end ) ) {
			// masked difference handles counter wraparound within timestampValidBits
			const uint64_t ticks = ( end - begin ) & p->validBitsMask;
			timing.ms = (float)( (double)ticks * p->ticksToMs );
			frameBegin = Q_MIN( frameBegin, begin & p->validBitsMask );
			frameEnd = Q_MAX( frameEnd, end & p->validBitsMask );
		}
		arrpush( p->results, timing );
		if( scope->depth == 0 )
			depth0Total += timing.ms;
	}
	p->totalMs = (float)depth0Total;
	// Scopes can sit in command buffers submitted ahead of the primary (shadows, portals), so the frame's
	// extent is taken over all of them; otherwise their work would be reported as an idle gap.
	if( frameEnd >= frameBegin ) {
		p->frameMs = (float)( (double)( frameEnd - frameBegin ) * p->ticksToMs );
		RIGpuProfilerTrackFrameGap( p, frameBegin, frameEnd, newest->timelineValue );
	}
	p->resultsTimeline = newest->timelineValue;
}
