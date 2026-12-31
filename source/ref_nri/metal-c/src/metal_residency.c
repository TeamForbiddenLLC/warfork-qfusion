// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hand written; see metal_residency.h.

#include "metal-c/metal_residency.h"

#include "internal.h"

__MTLC_HANDLE_IMPL(mtlc_residency_set);

struct mtlc_residency_set mtlc_device_new_residency_set(struct mtlc_device self,
                                                        mtlc_uinteger initial_capacity) {
  struct mtlc_residency_set result = mtlc_residency_set_from_id(NULL);
  id cls = (id)objc_getClass("MTLResidencySetDescriptor");
  SEL create = __MTLC_SEL("newResidencySetWithDescriptor:error:");
  if (!self.obj || !cls ||
      !__MTLC_MSG(__mtlc_bool, SEL)((id)self.obj, __MTLC_SEL("respondsToSelector:"), create))
    return result;
  id desc = __MTLC_MSG(id)(__MTLC_MSG(id)(cls, __MTLC_SEL("alloc")), __MTLC_SEL("init"));
  __MTLC_MSG(void, mtlc_uinteger)(desc, __MTLC_SEL("setInitialCapacity:"), initial_capacity);
  id set = __MTLC_MSG(id, id, id *)((id)self.obj, create, desc, NULL);
  __MTLC_MSG(void)(desc, __MTLC_SEL("release"));
  return mtlc_residency_set_from_id((void *)set);
}

void mtlc_residency_set_add_allocation(struct mtlc_residency_set self, void *allocation) {
  __MTLC_MSG(void, id)((id)self.obj, __MTLC_SEL("addAllocation:"), (id)allocation);
}

void mtlc_residency_set_remove_allocation(struct mtlc_residency_set self, void *allocation) {
  __MTLC_MSG(void, id)((id)self.obj, __MTLC_SEL("removeAllocation:"), (id)allocation);
}

void mtlc_residency_set_commit(struct mtlc_residency_set self) {
  __MTLC_MSG(void)((id)self.obj, __MTLC_SEL("commit"));
}

void mtlc_command_queue_add_residency_set(struct mtlc_command_queue self,
                                          struct mtlc_residency_set set) {
  __MTLC_MSG(void, id)((id)self.obj, __MTLC_SEL("addResidencySet:"), (id)set.obj);
}

void mtlc_command_queue_remove_residency_set(struct mtlc_command_queue self,
                                             struct mtlc_residency_set set) {
  __MTLC_MSG(void, id)((id)self.obj, __MTLC_SEL("removeResidencySet:"), (id)set.obj);
}

struct mtlc_texture mtlc_texture_parent_texture(struct mtlc_texture self) {
  return mtlc_texture_from_id((void *)__MTLC_MSG(id)((id)self.obj, __MTLC_SEL("parentTexture")));
}
