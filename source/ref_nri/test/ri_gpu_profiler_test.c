#include "../../qcommon/qcommon.h"
#include "../ri_gpu_profiler.h"
#include "utest.h"

static struct RIGpuProfiler_s MakeProfiler( void )
{
	struct RIGpuProfiler_s p = { 0 };
	p.ticksToMs = 0.001; // 1000 ticks per millisecond
	return p;
}

UTEST( ri_gpu_profiler, first_frame_has_no_gap )
{
	struct RIGpuProfiler_s p = MakeProfiler();
	RIGpuProfilerTrackFrameGap( &p, 5000, 6000, 1 );
	EXPECT_EQ( 0.0f, p.gapMs );
}

UTEST( ri_gpu_profiler, consecutive_frames_report_the_idle_time )
{
	struct RIGpuProfiler_s p = MakeProfiler();
	RIGpuProfilerTrackFrameGap( &p, 1000, 2000, 1 );
	RIGpuProfilerTrackFrameGap( &p, 5000, 6000, 2 );
	EXPECT_NEAR( 3.0f, p.gapMs, 0.0001f );
}

UTEST( ri_gpu_profiler, distant_frames_keep_the_last_gap )
{
	struct RIGpuProfiler_s p = MakeProfiler();
	RIGpuProfilerTrackFrameGap( &p, 1000, 2000, 1 );
	RIGpuProfilerTrackFrameGap( &p, 5000, 6000, 2 );
	RIGpuProfilerTrackFrameGap( &p, 900000, 901000, 3 + RI_GPU_PROFILER_MAX_SLOTS );
	EXPECT_NEAR( 3.0f, p.gapMs, 0.0001f );
}

UTEST( ri_gpu_profiler, overlapping_or_repeated_frames_are_ignored )
{
	struct RIGpuProfiler_s p = MakeProfiler();
	RIGpuProfilerTrackFrameGap( &p, 1000, 5000, 1 );
	RIGpuProfilerTrackFrameGap( &p, 4000, 6000, 2 ); // starts before the previous frame ended
	EXPECT_EQ( 0.0f, p.gapMs );
	RIGpuProfilerTrackFrameGap( &p, 9000, 9500, 2 ); // same frame reported twice
	EXPECT_EQ( 0.0f, p.gapMs );
}

UTEST_MAIN();
