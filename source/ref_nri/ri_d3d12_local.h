#ifndef RI_D3D12_LOCAL_H
#define RI_D3D12_LOCAL_H

// Private to ri_d3d12*.cpp.

#include "ri_defines.h"

#if ( DEVICE_IMPL_D3D12 )

#if defined( __MINGW32__ ) && !defined( WIDL_EXPLICIT_AGGREGATE_RETURNS )
// without it mingw declares the methods returning structs with an ABI Windows doesn't use
#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>

#include <D3D12MemAlloc.h>

#include <algorithm>
#include <map>
#include <vector>

extern "C" {
#include "../qcommon/qcommon.h"
#include "ri_format.h"
#include "ri_d3d12.h"
}
// the engine's macros get in the way of std::min and std::max
#undef min
#undef max

#define RI_D3D12_RESOURCE_HEAP_SIZE ( 512 * 1024 )
#define RI_D3D12_SAMPLER_HEAP_SIZE 2048 // the most a shader visible one can hold

// Logs a failure and returns whether the call succeeded. A removed device is fatal.
#define D3D12_WrapResult( hr ) RI_D3D12_CheckResult( hr, __FILE__, __FUNCTION__, __LINE__ )
bool RI_D3D12_CheckResult( HRESULT hr, const char *sourceFilename, const char *functionName, int sourceLine );

template<typename T>
static inline void RI_D3D12_Release( T *&object )
{
	if( object )
		object->Release();
	object = nullptr;
}

DXGI_FORMAT RIFormatToD3D12( uint32_t format );
void RI_D3D12_SetName( ID3D12Object *object, const char *name );

// CPU-only descriptors, for views that are copied into a set or named by OMSetRenderTargets. Grows on demand.
struct RID3D12CpuHeap_s {
	ID3D12Device *device;
	D3D12_DESCRIPTOR_HEAP_TYPE type;
	uint32_t stride;
	std::vector<ID3D12DescriptorHeap *> heaps;
	std::vector<SIZE_T> freeHandles;
};
void RI_D3D12_InitCpuHeap( RID3D12CpuHeap_s *heap, ID3D12Device *device, D3D12_DESCRIPTOR_HEAP_TYPE type );
void RI_D3D12_ShutdownCpuHeap( RID3D12CpuHeap_s *heap );
SIZE_T RI_D3D12_AllocCpuDescriptor( RID3D12CpuHeap_s *heap ); // 0 on failure
void RI_D3D12_FreeCpuDescriptor( RID3D12CpuHeap_s *heap, SIZE_T handle );

struct RID3D12Queue_s {
	ID3D12CommandQueue *queue;
	D3D12_COMMAND_LIST_TYPE type;
	ID3D12Fence *idleFence;
	uint64_t idleValue;
};

struct RID3D12MipSet_s {
	std::vector<RITexture_s> textures;
	std::vector<uint64_t> descriptors;
};

struct RID3D12Device_s {
	IDXGIAdapter3 *adapter;
	ID3D12Device *device;
	ID3D12Device5 *device5; // NULL without ray tracing
	ID3D12InfoQueue *infoQueue; // NULL without the debug layer
	D3D12MA::Allocator *allocator;
	RID3D12Queue_s queues[RI_QUEUE_LEN];

	RID3D12CpuHeap_s resourceViews, samplers, renderTargets, depthStencils;

	// The heaps bound on every command list
	ID3D12DescriptorHeap *resourceHeap, *samplerHeap;
	uint32_t resourceStride, samplerStride;
	D3D12MA::VirtualBlock *resourceBlock;
	std::map<std::vector<SIZE_T>, uint32_t> samplerTables; // offsets by content; there are few, so they are kept
	uint32_t samplerHeapUsed;
	bool resourceHeapFull, samplerHeapFull; // already reported

	// mip generation, created when first used
	ID3D12RootSignature *mipRootSignature;
	ID3D12PipelineState *mipPipeline;
	bool mipFailed;
	RID3D12MipSet_s mipSets[RI_RESOURCE_MAX_SETS];
};

struct RID3D12Buffer_s {
	ID3D12Resource *resource;
	D3D12MA::Allocation *allocation;
	uint8_t memoryLocation; // RIMemoryLocation_e
	bool accelStorage; // never leaves its state
	// Buffers fall back to COMMON after every submit and are promoted from there by their first use, so a state
	// only means something within the command list that set it.
	uint64_t stateSerial;
	D3D12_RESOURCE_STATES state;
};

struct RID3D12Texture_s {
	RID3D12Device_s *device;
	ID3D12Resource *resource;
	D3D12MA::Allocation *allocation; // NULL when owned by a swapchain
	DXGI_FORMAT format; // of the views; the resource may be typeless
	uint32_t riFormat; // RI_Format_e
	uint32_t usage; // RITextureUsageBits_e bits
	uint32_t width, height;
	uint16_t mipNum, layerNum;
	uint8_t planeNum;
	bool cube;
	std::vector<D3D12_RESOURCE_STATES> states; // per subresource, as of the last recorded barrier
};

struct RID3D12View_s {
	RID3D12Device_s *device;
	SIZE_T sampled, storage, renderTarget, depthStencil; // 0 => not usable this way
};

struct RID3D12Pipeline_s {
	ID3D12PipelineState *state;
	ID3D12RootSignature *rootSignature;
	D3D12_PRIMITIVE_TOPOLOGY topology;
	uint32_t bindingMask;
	uint16_t strides[RI_MAX_VERTEX_BINDINGS];
};

struct RID3D12VertexStream_s {
	D3D12_GPU_VIRTUAL_ADDRESS address;
	uint32_t size;
	uint32_t setStride; // what it was last handed to the list with
	bool dirty;
};

struct RID3D12Cmd_s {
	RID3D12Device_s *device;
	ID3D12CommandAllocator *allocator;
	ID3D12GraphicsCommandList *list;
	ID3D12GraphicsCommandList4 *list4; // NULL when the runtime has none
	uint64_t serial; // of the current recording, unique
	const RID3D12Pipeline_s *pipeline;
	ID3D12RootSignature *rootSignature;
	D3D12_PRIMITIVE_TOPOLOGY topology;
	RID3D12VertexStream_s streams[RI_MAX_VERTEX_BINDINGS];
	D3D12_GPU_VIRTUAL_ADDRESS indexBuffer;
	UINT indexSize;
	DXGI_FORMAT indexFormat;
	std::vector<D3D12_RESOURCE_BARRIER> barriers; // scratch
};

struct RID3D12QueryPool_s {
	uint8_t type;
	ID3D12QueryHeap *heap; // NULL for compacted sizes, which the GPU writes to `sizes` instead
	RIBuffer_s sizes;
	RIBuffer_s readback;
};

struct RID3D12Swapchain_s {
	IDXGISwapChain3 *swapchain;
	uint32_t imageNum;
	UINT flags;
	bool tearing;
	RITexture_s textures[RI_MAX_SWAPCHAIN_IMAGES];
	RITextureView_s views[RI_MAX_SWAPCHAIN_IMAGES];
};

static inline UINT RI_D3D12_Subresource( const RID3D12Texture_s *texture, uint32_t mip, uint32_t layer, uint32_t plane )
{
	return mip + layer * texture->mipNum + plane * texture->mipNum * texture->layerNum;
}

IDXGIFactory6 *RI_D3D12_Factory( void );
void RI_D3D12_CmdSetRootSignature( RID3D12Cmd_s *cmd, ID3D12RootSignature *rootSignature );
// Moves a whole default heap buffer to a state, for the few places that need one the caller didn't ask for.
void RI_D3D12_CmdRequireBufferState( RID3D12Cmd_s *cmd, RID3D12Buffer_s *buffer, D3D12_RESOURCE_STATES state );
void RI_D3D12_ShutdownMips( RIDevice_s *dev );

#endif
#endif
