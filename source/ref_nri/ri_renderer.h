#ifndef RI_RENDERER_H
#define RI_RENDERER_H

#include "ri_pipeline_desc.h"
#include "ri_types.h"

struct RIDeviceDesc_s {
	struct RIPhysicalAdapter_s *physicalAdapter;
	// Enables acceleration structures and ray queries if the device has them; RIDevice_s.accelStructures tells.
	bool enableAccelStructures;
};
// There is only ever one renderer per process and exactly one backend compiled in (ri_defines.h). The
// instance lives at file scope in ri_renderer.c and is reached only through these top-level functions.
int InitRIRenderer( const struct RIBackendInit_s *init );
void ShutdownRIRenderer( void );

int EnumerateRIAdapters( struct RIPhysicalAdapter_s *adapters, uint32_t *numAdapters );
int InitRIDevice( struct RIDeviceDesc_s *init, struct RIDevice_s *device );

// RIActiveBackendApi / RIIsTargetSelected are declared in ri_device.h next to RIDeviceAPI_e.
#if ( DEVICE_IMPL_VULKAN )
VkInstance RIGetVkInstance( void );
#endif

void WaitRIQueueIdle( struct RIDevice_s *device, struct RIQueue_s *queue );
// Video memory in use against what the OS currently allows this process. Returns false (and zeroes stats)
// when the backend can't report it.
bool RIQueryMemoryStats( struct RIDevice_s *dev, struct RIMemoryStats_s *stats );

int FreeRIDevice( struct RIDevice_s *dev );

// Deferred frees. `freeList` is an stb_ds array of RIFree_s (r_frame_set_s.freeList), drained once the frames
// that may still reference its entries have retired. RIDeferFree* moves the object into the list and clears
// the caller's handle; an uncreated object is a no-op, so a fresh slot can be passed unconditionally.
void FreeRIFree( struct RIDevice_s *dev, struct RIFree_s *mem );
void RIDrainFreeList( struct RIDevice_s *dev, struct RIFree_s **freeList );
void RIDeferFreeBuffer( struct RIFree_s **freeList, struct RIBuffer_s *buffer );
void RIDeferFreeSampler( struct RIFree_s **freeList, struct RISampler_s *sampler );
void RIDeferFreeTexture( struct RIFree_s **freeList, struct RITexture_s *tex, struct RITextureView_s *view ); // view may be NULL

// RITexture
// Monotonic counter bumped whenever a texture, view, or buffer is destroyed. Anything that caches a
// resolved backend handle past the call that produced it -- a Metal argument buffer holds raw MTLTexture
// references, and declaring a released one resident is a use-after-free -- folds this into its cache key
// so every entry built before a destruction misses.
uint64_t RIResourceEpoch( void );

void FreeRITexture( struct RIDevice_s *dev, struct RITexture_s *tex );
void FreeRITextureView( struct RIDevice_s *dev, struct RITextureView_s *view );

// Backend-neutral render-target creation (see RITextureDesc_s), the texture counterpart of InitRIBuffer.
// The view spans the whole texture in the texture's own format: a VkImageView carrying the texture's
// usage on Vulkan, and on Metal the texture handle itself (non-owning; FreeRITextureView only clears it).
int InitRITexture( struct RIDevice_s *dev, const struct RITextureDesc_s *desc, struct RITexture_s *tex );
int InitRITextureView( struct RIDevice_s *dev, const struct RITextureDesc_s *desc, const struct RITexture_s *tex, struct RITextureView_s *view );
int InitRITextureFaceView( struct RIDevice_s *dev, const struct RITextureDesc_s *desc, const struct RITexture_s *tex,
	struct RITextureView_s *view, uint32_t face );

// RIBuffer. Backend-neutral buffer creation used by the frontend (VBOs, uniform/scratch buffers) so it
// no longer creates VkBuffers directly. RIBufferMappedData returns the persistently-mapped CPU pointer
// for host-visible buffers (NULL for RI_MEMORY_DEVICE).
int InitRIBuffer( struct RIDevice_s *dev, const struct RIBufferDesc_s *desc, struct RIBuffer_s *buffer );
void FreeRIBuffer( struct RIDevice_s *dev, struct RIBuffer_s *buffer );
void *RIBufferMappedData( struct RIDevice_s *dev, struct RIBuffer_s *buffer );
// Publishes CPU writes to a mapped buffer. Call before the submit that reads them.
void RIBufferFlush( struct RIDevice_s *dev, struct RIBuffer_s *buffer, uint64_t offset, uint64_t size );

// RICmd
void FreeRICmd( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIPool_s *pool );
void BeginRICmd( struct RIDevice_s *dev, struct RICmd_s *cmd );
void EndRICmd( struct RIDevice_s *dev, struct RICmd_s *cmd );
void InitRICmd( struct RIDevice_s *dev, struct RIPool_s * pool, struct RICmd_s *cmd  );

// Record resource-state transitions. Every group is batched into a single backend barrier command; any
// group may be empty, and an entirely empty desc records nothing.
void RICmdBarrier( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIBarrierGroupDesc_s *desc );
// Single-barrier conveniences over RICmdBarrier.
void RICmdImageBarrier( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIImageBarrier_s *barrier );
void RICmdBufferBarrier( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIBufferBarrier_s *barrier );

void RICmdCopyTextureToBuffer( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RICopyTextureToBufferDesc_s *desc );

// Dynamic render pass. Backend-neutral replacement for the frontend's inline vkCmdBeginRendering/
// vkCmdEndRendering: VK uses dynamic rendering, Metal opens/closes a render command encoder on cmd.
void RICmdBeginRendering( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIRenderingDesc_s *desc );
void RICmdEndRendering( struct RIDevice_s *dev, struct RICmd_s *cmd );
// Orders a pass that loads attachments after the pass that last wrote them. Record between the two.
void RICmdAttachmentReuseBarrier( struct RIDevice_s *dev, struct RICmd_s *cmd );

void RICmdSetViewport( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIViewport_s *viewport );
void RICmdSetScissor( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIRect_s *scissor );
void RICmdBindVertexBuffer( struct RIDevice_s *dev, struct RICmd_s *cmd, uint32_t slot, const struct RIBuffer_s *buffer, uint64_t offset );
void RICmdBindIndexBuffer( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIBuffer_s *buffer, uint64_t offset, enum RIIndexType_e indexType );
void RICmdBindPipeline( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIPipeline_s *pipeline );
// Empty draws are allowed and do nothing.
void RICmdDraw( struct RIDevice_s *dev, struct RICmd_s *cmd, uint32_t vertexNum, uint32_t instanceNum, uint32_t baseVertex, uint32_t baseInstance );
void RICmdDrawIndexed( struct RIDevice_s *dev, struct RICmd_s *cmd, uint32_t indexNum, uint32_t instanceNum, uint32_t baseIndex, int32_t baseVertex, uint32_t baseInstance );

// Everything a pipeline is built from that isn't plain state.
struct RIGraphicsPipelineInit_s {
	const struct RIGraphicsPipelineDesc_s *desc;
	const char *name; // debug label, may be NULL
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkPipelineLayout layout;
			VkPipelineCache cache; // may be VK_NULL_HANDLE
			const void *vertexSpirv;
			size_t vertexSpirvSize;
			const void *fragmentSpirv;
			size_t fragmentSpirvSize;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct mtlc_function vertexFn;
			struct mtlc_function fragmentFn; // may be nil
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			struct ID3D12RootSignature *rootSignature;
			const void *vertexCode; // DXBC
			size_t vertexCodeSize;
			const void *fragmentCode; // may be NULL
			size_t fragmentCodeSize;
		} d3d12;
#endif
	};
};

int InitRIGraphicsPipeline( struct RIDevice_s *dev, const struct RIGraphicsPipelineInit_s *init, struct RIPipeline_s *pipeline );
bool IsRIPipelineValid( const struct RIPipeline_s *pipeline );
// Immediate; the GPU must be done with it. Use RIDeferFreePipeline otherwise.
void FreeRIPipeline( struct RIDevice_s *dev, struct RIPipeline_s *pipeline );
void RIDeferFreePipeline( struct RIFree_s **freeList, struct RIPipeline_s *pipeline );

void InitRIPool( struct RIDevice_s *dev, struct RIPool_s *pool, struct RIQueue_s *queue );
void ResetRIPool( struct RIDevice_s *dev, struct RIPool_s *pool );
void FreeRIPool( struct RIDevice_s *dev, struct RIPool_s *pool );

// RICommandRingBuffer
void InitRICommandRingBuffer( struct RIDevice_s *dev, struct RIQueue_s *queue, struct RICommandRingBuffer_s *ring, uint32_t poolCount, uint32_t cmdPerPool, bool syncPrimitives );
void FreeRICommandRingBuffer( struct RIDevice_s *dev, struct RICommandRingBuffer_s *ring );
void AdvanceRICommandRingBuffer( struct RICommandRingBuffer_s *ring );
struct RICommandRingElement_s GetRICommandRingElement( struct RIDevice_s *dev, struct RICommandRingBuffer_s *ring, uint32_t numCmds );
void WaitRICommandRingElement( struct RIDevice_s *dev, struct RICommandRingElement_s *element );
#if DEVICE_IMPL_VULKAN
void VK_ConfigureBufferQueueFamilies( VkBufferCreateInfo *info, struct RIQueue_s *queues, size_t numQueues, uint32_t *queueFamiliesIdx, size_t reservedLen );
void VK_ConfigureImageQueueFamilies( VkImageCreateInfo *info, struct RIQueue_s *queues, size_t numQueues, uint32_t *queueFamiliesIdx, size_t reservedLen );
void vk_fillQueueFamilies( struct RIDevice_s *dev, uint32_t *queueFamilies, uint32_t *queueFamiliesIdx, size_t reservedLen );
#endif

#endif
