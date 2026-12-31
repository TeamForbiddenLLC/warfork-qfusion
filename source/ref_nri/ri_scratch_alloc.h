#ifndef RI_SCRATCH_ALLOC_H
#define RI_SCRATCH_ALLOC_H
#include "../../gameshared/q_arch.h"
#include "ri_types.h"

#define RI_UNIFORM_SCRATCH_ALLLOC_SIZE (256 * 128)
#define RI_UNIFORM_SCRATCH_REQ_ALIGNMENT (256) 

struct RIBlockMem_s {
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			//VkBufferView blockView;
		  VkBuffer buffer;
		  struct VmaAllocation_T * allocator;
		  bool isCoherent;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct mtlc_buffer buffer; // Shared-storage scratch buffer; its contents pointer is pMappedAddress
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			struct RIBuffer_s buffer;
		} d3d12;
#endif
	};
	uint8_t* pMappedAddress;
};

struct RIScratchAlloc_s;
// Returns a mapped block of at least `size` bytes, or an empty block (pMappedAddress == NULL) on failure.
typedef struct RIBlockMem_s ( *RIAllocBlock_Func)(struct RIDevice_s* device, struct RIScratchAlloc_s* scratch, size_t size);

struct RIScratchAlloc_s {
	struct RIBlockMem_s *recycle;
	struct RIBlockMem_s *pool;
	struct RIBlockMem_s *oversized; // one-off blocks for requests larger than blockSize, freed on reset

	size_t alignmentReq;
	size_t blockSize;
	RIAllocBlock_Func alloc;

	// the current buffer
	struct RIBlockMem_s current;
	size_t blockOffset;
};

struct RIScratchAllocDesc_s{
	size_t blockSize;
	size_t alignmentReq;
	RIAllocBlock_Func alloc;
};

struct RIBufferScratchAllocReq_s {
	struct RIBlockMem_s block;
	void* pMappedAddress;
	size_t bufferOffset;
	size_t bufferSize;
};

size_t RINumberOfUsedBlock(struct RIDevice_s *device,struct RIScratchAlloc_s* pool);
struct RIBlockMem_s* RIGetUsedBlock(struct RIDevice_s *device,struct RIScratchAlloc_s* pool,size_t index);

struct RIBlockMem_s RIUniformScratchAllocHandler(struct RIDevice_s* device, struct RIScratchAlloc_s* scratch, size_t size);

void InitRIScratchAlloc( struct RIDevice_s *device, struct RIScratchAlloc_s *pool, const struct RIScratchAllocDesc_s *desc );
void FreeRIScratchAlloc( struct RIDevice_s *device, struct RIScratchAlloc_s *pool ); 
void RIResetScratchAlloc( struct RIDevice_s *device, struct RIScratchAlloc_s  *pool );

// On allocation failure the returned request has pMappedAddress == NULL; the caller must not write to it.
struct RIBufferScratchAllocReq_s RIAllocBufferFromScratchAlloc( struct RIDevice_s *device, struct RIScratchAlloc_s  *pool, size_t reqSize );
void RIFinishScrachReq( struct RIDevice_s *device, struct RIBufferScratchAllocReq_s *req );

#endif

