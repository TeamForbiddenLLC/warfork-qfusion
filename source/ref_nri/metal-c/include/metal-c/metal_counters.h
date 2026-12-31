// SPDX-License-Identifier: GPL-2.0-or-later
//
// GPU timestamp counters (MTLCounterSampleBuffer) and the sampled encoder
// creators that write them. Hand written, unlike metal_ext.h.
//
// Apple GPUs sample counters only at stage boundaries (MTLCounterSamplingPoint
// AtStageBoundary): when an encoder starts and ends, so timing is per encoder.

#ifndef MTLC_METAL_COUNTERS_H
#define MTLC_METAL_COUNTERS_H

#include "metal-c/metal.h"
#include "metal-c/metal_ext.h"
#include "metal-c/types.h"

#include <stdint.h>

MTLC_HANDLE(mtlc_counter_sample_buffer);

// MTLCounterDontSample: leave that sample slot unwritten.
#define MTLC_COUNTER_DONT_SAMPLE ((mtlc_uinteger)-1)
// MTLCounterErrorValue: a sample the GPU could not take.
#define MTLC_COUNTER_ERROR_VALUE ((uint64_t)-1)

// True when the device has the common "timestamp" counter set and can sample
// it at stage boundaries.
MTLC_EXTERN_C bool mtlc_device_supports_stage_boundary_timestamps(struct mtlc_device self);

// Owned by the caller. A shared-storage buffer of sample_count timestamp
// samples; nil when unsupported or creation failed.
MTLC_EXTERN_C struct mtlc_counter_sample_buffer mtlc_device_new_timestamp_sample_buffer(
    struct mtlc_device self, mtlc_uinteger sample_count, const char *label);

// Copies the resolved timestamps of samples [first, first + count) into out.
// Returns how many were copied (0 on failure).
MTLC_EXTERN_C mtlc_uinteger mtlc_counter_sample_buffer_resolve(
    struct mtlc_counter_sample_buffer self, mtlc_uinteger first, mtlc_uinteger count,
    uint64_t *out);

// Render pass: start index at the start of the vertex stage, end index at the
// end of the fragment stage.
MTLC_EXTERN_C void mtlc_render_pass_descriptor_set_timestamp_samples(
    struct mtlc_render_pass_descriptor self, struct mtlc_counter_sample_buffer buffer,
    mtlc_uinteger start_index, mtlc_uinteger end_index);

// Autoreleased, like the plain creators: encoders that write a timestamp into
// buffer at their start and end.
MTLC_EXTERN_C struct mtlc_compute_command_encoder mtlc_command_buffer_compute_command_encoder_sampled(
    struct mtlc_command_buffer self, struct mtlc_counter_sample_buffer buffer,
    mtlc_uinteger start_index, mtlc_uinteger end_index);
MTLC_EXTERN_C struct mtlc_blit_command_encoder mtlc_command_buffer_blit_command_encoder_sampled(
    struct mtlc_command_buffer self, struct mtlc_counter_sample_buffer buffer,
    mtlc_uinteger start_index, mtlc_uinteger end_index);
MTLC_EXTERN_C struct mtlc_acceleration_structure_command_encoder
mtlc_command_buffer_acceleration_structure_command_encoder_sampled(
    struct mtlc_command_buffer self, struct mtlc_counter_sample_buffer buffer,
    mtlc_uinteger start_index, mtlc_uinteger end_index);

#endif // MTLC_METAL_COUNTERS_H
