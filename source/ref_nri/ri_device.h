#ifndef RI_DEVICE_H
#define RI_DEVICE_H

// Renderer / adapter / device: the top-level backend objects. RIPhysicalAdapter_s carries the queried
// device capabilities; RIDevice_s owns the logical device + queues + allocator.

#include "ri_prelude.h"
#include "ri_resource.h"
#include "ri_command.h"

enum RIPresetLevel_e {
	RI_GPU_PRESET_NONE = 0,
	RI_GPU_PRESET_OFFICE,  // This means unsupported
	RI_GPU_PRESET_VERYLOW, // Mostly for mobile GPU
	RI_GPU_PRESET_LOW,
	RI_GPU_PRESET_MEDIUM,
	RI_GPU_PRESET_HIGH,
	RI_GPU_PRESET_ULTRA,
	RI_GPU_PRESET_COUNT
};

enum RIDeviceAPI_e {
	RI_DEVICE_API_UNKNOWN,
	RI_DEVICE_API_VK,
	RI_DEVICE_API_D3D11,
	RI_DEVICE_API_D3D12,
	RI_DEVICE_API_MTL
};

// Active backend (RIDeviceAPI_e) of the process-wide renderer; defined in ri_renderer.c.
uint8_t RIActiveBackendApi( void );

#if !DEVICE_IMPL_MUTLI
// Single backend compiled in: known at compile time, so anything keyed on it folds to a constant.
#if ( DEVICE_IMPL_VULKAN )
#define RI_ACTIVE_BACKEND_API RI_DEVICE_API_VK
#elif ( DEVICE_IMPL_MTL )
#define RI_ACTIVE_BACKEND_API RI_DEVICE_API_MTL
#elif ( DEVICE_IMPL_D3D12 )
#define RI_ACTIVE_BACKEND_API RI_DEVICE_API_D3D12
#elif ( DEVICE_IMPL_D3D11 )
#define RI_ACTIVE_BACKEND_API RI_DEVICE_API_D3D11
#endif
#endif

// True when `targetApi` (RIDeviceAPI_e) is the active backend. Single-backend builds compare against a
// compile-time constant, so `if( RIIsTargetSelected( RI_DEVICE_API_VK ) )` lets the optimizer drop the
// other backend's branch at every call site; multi-backend builds read the runtime backend. The branch
// body must still be #if-guarded when it names backend-specific types absent from the other build.
static inline bool RIIsTargetSelected( uint8_t targetApi )
{
#if DEVICE_IMPL_MUTLI
	return targetApi == RIActiveBackendApi();
#else
	return targetApi == RI_ACTIVE_BACKEND_API;
#endif
}

enum RIAdapterType_e {
	RI_ADAPTER_TYPE_OTHER,
	RI_ADAPTER_TYPE_CPU,
	RI_ADAPTER_TYPE_VIRTUAL_GPU,
	RI_ADAPTER_TYPE_INTEGRATED_GPU,
	RI_ADAPTER_TYPE_DISCRETE_GPU,
};

enum RIVendor_e {
	RI_UNKNOWN,
	RI_NVIDIA,
	RI_AMD,
	RI_INTEL
};

struct RIRenderer_s {
	uint8_t api; // RIDeviceAPI_e
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			uint32_t apiVersion;
			VkInstance instance;
			VkDebugUtilsMessengerEXT debugMessageUtils;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			// Metal has no instance object; the renderer carries nothing global. Keep a field so the
			// union is never empty and adapters can be enumerated straight from the system device.
			uint32_t reserved;
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			uint32_t reserved; // the DXGI factory is private to ri_d3d12_device.cpp
		} d3d12;
#endif
	};
};

struct RIBackendInit_s {
	uint8_t api; // RIDeviceAPI_e
	const char *applicationName;
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			uint32_t enableValidationLayer : 1;
			size_t numFilterLayers;
			const char *filterLayers[]; // filter layers for the renderer
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			uint32_t enableValidationLayer : 1; // maps to Metal API validation (env-driven; advisory)
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			uint32_t enableValidationLayer : 1; // the D3D12 debug layer; needs the Graphics Tools optional feature
		} d3d12;
#endif
	};
};

struct RIPhysicalAdapter_s {
	char name[256];
	uint64_t luid;
	uint64_t videoMemorySize;
	uint64_t systemMemorySize;
	uint32_t deviceId;
	uint8_t vendor;		 // RIVendor_e
	uint8_t presetLevel; // RIPresetLevel_e
	uint8_t type;		 // RIAdapterType_e

	// Viewports
	uint32_t viewportMaxNum;
	int32_t viewportBoundsRange[2];

	// Attachments
	uint16_t attachmentMaxDim;
	uint16_t attachmentLayerMaxNum;
	uint16_t colorAttachmentMaxNum;

	// Multi-sampling
	uint8_t colorSampleMaxNum;
	uint8_t depthSampleMaxNum;
	uint8_t stencilSampleMaxNum;
	uint8_t zeroAttachmentsSampleMaxNum;
	uint8_t textureColorSampleMaxNum;
	uint8_t textureIntegerSampleMaxNum;
	uint8_t textureDepthSampleMaxNum;
	uint8_t textureStencilSampleMaxNum;
	uint8_t storageTextureSampleMaxNum;

	// Resource dimensions
	uint16_t texture1DMaxDim;
	uint16_t texture2DMaxDim;
	uint16_t texture3DMaxDim;
	uint16_t textureArrayLayerMaxNum;
	uint32_t typedBufferMaxDim;

	// Memory
	uint64_t deviceUploadHeapSize; // ReBAR
	uint32_t memoryAllocationMaxNum;
	uint32_t samplerAllocationMaxNum;
	uint32_t constantBufferMaxRange;
	uint32_t storageBufferMaxRange;
	uint32_t bufferTextureGranularity;
	uint64_t bufferMaxSize;

	// Memory alignment
	uint32_t uploadBufferTextureRowAlignment;
	uint32_t uploadBufferOffsetAlignment;
	uint32_t bufferShaderResourceOffsetAlignment;
	uint32_t constantBufferOffsetAlignment;
	uint32_t scratchBufferOffsetAlignment; // for acceleration structure builds; set with RIDevice_s.accelStructures
	// uint32_t shaderBindingTableAlignment;

	// Pipeline layout
	// D3D12 only: rootConstantSize + descriptorSetNum * 4 + rootDescriptorNum * 8 <= 256 (see "FitPipelineLayoutSettingsIntoDeviceLimits")
	uint32_t pipelineLayoutDescriptorSetMaxNum;
	uint32_t pipelineLayoutRootConstantMaxSize;
	uint32_t pipelineLayoutRootDescriptorMaxNum;

	// Descriptor set
	uint32_t descriptorSetSamplerMaxNum;
	uint32_t descriptorSetConstantBufferMaxNum;
	uint32_t descriptorSetStorageBufferMaxNum;
	uint32_t descriptorSetTextureMaxNum;
	uint32_t descriptorSetStorageTextureMaxNum;

	// Shader resources
	uint32_t perStageDescriptorSamplerMaxNum;
	uint32_t perStageDescriptorConstantBufferMaxNum;
	uint32_t perStageDescriptorStorageBufferMaxNum;
	uint32_t perStageDescriptorTextureMaxNum;
	uint32_t perStageDescriptorStorageTextureMaxNum;
	uint32_t perStageResourceMaxNum;

	// Vertex shader
	uint32_t vertexShaderAttributeMaxNum;
	uint32_t vertexShaderStreamMaxNum;
	uint32_t vertexShaderOutputComponentMaxNum;

	// Tessellation shaders
	float tessControlShaderGenerationMaxLevel;
	uint32_t tessControlShaderPatchPointMaxNum;
	uint32_t tessControlShaderPerVertexInputComponentMaxNum;
	uint32_t tessControlShaderPerVertexOutputComponentMaxNum;
	uint32_t tessControlShaderPerPatchOutputComponentMaxNum;
	uint32_t tessControlShaderTotalOutputComponentMaxNum;
	uint32_t tessEvaluationShaderInputComponentMaxNum;
	uint32_t tessEvaluationShaderOutputComponentMaxNum;

	// Geometry shader
	uint32_t geometryShaderInvocationMaxNum;
	uint32_t geometryShaderInputComponentMaxNum;
	uint32_t geometryShaderOutputComponentMaxNum;
	uint32_t geometryShaderOutputVertexMaxNum;
	uint32_t geometryShaderTotalOutputComponentMaxNum;

	// Fragment shader
	uint32_t fragmentShaderInputComponentMaxNum;
	uint32_t fragmentShaderOutputAttachmentMaxNum;
	uint32_t fragmentShaderDualSourceAttachmentMaxNum;

	// Compute shader
	uint32_t computeShaderSharedMemoryMaxSize;
	uint32_t computeShaderWorkGroupMaxNum[3];
	uint32_t computeShaderWorkGroupInvocationMaxNum;
	uint32_t computeShaderWorkGroupMaxDim[3];

	// Ray tracing
	// uint32_t rayTracingShaderGroupIdentifierSize;
	// uint32_t rayTracingShaderTableMaxStride;
	// uint32_t rayTracingShaderRecursionMaxDepth;
	// uint32_t rayTracingGeometryObjectMaxNum;

	// Mesh shaders
	// uint32_t meshControlSharedMemoryMaxSize;
	// uint32_t meshControlWorkGroupInvocationMaxNum;
	// uint32_t meshControlPayloadMaxSize;
	// uint32_t meshEvaluationOutputVerticesMaxNum;
	// uint32_t meshEvaluationOutputPrimitiveMaxNum;
	// uint32_t meshEvaluationOutputComponentMaxNum;
	// uint32_t meshEvaluationSharedMemoryMaxSize;
	// uint32_t meshEvaluationWorkGroupInvocationMaxNum;

	// Precision bits
	uint32_t viewportPrecisionBits;
	uint32_t subPixelPrecisionBits;
	uint32_t subTexelPrecisionBits;
	uint32_t mipmapPrecisionBits;

	// Other
	uint64_t timestampFrequencyHz;
	uint32_t drawIndirectMaxNum;
	float samplerLodBiasMin;
	float samplerLodBiasMax;
	float samplerAnisotropyMax;
	int32_t texelOffsetMin;
	uint32_t texelOffsetMax;
	int32_t texelGatherOffsetMin;
	uint32_t texelGatherOffsetMax;
	uint32_t clipDistanceMaxNum;
	uint32_t cullDistanceMaxNum;
	uint32_t combinedClipAndCullDistanceMaxNum;
	// uint8_t shadingRateAttachmentTileSize;
	// uint8_t shaderModel; // major * 10 + minor

	// Tiers (0 - unsupported)
	// 1 - 1/2 pixel uncertainty region and does not support post-snap degenerates
	// 2 - reduces the maximum uncertainty region to 1/256 and requires post-snap degenerates not be culled
	// 3 - maintains a maximum 1/256 uncertainty region and adds support for inner input coverage, aka "SV_InnerCoverage"
	// uint8_t conservativeRasterTier;

	// 1 - a single sample pattern can be specified to repeat for every pixel ("locationNum / sampleNum" must be 1 in "CmdSetSampleLocations")
	// 2 - four separate sample patterns can be specified for each pixel in a 2x2 grid ("locationNum / sampleNum" can be up to 4 in "CmdSetSampleLocations")
	// uint8_t sampleLocationsTier;

	// 1 - DXR 1.0: full raytracing functionality, except features below
	// 2 - DXR 1.1: adds - ray query, "CmdDispatchRaysIndirect", "GeometryIndex()" intrinsic, additional ray flags & vertex formats
	// uint8_t rayTracingTier;

	// 1 - shading rate can be specified only per draw
	// 2 - adds: per primitive shading rate, per "shadingRateAttachmentTileSize" shading rate, combiners, "SV_ShadingRate" support
	// uint8_t shadingRateTier;

	// 1 - unbound arrays with dynamic indexing
	// 2 - D3D12 dynamic resources: https://microsoft.github.io/DirectX-Specs/d3d/HLSL_SM_6_6_DynamicResources.html
	uint8_t bindlessTier;

	// Features
	uint32_t isTextureFilterMinMaxSupported : 1;
	uint32_t isLogicFuncSupported : 1;
	uint32_t isDepthBoundsTestSupported : 1;
	uint32_t isDrawIndirectCountSupported : 1;
	uint32_t isIndependentFrontAndBackStencilReferenceAndMasksSupported : 1;
	// uint32_t isLineSmoothingSupported : 1;
	uint32_t isCopyQueueTimestampSupported : 1;
	// uint32_t isMeshShaderPipelineStatsSupported : 1;
	uint32_t isEnchancedBarrierSupported : 1; // aka - can "Layout" be ignored?
	uint32_t isMemoryTier2Supported : 1;	  // a memory object can support resources from all 3 categories (buffers, attachments, all other textures)
	uint32_t isDynamicDepthBiasSupported : 1;
	// uint32_t isAdditionalShadingRatesSupported : 1;
	uint32_t isViewportOriginBottomLeftSupported : 1;
	uint32_t isRegionResolveSupported : 1;

	// Shader features
	uint32_t isShaderNativeI16Supported : 1;
	uint32_t isShaderNativeF16Supported : 1;
	uint32_t isShaderNativeI32Supported : 1;
	uint32_t isShaderNativeF32Supported : 1;
	uint32_t isShaderNativeI64Supported : 1;
	uint32_t isShaderNativeF64Supported : 1;
	uint32_t isShaderAtomicsI16Supported : 1;
	// uint32_t isShaderAtomicsF16Supported : 1;
	uint32_t isShaderAtomicsI32Supported : 1;
	// uint32_t isShaderAtomicsF32Supported : 1;
	uint32_t isShaderAtomicsI64Supported : 1;
	// uint32_t isShaderAtomicsF64Supported : 1;

	// Emulated features
	uint32_t isDrawParametersEmulationEnabled : 1;

	//// Extensions (unexposed are always supported)
	// uint32_t isSwapChainSupported : 1;	// swapchain Support
	// uint32_t isRayTracingSupported : 1; // raytracing support
	// uint32_t isMeshShaderSupported : 1; // meshshader support

	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			uint32_t apiVersion;
			uint32_t driverVersion;
			VkPhysicalDevice physicalDevice;

			uint32_t isSwapChainSupported : 1; // swapchain Support
			uint32_t isVulkan13Supported : 1;  // Vulkan 1.3 + required core features (timelineSemaphore, dynamicRendering, synchronization2, descriptorBindingPartiallyBound)
			uint32_t isBufferDeviceAddressSupported : 1;
			uint32_t isAMDDeviceCoherentMemorySupported : 1;
			uint32_t isPresentIDSupported : 1;
			// uint32_t YCbCrExtension : 1;
			// uint32_t FillModeNonSolid : 1;
			// uint32_t KHRRayQueryExtension : 1;
			// uint32_t AMDGCNShaderExtension : 1;
			// uint32_t AMDDrawIndirectCountExtension : 1;
			// uint32_t AMDShaderInfoExtension : 1;
			// uint32_t DescriptorIndexingExtension : 1;
			// uint32_t DynamicRenderingExtension : 1;
			// uint32_t ShaderSampledImageArrayDynamicIndexingSupported : 1;
			// uint32_t BufferDeviceAddressSupported : 1;
			// uint32_t DrawIndirectCountExtension : 1;
			// uint32_t DedicatedAllocationExtension : 1;
			// uint32_t DebugMarkerExtension : 1;
			// uint32_t MemoryReq2Extension : 1;
			// uint32_t FragmentShaderInterlockExtension : 1;
			// uint32_t BufferDeviceAddressExtension : 1;
			// uint32_t accelerationStructureExtension : 1;
			// uint32_t rayTracingPipelineExtension : 1;
			// uint32_t rayQueryExtension : 1;
			// uint32_t ShaderAtomicInt64Extension : 1;
			// uint32_t BufferDeviceAddressFeature : 1;
			// uint32_t ShaderFloatControlsExtension : 1;
			// uint32_t Spirv14Extension : 1;
			// uint32_t DeferredHostOperationsExtension : 1;
			// uint32_t DeviceFaultExtension : 1;
			// uint32_t DeviceFaultSupported : 1;
			// uint32_t ASTCDecodeModeExtension : 1;
			// uint32_t DeviceMemoryReportExtension : 1;
			// uint32_t AMDBufferMarkerExtension : 1;
			// uint32_t AMDDeviceCoherentMemoryExtension : 1;
			// uint32_t AMDDeviceCoherentMemorySupported : 1;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct mtlc_device device;
			uint32_t hasUnifiedMemory : 1; // Apple Silicon: prefer Shared storage; Intel discrete uses Managed
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			uint32_t featureLevel;  // D3D_FEATURE_LEVEL
			uint8_t raytracingTier; // major * 10 + minor, 0 => unsupported
		} d3d12;
#endif
	};
};

// Bytes. Local is device memory (VRAM), non-local is system memory visible to the GPU. On unified-memory
// devices everything counts as local.
struct RIMemoryStats_s {
	uint64_t localUsage;
	uint64_t localBudget;
	uint64_t nonLocalUsage;
	uint64_t nonLocalBudget;
	uint64_t allocatorBlockBytes;      // memory the allocator holds from the driver
	uint64_t allocatorAllocationBytes; // part of it handed out to resources
	bool estimated;                    // usage covers only this allocator and the budget is a heuristic
};

struct RIDevice_s {
	struct RIPhysicalAdapter_s physicalAdapter;
	struct RIQueue_s queues[RI_QUEUE_LEN];
	bool accelStructures; // requested and supported, see ri_accel.h
	bool rayQuery;        // shaders can trace them
	union {
#if ( DEVICE_IMPL_VULKAN )
		struct {
			uint32_t occlusionQueryPrecise : 1;
			uint32_t maintenance5Features : 1;
			uint32_t conservaitveRasterTier : 1;
			uint32_t swapchainMutableFormat : 1;
			uint32_t memoryBudget : 1; // VK_EXT_memory_budget enabled: heap budgets are live, not estimates
			uint32_t hostQueryReset : 1;
			uint32_t memoryStatsQueries;
			VkDevice device;
			VmaAllocator vmaAllocator;
		} vk;
#endif
#if ( DEVICE_IMPL_MTL )
		struct {
			struct mtlc_device device;
			struct mtlc_command_queue queues[RI_QUEUE_LEN]; // one MTLCommandQueue per RIQueueType_e slot
			struct mtlc_buffer visibilityBuffer;            // occlusion results of every query pool; nil until the first
			uint32_t visibilityUsed;                        // bytes
			void **accelStructures;                         // stb_ds, every live structure; see RICmdBuildAccelStructure
		} mtl;
#endif
#if ( DEVICE_IMPL_D3D12 )
		struct {
			struct RID3D12Device_s *device;
		} d3d12;
#endif
	};
};

static inline bool IsRIBufferValid( const struct RIBuffer_s *handle )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		return handle && handle->vk.buffer != NULL;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		return handle && !mtlc_buffer_is_nil( handle->mtl.buffer );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return handle && handle->d3d12.buffer != NULL;
	}
#endif
	return false;
}

static inline bool IsRITextureValid( const struct RITexture_s *handle )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		return handle && handle->vk.image != NULL;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		return handle && !mtlc_texture_is_nil( handle->mtl.texture );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return handle && handle->d3d12.texture != NULL;
	}
#endif
	return false;
}

static inline bool IsRITextureViewValid( const struct RITextureView_s *handle )
{
	assert( handle );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) )
		return handle->vk.image != VK_NULL_HANDLE;
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		return !mtlc_texture_is_nil( handle->mtl.texture );
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) )
		return handle->d3d12.view != NULL;
#endif
	return false;
}

static inline bool IsRISamplerValid( const struct RISampler_s *handle )
{
	assert( handle );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) )
		return handle->vk.sampler != VK_NULL_HANDLE;
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		return handle->mtl.sampler != NULL;
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) )
		return handle->d3d12.cpuHandle != 0;
#endif
	return false;
}

#endif
