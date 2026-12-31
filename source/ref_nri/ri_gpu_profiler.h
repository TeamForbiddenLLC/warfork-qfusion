#ifndef RI_GPU_PROFILER_H
#define RI_GPU_PROFILER_H

#include "ri_types.h"

// Timestamp-query GPU profiler ported from rhi-zig gpu_profiler.zig. Each frame-in-flight slot owns a
// timestamp query pool; named scopes (nestable, with depth) write a pair of timestamps. Readback is
// timeline-gated and non-blocking: a slot is only resolved once its submit's timeline value has been
// reached, so the frame loop never stalls on the GPU. Results lag by the frames-in-flight depth.
//
// Metal can only take timestamps where an encoder begins and ends. There a scope covers the encoders begun
// while it was open, so one opened in the middle of a render pass reports the whole pass.

#define RI_GPU_PROFILER_MAX_QUERIES 256   // timestamps per slot (128 scope pairs)
#define RI_GPU_PROFILER_MAX_SLOTS 4       // >= NUMBER_FRAMES_FLIGHT; runtime count passed to Init
#define RI_GPU_PROFILER_INVALID_QUERY 0xffffffffu
#define RI_GPU_PROFILER_NAME_LEN 32

struct RIGpuPassTiming_s {
	char name[RI_GPU_PROFILER_NAME_LEN];
	float ms;
	uint32_t depth;
};

struct RIGpuProfilerScope_s {
	char name[RI_GPU_PROFILER_NAME_LEN]; // copied: callers may pass transient strings
	uint32_t depth;
	uint32_t beginIdx; // RI_GPU_PROFILER_INVALID_QUERY when the per-frame query budget was exhausted
	uint32_t endIdx;   // assigned when the scope closes; INVALID for a scope never closed (or out of budget)
};

struct RIGpuProfilerSlot_s {
	uint64_t timelineValue;                // frame timeline value this slot's submit will signal
	bool resolved;                         // results already read back (or the frame was never submitted)
	uint32_t queryCount;                   // timestamps written this frame; every index below it was written. On Metal: encoders sampled
	struct RIGpuProfilerScope_s *scopes;   // stb_ds array
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkQueryPool pool;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct mtlc_counter_sample_buffer samples; // a begin/end pair per encoder
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			struct RID3D12QueryPool_s *pool;
		} d3d12;
#endif
	};
};

struct RIGpuProfiler_s {
	struct RIGpuProfilerSlot_s slots[RI_GPU_PROFILER_MAX_SLOTS];
	uint32_t numSlots;
	uint32_t *openStack;                   // stb_ds array of open scope indices
	uint32_t activeSlot;
	uint32_t openLabels;                   // debug-utils labels opened by BeginScope and not yet closed
	bool enabled;                          // supported and initialized
	bool frameOpen;                        // between BeginFrame and EndFrame; scopes outside it are ignored
	double ticksToMs;
	uint64_t validBitsMask;
	uint64_t resultsTimeline;              // timeline value of the slot the current results came from
	struct RIGpuPassTiming_s *results;     // stb_ds array; kept until a newer slot resolves
	float totalMs;                         // sum of depth-0 scopes from the last resolved slot
	float frameMs;                         // earliest begin to latest end over every scope of that slot
	float gapMs;                           // GPU idle time between the previous frame's end and that frame's begin
	uint64_t prevFrameTimeline;
	uint64_t prevFrameEndTick;
#if ( DEVICE_IMPL_MTL )
	// first CPU/GPU clock pair, against which ticksToMs is refined as the session runs
	uint64_t mtlAnchorCpuNs, mtlAnchorGpu;
#endif
};

// The profiler must be zero-initialized or previously initialized: Init frees an earlier instance.
void InitRIGpuProfiler( struct RIDevice_s *dev, uint32_t numSlots, struct RIGpuProfiler_s *profiler );
void FreeRIGpuProfiler( struct RIDevice_s *dev, struct RIGpuProfiler_s *profiler );

// Opens a frame. The slot's queries are reset from the CPU, so scopes may be recorded into any command
// buffer of the frame, including ones submitted ahead of the primary; the GPU must be finished with the
// slot's previous frame. slot is the current frame-in-flight index; timelineValue is what this frame's
// submit will signal.
void RIGpuProfilerBeginFrame( struct RIDevice_s *dev, struct RIGpuProfiler_s *p, uint32_t slot, uint64_t timelineValue );
// Closes the frame before it is submitted. Every scope must have been ended.
void RIGpuProfilerEndFrame( struct RIGpuProfiler_s *p );
// Call when a frame started with BeginFrame will not be submitted, so its slot is never waited on.
void RIGpuProfilerAbandonFrame( struct RIGpuProfiler_s *p );
void RIGpuProfilerBeginScope( struct RIDevice_s *dev, struct RIGpuProfiler_s *p, struct RICmd_s *cmd, const char *name );
void RIGpuProfilerEndScope( struct RIDevice_s *dev, struct RIGpuProfiler_s *p, struct RICmd_s *cmd );
// Read back every slot the GPU has finished and keep the newest. Non-blocking; call once per frame with
// the last completed timeline value. results/totalMs are left untouched when nothing new is ready.
void RIGpuProfilerResolve( struct RIDevice_s *dev, struct RIGpuProfiler_s *p, uint64_t completedTimeline );
// Folds one resolved frame's extent into gapMs. Only frames close together on the timeline are compared:
// across a hole the "gap" would absorb whole frames. Called by Resolve; exposed for tests.
static inline void RIGpuProfilerTrackFrameGap( struct RIGpuProfiler_s *p, uint64_t beginTick, uint64_t endTick, uint64_t timelineValue )
{
	if( p->prevFrameTimeline != 0 && timelineValue > p->prevFrameTimeline && timelineValue - p->prevFrameTimeline <= RI_GPU_PROFILER_MAX_SLOTS &&
		beginTick >= p->prevFrameEndTick )
		p->gapMs = (float)( (double)( beginTick - p->prevFrameEndTick ) * p->ticksToMs );
	p->prevFrameTimeline = timelineValue;
	p->prevFrameEndTick = endTick;
}

#endif
