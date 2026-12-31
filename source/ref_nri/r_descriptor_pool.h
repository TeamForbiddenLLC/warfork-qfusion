
#ifndef R_DESCRIPTOR_POOL_H
#define R_DESCRIPTOR_POOL_H

#include "../../gameshared/q_arch.h"
#include "r_frame_cmd_buffer.h"
#include "r_image.h"

#include "qhash.h"
#include "ri_types.h"

#define RESERVE_BLOCK_SIZE 1024
#define ALLOC_HASH_RESERVE 1024
#define DESCRIPTOR_MAX_SIZE 64
#define DESCRIPTOR_RESERVED_SIZE 64

struct descriptor_set_slot_s {
	hash_t hash;
	uint64_t frameCount;
	// queue
	struct descriptor_set_slot_s *quNext;
	struct descriptor_set_slot_s *quPrev;

	// hash
	struct descriptor_set_slot_s *hNext;
	struct descriptor_set_slot_s *hPrev;
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkDescriptorPool pool;
			VkDescriptorSet handle;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			// One slot is one encoded argument buffer: a byte range inside a pool buffer, holding this
			// set's resource table for every stage that uses it (the stage sub-ranges are described by
			// glsl_program_descriptor_s.mtl, since the layout is per-program, not per-slot).
			struct mtlc_buffer buffer;
			uint32_t offset;
			// Resources reached *through* an argument buffer are invisible to Metal's automatic residency
			// tracking and must be declared with useResource: on every encoder that draws with them. The
			// list is fixed once the slot is encoded, so it is built there and replayed here; `residentEpoch`
			// is the encoder generation it was last declared to, so a repeat draw costs one compare.
			void **residentResources; // stb array of id<MTLResource>
			uint64_t residentEpoch;
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			uint32_t resourceOffset; // descriptors from the start of the shader visible heaps
			uint32_t samplerOffset;  // a deduplicated table that slots may share
			bool valid;
		} d3d12;
#endif
	};
};

struct descriptor_pool_alloc_slot_s {
		union {
#if ( DEVICE_IMPL_VULKAN )
			struct {
				VkDescriptorPool handle;
			} vk;
#endif
#if ( DEVICE_IMPL_MTL )
			struct {
				// Metal has no descriptor pool object; the "pool" is one buffer carved into
				// DESCRIPTOR_MAX_SIZE argument-buffer slots.
				struct mtlc_buffer buffer;
			} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
			struct {
				uint64_t allocation; // block of the shader visible heap, carved into DESCRIPTOR_MAX_SIZE tables
			} d3d12;
#endif
		};

};

struct DescriptorSetAllocator;
typedef void ( *RIAllocDescriptor_Func )( struct RIDevice_s *device, struct DescriptorSetAllocator *alloc );

struct DescriptorSetAllocator {
	RIAllocDescriptor_Func descriptorAllocator;
	uint8_t framesInFlight; // the number of frames in flight 

	struct descriptor_set_slot_s *hashSlots[ALLOC_HASH_RESERVE];
	struct descriptor_set_slot_s *queueBegin;
	struct descriptor_set_slot_s *queueEnd;

	struct descriptor_set_slot_s **reservedSlots; // stb arrays
	struct descriptor_pool_alloc_slot_s* pools; // stb arrays
	struct descriptor_set_slot_s **blocks;
	size_t blockIndex;
};

struct descriptor_set_result_s {
	bool found;
	struct descriptor_set_slot_s *set; // the associated slot
};

struct descriptor_set_result_s ResolveDescriptorSet( struct RIDevice_s *device,
													 struct DescriptorSetAllocator *alloc,
													 uint64_t frameCount,
													 hash_t hash );
void FreeDescriptorSetAlloc( struct RIDevice_s *device, struct DescriptorSetAllocator *alloc );

// utility
struct descriptor_set_slot_s *AllocDescriptorsetSlot( struct DescriptorSetAllocator *alloc );
void AttachDescriptorSlot( struct DescriptorSetAllocator *alloc, struct descriptor_set_slot_s *slot );
void DetachDescriptorSlot( struct DescriptorSetAllocator *alloc, struct descriptor_set_slot_s *slot );

#endif
