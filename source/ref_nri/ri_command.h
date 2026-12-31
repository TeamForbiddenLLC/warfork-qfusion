#ifndef RI_COMMAND_H
#define RI_COMMAND_H

// Command submission + scheduling types: queues, command pools/buffers, the command ring, the
// deferred-free list, the timeline semaphore, the viewport/scissor geometry used at record time, and
// the barrier/copy descriptors recorded into a command buffer.

#include "ri_prelude.h"
#include "ri_resource.h" // RIResourceState_e / RIBarrierStages_e, RIBuffer_s / RITexture_s
#include "ri_descriptor.h" // RISampler_s (RIFree_s)
#include "ri_pipeline.h"   // RIPipeline_s (RIFree_s)

enum RIQueueType_e {
	RI_QUEUE_GRAPHICS,
	RI_QUEUE_COMPUTE,
	RI_QUEUE_COPY,
	RI_QUEUE_LEN
};

// What a deferred free destroys. Backend-neutral: the entry owns the RI object by value and FreeRIFree hands
// it to the matching FreeRI* function, so only those know how each backend destroys it.
enum RIFreeType_e {
	RI_FREE_UNKNOWN = 0, // a zeroed entry; never valid to free
	RI_FREE_BUFFER,
	RI_FREE_TEXTURE,
	RI_FREE_TEXTURE_VIEW,
	RI_FREE_SAMPLER,
	RI_FREE_PIPELINE,
};

// Queued with the RIDeferFree* functions (ri_renderer.h).
struct RIFree_s {
	uint8_t type; // enum RIFreeType_e
	union {
		struct RIBuffer_s buffer;
		struct RITexture_s texture;
		struct RITextureView_s view;
		struct RISampler_s sampler;
		struct RIPipeline_s pipeline;
	};
};

struct RIRect_s {
	int16_t x;
	int16_t y;
	int16_t width;
	int16_t height;
};

struct RIViewport_s {
	float x;
	float y;
	float width;
	float height;
	float depthMin;
	float depthMax;
	bool originBottomLeft; // expects "isViewportOriginBottomLeftSupported"
};

// Barrier descriptors. `before`/`after` are RIResourceState_e bit sets; the layout, access mask and
// pipeline stages are derived from them, so a transition is spelled as intent rather than masks.
// `beforeStages`/`afterStages` are RIBarrierStages_e bit sets that narrow the derived stage mask;
// RI_BARRIER_STAGE_NONE (0) means "derive conservatively from the state".

struct RIImageBarrier_s {
	const struct RITexture_s *texture;
	uint32_t before, after;             // RIResourceState_e bits
	uint32_t beforeStages, afterStages; // RIBarrierStages_e bits; 0 => derive from state
	uint8_t aspect;                     // RIBarrierAspect_e
	uint16_t baseMip, mipCount;         // mipCount 0 => remaining mips
	uint16_t baseLayer, layerCount;     // layerCount 0 => remaining layers
};

struct RIBufferBarrier_s {
	const struct RIBuffer_s *buffer;
	uint32_t before, after;             // RIResourceState_e bits
	uint32_t beforeStages, afterStages; // RIBarrierStages_e bits; 0 => derive from state
	uint64_t offset;
	uint64_t size; // 0 => whole buffer
};

// Global execution + memory barrier, carrying no resource handle.
struct RIMemoryBarrier_s {
	uint32_t before, after;             // RIResourceState_e bits
	uint32_t beforeStages, afterStages; // RIBarrierStages_e bits; 0 => derive from state
};

struct RIBarrierGroupDesc_s {
	const struct RIMemoryBarrier_s *memoryBarriers;
	size_t numMemoryBarriers;
	const struct RIBufferBarrier_s *bufferBarriers;
	size_t numBufferBarriers;
	const struct RIImageBarrier_s *imageBarriers;
	size_t numImageBarriers;
};

// Copy one texture subresource into a buffer region. `src` must already be in RI_RESOURCE_STATE_COPY_SRC;
// the caller owns the surrounding barriers. bufferRowLength/bufferImageHeight are in texels, 0 = tightly
// packed.
struct RICopyTextureToBufferDesc_s {
	const struct RITexture_s *src;
	const struct RIBuffer_s *dst;
	uint64_t bufferOffset;
	uint32_t bufferRowLength;
	uint32_t bufferImageHeight;
	uint32_t mipLevel;
	uint32_t baseArrayLayer;
	uint32_t layerCount; // 0 => 1
	uint8_t aspect;      // RIBarrierAspect_e
	int32_t x, y, z;
	uint32_t width, height;
	uint32_t depth; // 0 => 1
};

// Dynamic-rendering attachment: a view plus whether to clear it on load. Color clears to clearColor
// (zero-initialized => transparent black), depth always clears to 1.0.
struct RIAttachmentDesc_s {
	struct RITextureView_s view;
	bool clear; // true => loadAction CLEAR, false => LOAD
	float clearColor[4]; // color attachments only
};

// A dynamic render pass (VK dynamic rendering / Metal MTLRenderPassDescriptor + encoder). Recorded with
// RICmdBeginRendering .. draws .. RICmdEndRendering.
struct RIRenderingDesc_s {
	uint16_t width, height;
	uint8_t colorNum;
	struct RIAttachmentDesc_s colors[8];
	bool hasDepth;
	struct RIAttachmentDesc_s depth;
};

struct RIPool_s {
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkQueue queue;
			VkCommandPool pool;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			// Metal has no command-pool object; command buffers come straight from the queue. Keep the
			// owning queue so InitRICmd can vend a command buffer, mirroring the VK pool's queue field.
			struct mtlc_command_queue queue;
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			uint32_t reserved; // every command list owns its allocator
		} d3d12;
#endif
	};
};

struct RICmd_s {
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkCommandBuffer cmd;
			VkPipeline boundPipeline;
			VkPipelineLayout boundPipelineLayout;
			VkDescriptorSet boundDescriptorSets[4];
			VkBuffer boundVertexBuffers[24];
			uint64_t boundVertexOffsets[24];
			VkBuffer boundIndexBuffer;
			uint64_t boundIndexOffset;
			uint16_t boundIndexType;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct mtlc_command_buffer cmd;
			struct mtlc_render_command_encoder encoder; // active encoder between Begin/End rendering; nil otherwise
			// Bumped every time a new encoder starts. Residency declared with useResource: is scoped to one
			// encoder, so anything caching "already made resident" has to key on this rather than on the
			// frame or the command buffer.
			uint64_t encoderEpoch;
			// Metal takes these as draw arguments rather than as bound state.
			struct mtlc_buffer indexBuffer;
			uint64_t indexOffset;
			uint8_t indexType; // RIIndexType_e
			uint8_t topology;  // RITopology_e, from the bound pipeline
			// Set while a GPU profiler scope is recording: every encoder begun on this command buffer takes the
			// next pair of samples. The counter is shared by all of the frame's command buffers.
			struct mtlc_counter_sample_buffer tsBuffer;
			uint32_t *tsEncoderCount;
			uint32_t tsEncoderCap;
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			// Holds the list and everything bound on it. Behind a pointer because RICmd_s is copied by value.
			struct RID3D12Cmd_s *cmd;
		} d3d12;
#endif
	};
};

#define RI_COMMAND_RING_POOL_COUNT 8
#define RI_COMMAND_RING_CMD_PER_POOL 32

struct RICommandRingElement_s {
	struct RICmd_s *cmds;
	uint32_t numCmds;
	struct RIPool_s *pool;
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkSemaphore semaphore;
			VkFence fence;
		} vk;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			uint32_t reserved; // paced by the frame timeline
		} d3d12;
#endif
	};
};

struct RICommandRingBuffer_s {
	uint32_t poolIndex;
	uint32_t cmdIndex;
	uint32_t fenceIndex;

	uint32_t poolCount;
	uint32_t cmdPerPool;
	bool syncPrimitive;

	struct RIPool_s pools[RI_COMMAND_RING_POOL_COUNT];
	struct RICmd_s cmds[RI_COMMAND_RING_POOL_COUNT][RI_COMMAND_RING_CMD_PER_POOL];

	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkFence fences[RI_COMMAND_RING_POOL_COUNT][RI_COMMAND_RING_CMD_PER_POOL];
			VkSemaphore semaphores[RI_COMMAND_RING_POOL_COUNT][RI_COMMAND_RING_CMD_PER_POOL];
		} vk;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			uint32_t reserved;
		} d3d12;
#endif
	};
};

struct RIQueue_s {
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkQueueFlags queueFlags;
			uint16_t queueFamilyIdx;
			uint16_t slotIdx;
			VkQueue queue;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct mtlc_command_queue queue;
			uint8_t queueType; // RIQueueType_e this slot fronts (Metal queues are not typed)
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			struct RID3D12Queue_s *queue;
		} d3d12;
#endif
	};
};

struct RITimeline_s {
	uint64_t signalValue; // CPU mirror of the last value handed to a GPU submit
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			VkSemaphore semaphore;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct mtlc_shared_event event; // its signaledValue plays the VK timeline semaphore's counter
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			struct ID3D12Fence *fence;
		} d3d12;
#endif
	};
};

#endif
