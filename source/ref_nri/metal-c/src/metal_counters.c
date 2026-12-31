// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hand written; see metal_counters.h.

#include "metal-c/metal_counters.h"

#include "internal.h"

#include <string.h>

__MTLC_HANDLE_IMPL(mtlc_counter_sample_buffer);

extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *pool);

typedef struct {
  mtlc_uinteger location;
  mtlc_uinteger length;
} __mtlc_ns_range;

enum { __MTLC_COUNTER_SAMPLING_POINT_AT_STAGE_BOUNDARY = 0 };
enum { __MTLC_STORAGE_MODE_SHARED = 0 };

// Autoreleased; nil when the device has no "timestamp" counter set.
static id __mtlc_timestamp_counter_set(id device) {
  id sets = __MTLC_MSG(id)(device, __MTLC_SEL("counterSets"));
  if (!sets)
    return nil;
  mtlc_uinteger n = __MTLC_MSG(mtlc_uinteger)(sets, __MTLC_SEL("count"));
  for (mtlc_uinteger i = 0; i < n; ++i) {
    id set = __MTLC_MSG(id, mtlc_uinteger)(sets, __MTLC_SEL("objectAtIndex:"), i);
    id name = __MTLC_MSG(id)(set, __MTLC_SEL("name"));
    const char *utf8 = name ? __MTLC_MSG(const char *)(name, __MTLC_SEL("UTF8String")) : NULL;
    if (utf8 && strcmp(utf8, "timestamp") == 0)
      return set;
  }
  return nil;
}

bool mtlc_device_supports_stage_boundary_timestamps(struct mtlc_device self) {
  if (!self.obj)
    return false;
  void *pool = objc_autoreleasePoolPush();
  bool ok = false;
  SEL sel = __MTLC_SEL("supportsCounterSampling:");
  if (__MTLC_MSG(__mtlc_bool, SEL)((id)self.obj, __MTLC_SEL("respondsToSelector:"), sel)) {
    __mtlc_bool r = __MTLC_MSG(__mtlc_bool, mtlc_uinteger)(
        (id)self.obj, sel, (mtlc_uinteger)__MTLC_COUNTER_SAMPLING_POINT_AT_STAGE_BOUNDARY);
    ok = __MTLC_FROM_BOOL(r) && __mtlc_timestamp_counter_set((id)self.obj) != nil;
  }
  objc_autoreleasePoolPop(pool);
  return ok;
}

struct mtlc_counter_sample_buffer mtlc_device_new_timestamp_sample_buffer(
    struct mtlc_device self, mtlc_uinteger sample_count, const char *label) {
  struct mtlc_counter_sample_buffer result = mtlc_counter_sample_buffer_from_id(NULL);
  if (!self.obj || sample_count == 0)
    return result;
  void *pool = objc_autoreleasePoolPush();
  id set = __mtlc_timestamp_counter_set((id)self.obj);
  if (set) {
    id desc = __mtlc_class_msg("MTLCounterSampleBufferDescriptor", "new");
    __MTLC_MSG(void, id)(desc, __MTLC_SEL("setCounterSet:"), set);
    __MTLC_MSG(void, mtlc_uinteger)(desc, __MTLC_SEL("setSampleCount:"), sample_count);
    __MTLC_MSG(void, mtlc_uinteger)(desc, __MTLC_SEL("setStorageMode:"),
                                    (mtlc_uinteger)__MTLC_STORAGE_MODE_SHARED);
    if (label) {
      struct ns_string s = ns_string_from_utf8(label);
      __MTLC_MSG(void, id)(desc, __MTLC_SEL("setLabel:"), (id)s.obj);
    }
    id err = nil;
    id buf = __MTLC_MSG(id, id, id *)((id)self.obj,
                                      __MTLC_SEL("newCounterSampleBufferWithDescriptor:error:"),
                                      desc, &err);
    __MTLC_MSG(void)(desc, __MTLC_SEL("release"));
    result = mtlc_counter_sample_buffer_from_id((void *)buf);
  }
  objc_autoreleasePoolPop(pool);
  return result;
}

mtlc_uinteger mtlc_counter_sample_buffer_resolve(struct mtlc_counter_sample_buffer self,
                                                 mtlc_uinteger first, mtlc_uinteger count,
                                                 uint64_t *out) {
  if (!self.obj || count == 0 || !out)
    return 0;
  void *pool = objc_autoreleasePoolPush();
  __mtlc_ns_range range = {first, count};
  id data = __MTLC_MSG(id, __mtlc_ns_range)((id)self.obj, __MTLC_SEL("resolveCounterRange:"), range);
  mtlc_uinteger copied = 0;
  if (data) {
    mtlc_uinteger bytes = __MTLC_MSG(mtlc_uinteger)(data, __MTLC_SEL("length"));
    const void *src = __MTLC_MSG(const void *)(data, __MTLC_SEL("bytes"));
    copied = bytes / sizeof(uint64_t);
    if (copied > count)
      copied = count;
    if (src && copied)
      memcpy(out, src, copied * sizeof(uint64_t));
  }
  objc_autoreleasePoolPop(pool);
  return copied;
}

// sampleBufferAttachments[0] of a pass descriptor.
static id __mtlc_sample_attachment0(id pass_desc) {
  id arr = __MTLC_MSG(id)(pass_desc, __MTLC_SEL("sampleBufferAttachments"));
  return __MTLC_MSG(id, mtlc_uinteger)(arr, __MTLC_SEL("objectAtIndexedSubscript:"), (mtlc_uinteger)0);
}

void mtlc_render_pass_descriptor_set_timestamp_samples(struct mtlc_render_pass_descriptor self,
                                                       struct mtlc_counter_sample_buffer buffer,
                                                       mtlc_uinteger start_index,
                                                       mtlc_uinteger end_index) {
  id a = __mtlc_sample_attachment0((id)self.obj);
  __MTLC_MSG(void, id)(a, __MTLC_SEL("setSampleBuffer:"), (id)buffer.obj);
  __MTLC_MSG(void, mtlc_uinteger)(a, __MTLC_SEL("setStartOfVertexSampleIndex:"), start_index);
  __MTLC_MSG(void, mtlc_uinteger)(a, __MTLC_SEL("setEndOfVertexSampleIndex:"), MTLC_COUNTER_DONT_SAMPLE);
  __MTLC_MSG(void, mtlc_uinteger)(a, __MTLC_SEL("setStartOfFragmentSampleIndex:"), MTLC_COUNTER_DONT_SAMPLE);
  __MTLC_MSG(void, mtlc_uinteger)(a, __MTLC_SEL("setEndOfFragmentSampleIndex:"), end_index);
}

// Compute, blit and acceleration-structure pass attachments share the
// start/endOfEncoderSampleIndex shape.
static id __mtlc_sampled_pass(const char *cls, const char *factory, id buffer,
                              mtlc_uinteger start_index, mtlc_uinteger end_index) {
  id desc = __mtlc_class_msg(cls, factory);
  id a = __mtlc_sample_attachment0(desc);
  __MTLC_MSG(void, id)(a, __MTLC_SEL("setSampleBuffer:"), buffer);
  __MTLC_MSG(void, mtlc_uinteger)(a, __MTLC_SEL("setStartOfEncoderSampleIndex:"), start_index);
  __MTLC_MSG(void, mtlc_uinteger)(a, __MTLC_SEL("setEndOfEncoderSampleIndex:"), end_index);
  return desc;
}

struct mtlc_compute_command_encoder mtlc_command_buffer_compute_command_encoder_sampled(
    struct mtlc_command_buffer self, struct mtlc_counter_sample_buffer buffer,
    mtlc_uinteger start_index, mtlc_uinteger end_index) {
  id desc = __mtlc_sampled_pass("MTLComputePassDescriptor", "computePassDescriptor",
                                (id)buffer.obj, start_index, end_index);
  id enc = __MTLC_MSG(id, id)((id)self.obj, __MTLC_SEL("computeCommandEncoderWithDescriptor:"), desc);
  return mtlc_compute_command_encoder_from_id((void *)enc);
}

struct mtlc_blit_command_encoder mtlc_command_buffer_blit_command_encoder_sampled(
    struct mtlc_command_buffer self, struct mtlc_counter_sample_buffer buffer,
    mtlc_uinteger start_index, mtlc_uinteger end_index) {
  id desc = __mtlc_sampled_pass("MTLBlitPassDescriptor", "blitPassDescriptor",
                                (id)buffer.obj, start_index, end_index);
  id enc = __MTLC_MSG(id, id)((id)self.obj, __MTLC_SEL("blitCommandEncoderWithDescriptor:"), desc);
  return mtlc_blit_command_encoder_from_id((void *)enc);
}

struct mtlc_acceleration_structure_command_encoder
mtlc_command_buffer_acceleration_structure_command_encoder_sampled(
    struct mtlc_command_buffer self, struct mtlc_counter_sample_buffer buffer,
    mtlc_uinteger start_index, mtlc_uinteger end_index) {
  id desc = __mtlc_sampled_pass("MTLAccelerationStructurePassDescriptor",
                                "accelerationStructurePassDescriptor", (id)buffer.obj,
                                start_index, end_index);
  id enc = __MTLC_MSG(id, id)(
      (id)self.obj, __MTLC_SEL("accelerationStructureCommandEncoderWithDescriptor:"), desc);
  return mtlc_acceleration_structure_command_encoder_from_id((void *)enc);
}
