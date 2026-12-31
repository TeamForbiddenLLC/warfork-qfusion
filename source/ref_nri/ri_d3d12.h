#ifndef RI_D3D12_H
#define RI_D3D12_H

// The D3D12 backend's C interface. D3D12 is a C++ API in practice, so the backend lives in ri_d3d12*.cpp and
// the DEVICE_IMPL_D3D12 arms of the ri_*.c files only forward here. What a function does is documented on the
// RI function it implements; only what differs is noted.

#include "ri_types.h"

#if ( DEVICE_IMPL_D3D12 )

#include "ri_accel.h"
#include "ri_query.h"
#include "ri_renderer.h"
#include "ri_resource_upload.h"

#ifdef __cplusplus
extern "C" {
#endif

// ri_d3d12_device.cpp
int RI_D3D12_InitRenderer( const struct RIBackendInit_s *init );
void RI_D3D12_ShutdownRenderer( void );
int RI_D3D12_EnumerateAdapters( struct RIPhysicalAdapter_s *adapters, uint32_t *numAdapters );
int RI_D3D12_InitDevice( const struct RIDeviceDesc_s *init, struct RIDevice_s *dev );
void RI_D3D12_FreeDevice( struct RIDevice_s *dev );
void RI_D3D12_WaitQueueIdle( struct RIDevice_s *dev, struct RIQueue_s *queue );
bool RI_D3D12_QueryMemoryStats( struct RIDevice_s *dev, struct RIMemoryStats_s *stats );
// Executes one closed command list, then signals timeline with value if timeline isn't NULL.
void RI_D3D12_Submit( struct RIDevice_s *dev, struct RIQueue_s *queue, struct RICmd_s *cmd, struct RITimeline_s *timeline, uint64_t value );

int RI_D3D12_InitTimeline( struct RIDevice_s *dev, struct RITimeline_s *timeline );
void RI_D3D12_FreeTimeline( struct RITimeline_s *timeline );
uint64_t RI_D3D12_TimelineCompleted( struct RIDevice_s *dev, struct RITimeline_s *timeline );
void RI_D3D12_TimelineWait( struct RIDevice_s *dev, struct RITimeline_s *timeline, uint64_t value );

// ri_d3d12_resource.cpp
int RI_D3D12_InitBuffer( struct RIDevice_s *dev, const struct RIBufferDesc_s *desc, struct RIBuffer_s *buffer );
void RI_D3D12_FreeBuffer( struct RID3D12Buffer_s *buffer );

struct RID3D12TextureDesc_s {
	uint32_t width, height;
	uint32_t format; // RI_Format_e
	uint32_t usage;  // RITextureUsageBits_e bits
	uint16_t mipNum;
	uint16_t layerNum;
	bool cube; // needs 6 layers
	const char *name; // debug label, may be NULL
};
int RI_D3D12_InitTexture( struct RIDevice_s *dev, const struct RID3D12TextureDesc_s *desc, struct RITexture_s *tex );
void RI_D3D12_FreeTexture( struct RID3D12Texture_s *texture );
// Covers the whole texture and every usage it was created with. face >= 0 makes a view for rendering into one
// face of a cube map instead.
int RI_D3D12_InitTextureView( struct RIDevice_s *dev, const struct RITexture_s *tex, int face, struct RITextureView_s *view );
void RI_D3D12_FreeTextureView( struct RID3D12View_s *view );
uint64_t RI_D3D12_ViewDescriptor( const struct RITextureView_s *view, bool storage );

struct RID3D12SamplerDesc_s {
	bool nearestMin, nearestMag, nearestMip;
	bool clamp;
	bool compareLessEqual;
	float maxAnisotropy;
	float maxLod;
};
int RI_D3D12_InitSampler( struct RIDevice_s *dev, const struct RID3D12SamplerDesc_s *desc, struct RISampler_s *sampler );
void RI_D3D12_FreeSampler( struct RIDevice_s *dev, struct RISampler_s *sampler );

// ri_d3d12_swapchain.cpp
int RI_D3D12_InitSwapchain( struct RIDevice_s *dev, const struct RISwapchainDesc_s *init, struct RISwapchain_s *swapchain );
void RI_D3D12_FreeSwapchain( struct RISwapchain_s *swapchain );
uint32_t RI_D3D12_SwapchainAcquire( struct RISwapchain_s *swapchain );
void RI_D3D12_SwapchainPresent( struct RIDevice_s *dev, struct RISwapchain_s *swapchain );
// The GPU must be done with every image.
int RI_D3D12_SwapchainResize( struct RIDevice_s *dev, struct RISwapchain_s *swapchain, uint16_t width, uint16_t height );
struct RITexture_s RI_D3D12_SwapchainTexture( struct RISwapchain_s *swapchain, uint32_t index );
struct RITextureView_s RI_D3D12_SwapchainView( struct RISwapchain_s *swapchain, uint32_t index );
uint32_t RI_D3D12_SwapchainImageCount( const struct RISwapchain_s *swapchain );

// ri_d3d12_command.cpp
void RI_D3D12_InitCmd( struct RIDevice_s *dev, struct RICmd_s *cmd );
void RI_D3D12_FreeCmd( struct RICmd_s *cmd );
void RI_D3D12_BeginCmd( struct RIDevice_s *dev, struct RICmd_s *cmd );
void RI_D3D12_EndCmd( struct RICmd_s *cmd );
void RI_D3D12_CmdBarrier( struct RICmd_s *cmd, const struct RIBarrierGroupDesc_s *desc );
void RI_D3D12_CmdBeginRendering( struct RICmd_s *cmd, const struct RIRenderingDesc_s *desc );
// clears attachments of the pass being recorded, within rect
void RI_D3D12_CmdClearAttachments( struct RICmd_s *cmd, const struct RIRenderingDesc_s *pass, const struct RIRect_s *rect, bool colors, const float *color, bool depth );
void RI_D3D12_CmdSetViewport( struct RICmd_s *cmd, const struct RIViewport_s *viewport );
void RI_D3D12_CmdSetScissor( struct RICmd_s *cmd, const struct RIRect_s *scissor );
void RI_D3D12_CmdBindVertexBuffer( struct RICmd_s *cmd, uint32_t slot, const struct RIBuffer_s *buffer, uint64_t offset );
void RI_D3D12_CmdBindIndexBuffer( struct RICmd_s *cmd, const struct RIBuffer_s *buffer, uint64_t offset, enum RIIndexType_e indexType );
void RI_D3D12_CmdBindPipeline( struct RICmd_s *cmd, const struct RIPipeline_s *pipeline );
void RI_D3D12_CmdDraw( struct RICmd_s *cmd, uint32_t vertexNum, uint32_t instanceNum, uint32_t baseVertex, uint32_t baseInstance );
void RI_D3D12_CmdDrawIndexed( struct RICmd_s *cmd, uint32_t indexNum, uint32_t instanceNum, uint32_t baseIndex, int32_t baseVertex, uint32_t baseInstance );
void RI_D3D12_CmdCopyTextureToBuffer( struct RICmd_s *cmd, const struct RICopyTextureToBufferDesc_s *desc );

// type: RIQueryType_e, or RI_D3D12_QUERY_TIMESTAMP for the profiler
#define RI_D3D12_QUERY_TIMESTAMP 0xFF
struct RID3D12QueryPool_s *RI_D3D12_CreateQueryPool( struct RIDevice_s *dev, uint8_t type, uint32_t queryNum );
void RI_D3D12_FreeQueryPool( struct RID3D12QueryPool_s *pool );
void RI_D3D12_CmdBeginQuery( struct RICmd_s *cmd, struct RID3D12QueryPool_s *pool, uint32_t index );
void RI_D3D12_CmdEndQuery( struct RICmd_s *cmd, struct RID3D12QueryPool_s *pool, uint32_t index );
void RI_D3D12_CmdResolveQueries( struct RICmd_s *cmd, struct RID3D12QueryPool_s *pool, uint32_t first, uint32_t num );
const uint64_t *RI_D3D12_QueryResults( const struct RID3D12QueryPool_s *pool );
void RI_D3D12_CmdWriteAccelCompactedSize( struct RICmd_s *cmd, struct RID3D12QueryPool_s *pool, uint32_t index, const struct RIAccelStructure_s *as );

void RI_D3D12_CmdBeginLabel( struct RICmd_s *cmd, const char *name );
void RI_D3D12_CmdEndLabel( struct RICmd_s *cmd );

// ri_d3d12_pipeline.cpp

// Which table of a set a descriptor goes to, and as what.
enum RID3D12BindKind_e {
	RI_D3D12_BIND_NONE,
	RI_D3D12_BIND_CONSTANT_BUFFER, // bN
	RI_D3D12_BIND_TEXTURE,         // tN
	RI_D3D12_BIND_TEXTURE_CUBE,    // tN, a separate kind because an empty descriptor needs the dimension too
	RI_D3D12_BIND_SAMPLER,         // sN
};

struct RID3D12BindingDesc_s {
	uint8_t kind; // RID3D12BindKind_e
	uint8_t set;  // register space
	uint16_t binding; // register
	uint16_t count;
};

#define RI_D3D12_ROOT_PARAM_UNUSED 0xFF
#define RI_D3D12_MAX_SETS 8

struct RID3D12RootSignatureDesc_s {
	const struct RID3D12BindingDesc_s *bindings;
	uint32_t bindingNum;
	uint32_t pushConstantSize; // bytes, 0 => none
	uint32_t pushConstantSpace; // they are register b0 of this space
	const char *name; // debug label, may be NULL
};

// Every set takes up to two tables, laid out in the order its bindings are listed in.
struct RID3D12RootLayout_s {
	uint8_t resourceParam[RI_D3D12_MAX_SETS]; // RI_D3D12_ROOT_PARAM_UNUSED => the set has none
	uint8_t samplerParam[RI_D3D12_MAX_SETS];
	uint8_t pushConstantParam;
};

struct ID3D12RootSignature *RI_D3D12_CreateRootSignature( struct RIDevice_s *dev, const struct RID3D12RootSignatureDesc_s *desc, struct RID3D12RootLayout_s *layout );
void RI_D3D12_FreeRootSignature( struct ID3D12RootSignature *rootSignature );

// Compiles HLSL to shader model 5.1 bytecode. *code is malloc'ed. target is "vs_5_1", "ps_5_1" or "cs_5_1".
bool RI_D3D12_CompileHLSL( const char *source, const char *name, const char *target, void **code, size_t *size );
// Whether each input of a pixel shader is where the vertex shader writes it. Creating a pipeline from a pair
// that isn't fails without saying which.
bool RI_D3D12_CheckLinkage( const void *vertexCode, size_t vertexSize, const void *pixelCode, size_t pixelSize, const char *name );

int RI_D3D12_InitGraphicsPipeline( struct RIDevice_s *dev, const struct RIGraphicsPipelineInit_s *init, struct RIPipeline_s *pipeline );
void RI_D3D12_FreePipeline( struct RID3D12Pipeline_s *pipeline );

// A block of the shader visible heap for num resource descriptors. False when the heap is full.
bool RI_D3D12_AllocDescriptors( struct RIDevice_s *dev, uint32_t num, uint64_t *allocation, uint32_t *offset );
void RI_D3D12_FreeDescriptors( struct RIDevice_s *dev, uint64_t allocation );

struct RID3D12DescriptorWrite_s {
	uint8_t kind; // RID3D12BindKind_e
	const struct RIDescriptor_s *descriptor; // NULL => a null descriptor, which reads as zero
};
void RI_D3D12_WriteResourceTable( struct RIDevice_s *dev, uint32_t offset, const struct RID3D12DescriptorWrite_s *writes, uint32_t num );
// Returns the table holding exactly these samplers, making it when there is none. False when the heap is full.
bool RI_D3D12_ResolveSamplerTable( struct RIDevice_s *dev, const struct RIDescriptor_s *const *samplers, uint32_t num, uint32_t *offset );

// The root signature may be set by whichever of these comes first; setting it again is free.
void RI_D3D12_CmdBindResourceTable( struct RICmd_s *cmd, struct ID3D12RootSignature *rootSignature, uint32_t param, uint32_t offset );
void RI_D3D12_CmdBindSamplerTable( struct RICmd_s *cmd, struct ID3D12RootSignature *rootSignature, uint32_t param, uint32_t offset );
void RI_D3D12_CmdPushConstants( struct RICmd_s *cmd, struct ID3D12RootSignature *rootSignature, uint32_t param, const void *data, uint32_t size );

// ri_d3d12_upload.cpp
void RI_D3D12_CmdCopyBuffer( struct RICmd_s *cmd, const struct RIMappedMemoryRange *src, const struct RIBuffer_s *dst, uint64_t dstOffset, uint64_t size );
void RI_D3D12_CmdCopyToTexture( struct RICmd_s *cmd, const struct RIResourceTextureTransaction_s *trans );
bool RI_D3D12_FormatSupportsMipGeneration( struct RIDevice_s *dev, uint32_t format );
// What it needed for the dispatches is released by RI_D3D12_ReclaimMips, once the submit of this set finished.
void RI_D3D12_CmdGenerateMips( struct RIDevice_s *dev, struct RICmd_s *cmd, uint32_t set, const struct RIGenerateMipsDesc_s *desc );
void RI_D3D12_ReclaimMips( struct RIDevice_s *dev, uint32_t set );

// ri_d3d12_accel.cpp
bool RI_D3D12_GetAccelStructureSizes( struct RIDevice_s *dev, const struct RIAccelStructureDesc_s *desc, struct RIAccelSizes_s *sizes );
uint32_t RI_D3D12_AccelInstanceRecordSize( void );
void RI_D3D12_WriteAccelInstances( void *dst, const struct RIAccelInstance_s *instances, uint32_t instanceNum );
void RI_D3D12_CmdBuildAccelStructure( struct RICmd_s *cmd, const struct RIAccelBuildDesc_s *desc );
void RI_D3D12_CmdCompactAccelStructure( struct RICmd_s *cmd, const struct RIAccelStructure_s *dst, const struct RIAccelStructure_s *src );

#ifdef __cplusplus
}
#endif

#endif
#endif
