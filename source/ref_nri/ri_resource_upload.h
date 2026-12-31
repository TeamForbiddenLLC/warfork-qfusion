
#ifndef RI_RESOURCE_UPLOAD_H
#define RI_RESOURCE_UPLOAD_H

#define RI_RESOURCE_MAX_SETS 2
#define RI_RESOURCE_STAGE_BUFFER_SIZE ( 8 * MB_TO_BYTE )

#include "qtypes.h"
#include "ri_types.h"

/* -----------------------------------------------------------------------
 * Mapped memory range – the slice of staging memory a transaction gets
 * ----------------------------------------------------------------------- */
struct RIMappedMemoryRange {
	size_t offset; /* byte offset from the start of the backing buffer  */
	size_t size;
	void *data; /* CPU-accessible pointer to the mapped slice         */
#if ( DEVICE_IMPL_VULKAN )
	VkBuffer buffer;			   /* which VkBuffer backs this range                   */
	struct VmaAllocation_T *alloc; /* VMA allocation (NULL for stage buf)  */
#endif
#if ( DEVICE_IMPL_MTL )
	struct mtlc_buffer mtlBuffer;
#endif
#if ( DEVICE_IMPL_D3D12 )
	struct RID3D12Buffer_s *d3d12Buffer;
#endif
};

/* -----------------------------------------------------------------------
 * Transfer command group  (mirrors TransferCommandGroup in resource_loader.zig)
 * One group = one queue + per-set cmd pool/buffer/staging/fence/semaphore
 * ----------------------------------------------------------------------- */
struct RITransferCommandGroup_s {
	struct RIQueue_s *queue;

	bool is_recording;
	size_t active_set;

	struct RIPool_s cmd_pool[RI_RESOURCE_MAX_SETS];
	struct RICmd_s cmd[RI_RESOURCE_MAX_SETS];

	/* per-set staging buffer (host-visible, persistently mapped) */
	size_t staging_buffer_offset; /* running tail within the active set's staging buf */
	struct RIBuffer_s staging_buffer[RI_RESOURCE_MAX_SETS];

	/* temporary overflow buffers – per-set, freed when the set is reused */
	struct RIBuffer_s *temporary_buffers[RI_RESOURCE_MAX_SETS]; /* stb_ds arrays */

	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			/* per-set binary fence (starts signalled) + binary semaphore */
			VkFence fences[RI_RESOURCE_MAX_SETS];
			VkSemaphore semaphores[RI_RESOURCE_MAX_SETS];
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct RITimeline_s timeline; // private to the group: sets are recycled on it
			uint64_t signalValues[RI_RESOURCE_MAX_SETS];
			struct mtlc_blit_command_encoder blit; // open while recording
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			struct RITimeline_s timeline; // private to the group: sets are recycled on it
			uint64_t signalValues[RI_RESOURCE_MAX_SETS];
		} d3d12;
#endif
	};
};

/* -----------------------------------------------------------------------
 * Resource uploader  (two groups: upload on graphics, copy on transfer)
 * ----------------------------------------------------------------------- */
struct RIResourceUploader_s {
	struct RITransferCommandGroup_s upload_resource; /* graphics queue            */
	struct RITransferCommandGroup_s copy_resource;	 /* transfer/copy queue       */

	bool is_running;
};

/* -----------------------------------------------------------------------
 * Buffer transaction
 * ----------------------------------------------------------------------- */
struct RIResourceBufferTransaction_s {
	struct RIBuffer_s target;
	size_t size;
	size_t offset; /* destination offset inside 'target'          */

	// What the buffer is used for around the copy: RIResourceState_e bits, narrowed by RIBarrierStages_e bits
	// (0 => derive from the state). currentState COPY_DST means it is already there, so no barrier is
	// recorded before the copy; postState UNDEFINED or COPY_DST leaves it in COPY_DST afterwards.
	uint32_t currentState, currentStages;
	uint32_t postState, postStages;

	/* filled by RI_ResourceBeginCopyBuffer */
	struct RIMappedMemoryRange mapped;
};

/* -----------------------------------------------------------------------
 * Texture transaction
 * ----------------------------------------------------------------------- */
struct RIResourceTextureTransaction_s {
	struct RITexture_s target;

	// What the subresource is used for around the copy: RIResourceState_e bits, narrowed by RIBarrierStages_e bits
	// (0 => derive from the state). currentState COPY_DST means it is already there, so no barrier is
	// recorded before the copy; postState UNDEFINED or COPY_DST leaves it in COPY_DST afterwards. A currentState
	// of UNDEFINED discards the whole subresource, which is wrong for a partial update of a live texture.
	uint32_t currentState, currentStages;
	uint32_t postState, postStages;

	/* https://github.com/microsoft/DirectXTex/wiki/Image */
	uint32_t format; /* RI_Format_e */
	uint32_t sliceNum;
	uint32_t rowPitch;

	uint16_t x;
	uint16_t y;
	uint16_t z;
	uint32_t width;
	uint32_t height;
	uint32_t depth;

	uint32_t arrayOffset;
	uint32_t mipOffset;

	/* filled by RI_ResourceBeginCopyTexture */
	uint32_t alignRowPitch;
	uint32_t alignSlicePitch;
	struct RIMappedMemoryRange mapped;
};

/* -----------------------------------------------------------------------
 * API
 * ----------------------------------------------------------------------- */
void RI_InitResourceUploader( struct RIDevice_s *device, struct RIResourceUploader_s *res );
void RI_FreeResourceUploader( struct RIDevice_s *device, struct RIResourceUploader_s *res );

void RI_ResourceBeginCopyBuffer( struct RIDevice_s *device, struct RIResourceUploader_s *res, struct RIResourceBufferTransaction_s *trans );
void RI_ResourceEndCopyBuffer( struct RIDevice_s *device, struct RIResourceUploader_s *res, struct RIResourceBufferTransaction_s *trans );

void RI_ResourceBeginCopyTexture( struct RIDevice_s *device, struct RIResourceUploader_s *res, struct RIResourceTextureTransaction_s *trans );
void RI_ResourceEndCopyTexture( struct RIDevice_s *device, struct RIResourceUploader_s *res, struct RIResourceTextureTransaction_s *trans );

/* -----------------------------------------------------------------------
 * Mip generation
 * ----------------------------------------------------------------------- */
struct RIGenerateMipsDesc_s {
	struct RITexture_s target;
	uint32_t width, height; // of mip 0
	uint32_t mipNum;
	uint32_t arrayOffset;
	uint32_t layerNum; // 0 => 1
	// State of mip 0, and the state the whole chain is left in; see RIResourceTextureTransaction_s.
	uint32_t currentState, currentStages;
	uint32_t postState, postStages;
};

// Whether the device can build this format's mips by filtered blits. Compressed formats never can.
bool RI_FormatSupportsMipGeneration( struct RIDevice_s *device, uint32_t format );
// Fills mips 1..mipNum-1 from mip 0, which must already have been uploaded. The previous contents of those
// mips are discarded. This is a plain box filter over the stored values: data that isn't linear in them
// (sRGB colour kept in a UNORM format, unnormalized normals) darkens or shortens the same way it does with
// the CPU filter.
void RI_ResourceGenerateMips( struct RIDevice_s *device, struct RIResourceUploader_s *res, const struct RIGenerateMipsDesc_s *desc );

#if ( DEVICE_IMPL_VULKAN )
struct RIResourceUploaderVKResult_s {
	bool signaled;

	union {
		struct {
			VkFence fence;
			VkSemaphore semaphore;
		} vk;
	};
};

struct RIResourceUploaderVKResult_s RI_VKFlushResourceUpdate( struct RIDevice_s *device, struct RIResourceUploader_s *res, size_t num_semaphores, VkSemaphoreSubmitInfo *wait_semaphore_info );
#endif
#if ( DEVICE_IMPL_MTL )
// Commits the recorded uploads. Anything on the graphics queue that reads them has to be committed after.
void RI_MTLFlushResourceUpdate( struct RIDevice_s *device, struct RIResourceUploader_s *res );
#endif
#if ( DEVICE_IMPL_D3D12 )
// Submits the recorded uploads. Anything on the graphics queue that reads them has to be submitted after.
void RI_D3D12FlushResourceUpdate( struct RIDevice_s *device, struct RIResourceUploader_s *res );
#endif

#endif
