// SPDX-License-Identifier: GPL-2.0-or-later
//
// MTLResidencySet (macOS 15+). Hand written, like metal_counters.h. Classes
// and selectors are looked up at run time, so nothing here raises the
// deployment target.

#ifndef MTLC_METAL_RESIDENCY_H
#define MTLC_METAL_RESIDENCY_H

#include "metal-c/metal.h"
#include "metal-c/types.h"

MTLC_HANDLE(mtlc_residency_set);

// Owned by the caller; nil when the OS or device has no residency sets.
MTLC_EXTERN_C struct mtlc_residency_set mtlc_device_new_residency_set(struct mtlc_device self,
                                                                      mtlc_uinteger initial_capacity);
// allocation: an MTLBuffer, MTLTexture or MTLHeap. Takes effect at commit.
MTLC_EXTERN_C void mtlc_residency_set_add_allocation(struct mtlc_residency_set self, void *allocation);
MTLC_EXTERN_C void mtlc_residency_set_remove_allocation(struct mtlc_residency_set self, void *allocation);
MTLC_EXTERN_C void mtlc_residency_set_commit(struct mtlc_residency_set self);
// Every command buffer the queue runs from now on has the set resident.
MTLC_EXTERN_C void mtlc_command_queue_add_residency_set(struct mtlc_command_queue self,
                                                        struct mtlc_residency_set set);
MTLC_EXTERN_C void mtlc_command_queue_remove_residency_set(struct mtlc_command_queue self,
                                                           struct mtlc_residency_set set);

// The texture a view was created from; nil for a texture that is not a view.
MTLC_EXTERN_C struct mtlc_texture mtlc_texture_parent_texture(struct mtlc_texture self);

#endif // MTLC_METAL_RESIDENCY_H
