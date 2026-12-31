#include "r_descriptor_pool.h"
#include "ri_d3d12.h"
#include "stb_ds.h"

struct descriptor_set_slot_s *AllocDescriptorsetSlot( struct DescriptorSetAllocator *alloc )
{
	if( alloc->blocks == NULL || alloc->blockIndex == RESERVE_BLOCK_SIZE ) {
		struct descriptor_set_slot_s *block = calloc( RESERVE_BLOCK_SIZE, sizeof( struct descriptor_set_slot_s ) );
		alloc->blockIndex = 0;
		arrpush( alloc->blocks, block );
		return block + ( alloc->blockIndex++ );
	}
	return alloc->blocks[arrlen( alloc->blocks ) - 1] + ( alloc->blockIndex++ );
}

void AttachDescriptorSlot( struct DescriptorSetAllocator *alloc, struct descriptor_set_slot_s *slot )
{
	assert( slot );
	// append to LRU queue (MRU end)
	{
		slot->quNext = NULL;
		slot->quPrev = alloc->queueEnd;
		if( alloc->queueEnd ) {
			alloc->queueEnd->quNext = slot;
		}
		alloc->queueEnd = slot;
		if( !alloc->queueBegin ) {
			alloc->queueBegin = slot;
		}
	}
	// insert at head of hash bucket
	{
		const size_t hashIndex = slot->hash % ALLOC_HASH_RESERVE;
		slot->hPrev = NULL;
		slot->hNext = NULL;
		if( alloc->hashSlots[hashIndex] ) {
			alloc->hashSlots[hashIndex]->hPrev = slot;
			slot->hNext = alloc->hashSlots[hashIndex];
		}
		alloc->hashSlots[hashIndex] = slot;
	}
}

void DetachDescriptorSlot( struct DescriptorSetAllocator *alloc, struct descriptor_set_slot_s *slot )
{
	assert( slot );
	// remove from LRU queue. Begin and end are fixed up independently: a slot that is the only entry
	// is both, and handling it as just the head used to leave queueEnd pointing at the detached slot.
	{
		if( slot->quPrev ) {
			slot->quPrev->quNext = slot->quNext;
		} else {
			assert( alloc->queueBegin == slot );
			alloc->queueBegin = slot->quNext;
		}
		if( slot->quNext ) {
			slot->quNext->quPrev = slot->quPrev;
		} else {
			assert( alloc->queueEnd == slot );
			alloc->queueEnd = slot->quPrev;
		}
		slot->quPrev = NULL;
		slot->quNext = NULL;
	}
	// remove from hash table
	{
		const size_t hashIndex = slot->hash % ALLOC_HASH_RESERVE;
		if( alloc->hashSlots[hashIndex] == slot ) {
			alloc->hashSlots[hashIndex] = slot->hNext;
			if( slot->hNext ) {
				slot->hNext->hPrev = NULL;
			}
		} else {
			if( slot->hPrev ) {
				slot->hPrev->hNext = slot->hNext;
			}
			if( slot->hNext ) {
				slot->hNext->hPrev = slot->hPrev;
			}
		}
	}
}

struct descriptor_set_result_s ResolveDescriptorSet( struct RIDevice_s *device, struct DescriptorSetAllocator *alloc, uint64_t frameCount, hash_t hash )
{
	struct descriptor_set_result_s result = { 0 };
	const size_t hashIndex = hash % ALLOC_HASH_RESERVE;
	for( struct descriptor_set_slot_s *c = alloc->hashSlots[hashIndex]; c; c = c->hNext ) {
		if( c->hash == hash ) {
			// move to MRU end of the queue if not already there
			if( alloc->queueEnd != c ) {
				if( alloc->queueBegin == c ) {
					alloc->queueBegin = c->quNext;
					if( c->quNext ) {
						c->quNext->quPrev = NULL;
					}
				} else {
					if( c->quPrev ) {
						c->quPrev->quNext = c->quNext;
					}
					if( c->quNext ) {
						c->quNext->quPrev = c->quPrev;
					}
				}
				c->quNext = NULL;
				c->quPrev = alloc->queueEnd;
				if( alloc->queueEnd ) {
					alloc->queueEnd->quNext = c;
				}
				alloc->queueEnd = c;
			}
			c->frameCount = frameCount;
			result.set = c;
			result.found = true;
			assert( result.set );
			return result;
		}
	}

	if( alloc->queueBegin && frameCount > alloc->queueBegin->frameCount + alloc->framesInFlight ) {
		struct descriptor_set_slot_s *slot = alloc->queueBegin;
		DetachDescriptorSlot( alloc, slot );
		slot->frameCount = frameCount;
		slot->hash = hash;
		AttachDescriptorSlot( alloc, slot );
		result.set = slot;
		result.found = false;
		assert( result.set );
		return result;
	}

	if( arrlen( alloc->reservedSlots ) == 0 ) {
		alloc->descriptorAllocator( device, alloc );
		assert( arrlen( alloc->reservedSlots ) > 0 ); // we didn't reserve any slots ...
	}
	struct descriptor_set_slot_s *slot = arrpop( alloc->reservedSlots );
	slot->hash = hash;
	slot->frameCount = frameCount;
	AttachDescriptorSlot( alloc, slot );
	result.set = slot;
	result.found = false;
	assert( result.set );
	return result;
}

void FreeDescriptorSetAlloc( struct RIDevice_s *device, struct DescriptorSetAllocator *alloc )
{
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// Per-slot residency lists are owned by the slot, so they have to go before the blocks holding the
		// slots do. Walk the blocks rather than the LRU: reserved (never-attached) slots are in neither list.
		for( size_t i = 0; i < arrlen( alloc->blocks ); i++ ) {
			for( size_t j = 0; j < RESERVE_BLOCK_SIZE; j++ )
				arrfree( alloc->blocks[i][j].mtl.residentResources );
		}
	}
#endif
	// Backend-neutral bookkeeping. This used to sit inside the Vulkan guard, which leaked every block and
	// every stb array on any other backend.
	for( size_t i = 0; i < arrlen( alloc->blocks ); i++ ) {
		// Individual descriptor sets do not need to be freed separately;
		// vkDestroyDescriptorPool implicitly reclaims all sets allocated from the pool.
		free( alloc->blocks[i] );
	}
	arrfree( alloc->blocks );
	arrfree( alloc->reservedSlots );
	for( size_t i = 0; i < arrlen( alloc->pools ); i++ ) {
#if ( DEVICE_IMPL_VULKAN )
		if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
			vkDestroyDescriptorPool( device->vk.device, alloc->pools[i].vk.handle, NULL );
		}
#endif
#if ( DEVICE_IMPL_MTL )
		if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
			mtlc_buffer_release( alloc->pools[i].mtl.buffer );
		}
#endif
#if ( DEVICE_IMPL_D3D12 )
		if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
			RI_D3D12_FreeDescriptors( device, alloc->pools[i].d3d12.allocation );
		}
#endif
	}
	arrfree( alloc->pools );

	// Everything the LRU / hash point into was just freed; keep the configuration but drop the stale
	// pointers so a reused allocator starts clean.
	const RIAllocDescriptor_Func descriptorAllocator = alloc->descriptorAllocator;
	const uint8_t framesInFlight = alloc->framesInFlight;
	memset( alloc, 0, sizeof( *alloc ) );
	alloc->descriptorAllocator = descriptorAllocator;
	alloc->framesInFlight = framesInFlight;
}
