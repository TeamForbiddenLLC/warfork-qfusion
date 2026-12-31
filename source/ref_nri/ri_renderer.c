#include "ri_renderer.h"

#include "../qcommon/qcommon.h"
#include "stb_ds.h"
#include <qstr.h>

#include "ri_conversion.h"
#include "ri_conversion_mtl.h"
#include "ri_gpu_preset.h"
#include "ri_vk.h"
#include "ri_d3d12.h"
#include "ri_mtl.h"

#include "ri_types.h"

// The single renderer instance. File-scope: the rest of the renderer reaches it only through the
// top-level RI*Renderer functions and the accessors below, never by referencing this object directly.
static struct RIRenderer_s g_renderer;

uint8_t RIActiveBackendApi( void )
{
#if !DEVICE_IMPL_MUTLI
	assert( g_renderer.api == RI_ACTIVE_BACKEND_API );
#endif
	return g_renderer.api;
}

#if ( DEVICE_IMPL_VULKAN )
VkInstance RIGetVkInstance( void )
{
	return g_renderer.vk.instance;
}
#endif

#if ( DEVICE_IMPL_VULKAN )

const static char *DefaultDeviceExtension[] = {
	VK_KHR_SWAPCHAIN_EXTENSION_NAME,
	VK_KHR_MAINTENANCE1_EXTENSION_NAME,
	VK_KHR_SHADER_DRAW_PARAMETERS_EXTENSION_NAME,
	VK_EXT_SHADER_SUBGROUP_BALLOT_EXTENSION_NAME,
	VK_EXT_SHADER_SUBGROUP_VOTE_EXTENSION_NAME,
	VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME,
	VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME,

	VK_KHR_DRAW_INDIRECT_COUNT_EXTENSION_NAME,
	VK_EXT_DEVICE_FAULT_EXTENSION_NAME,
	// Live per-heap usage/budget for RIQueryMemoryStats
	VK_EXT_MEMORY_BUDGET_EXTENSION_NAME,
	// Fragment shader interlock extension to be used for ROV type functionality in Vulkan
	VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME,

	/************************************************************************/
	// AMD Specific Extensions
	/************************************************************************/
	VK_AMD_DRAW_INDIRECT_COUNT_EXTENSION_NAME,
	VK_AMD_SHADER_BALLOT_EXTENSION_NAME,
	VK_AMD_GCN_SHADER_EXTENSION_NAME,
	VK_AMD_BUFFER_MARKER_EXTENSION_NAME,
	VK_AMD_DEVICE_COHERENT_MEMORY_EXTENSION_NAME,
	/************************************************************************/
	// Multi GPU Extensions
	/************************************************************************/
	VK_KHR_DEVICE_GROUP_EXTENSION_NAME,
	/************************************************************************/
	// Bindless & Non Uniform access Extensions
	/************************************************************************/
	VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME,
	VK_KHR_MAINTENANCE3_EXTENSION_NAME,
	// Required by raytracing and the new bindless descriptor API if we use it in future
	VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME,
	/************************************************************************/
	// Shader Atomic Int 64 Extension
	/************************************************************************/
	VK_KHR_SHADER_ATOMIC_INT64_EXTENSION_NAME,
	VK_KHR_SPIRV_1_4_EXTENSION_NAME,
	// Required by VK_KHR_spirv_1_4
	VK_KHR_SHADER_FLOAT_CONTROLS_EXTENSION_NAME,
	/************************************************************************/
	// YCbCr format support
	/************************************************************************/
	// Requirement for VK_KHR_sampler_ycbcr_conversion
	VK_KHR_BIND_MEMORY_2_EXTENSION_NAME,
	VK_KHR_SAMPLER_YCBCR_CONVERSION_EXTENSION_NAME,
	VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME,
	VK_EXT_SAMPLE_LOCATIONS_EXTENSION_NAME,
	/************************************************************************/
	// Dynamic rendering
	/************************************************************************/
	VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME,
	VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME, // Required by VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME
	VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME,	 // Required by VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME
	VK_KHR_MULTIVIEW_EXTENSION_NAME,			 // Required by VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME
												 /************************************************************************/
	// Nsight Aftermath
	/************************************************************************/
	VK_EXT_ASTC_DECODE_MODE_EXTENSION_NAME,
};

void VK_ConfigureBufferQueueFamilies( VkBufferCreateInfo *info, struct RIQueue_s *queues, size_t numQueues, uint32_t *queueFamilies, size_t reservedLen )
{
	uint32_t uniqueQueue = 0;
	size_t queueFamilyIndexCount = 0;
	for( size_t i = 0; i < numQueues; i++ ) {
		if( queues[i].vk.queue ) {
			const uint32_t queueBit = ( 1u << queues[i].vk.queueFamilyIdx );
			if( ( uniqueQueue & queueBit ) == 0 && queueFamilyIndexCount < reservedLen ) {
				queueFamilies[queueFamilyIndexCount++] = queues[i].vk.queueFamilyIdx;
			}
			uniqueQueue |= queueBit;
		}
	}
	info->queueFamilyIndexCount = (uint32_t)queueFamilyIndexCount;
	info->pQueueFamilyIndices = queueFamilies;
	info->sharingMode = ( queueFamilyIndexCount > 1 ) ? VK_SHARING_MODE_CONCURRENT : VK_SHARING_MODE_EXCLUSIVE;
}

void VK_ConfigureImageQueueFamilies( VkImageCreateInfo *info, struct RIQueue_s *queues, size_t numQueues, uint32_t *queueFamilies, size_t reservedLen )
{
	uint32_t uniqueQueue = 0;
	size_t queueFamilyIndexCount = 0;
	for( size_t i = 0; i < numQueues; i++ ) {
		if( queues[i].vk.queue ) {
			const uint32_t queueBit = ( 1u << queues[i].vk.queueFamilyIdx );
			if( ( uniqueQueue & queueBit ) == 0 && queueFamilyIndexCount < reservedLen ) {
				queueFamilies[queueFamilyIndexCount++] = queues[i].vk.queueFamilyIdx;
			}
			uniqueQueue |= queueBit;
		}
	}
	info->queueFamilyIndexCount = (uint32_t)queueFamilyIndexCount;
	info->pQueueFamilyIndices = queueFamilies;
	info->sharingMode = ( queueFamilyIndexCount > 1 ) ? VK_SHARING_MODE_CONCURRENT : VK_SHARING_MODE_EXCLUSIVE;
}

void vk_fillQueueFamilies( struct RIDevice_s *dev, uint32_t *queueFamilies, uint32_t *queueFamiliesIdx, size_t reservedLen )
{
	uint32_t uniqueQueue = 0;
	for( size_t i = 0; i < RI_QUEUE_LEN; i++ ) {
		if( dev->queues[i].vk.queue ) {
			const uint32_t queueBit = ( 1 << dev->queues[i].vk.queueFamilyIdx );
			if( ( uniqueQueue & queueBit ) == 0 ) {
				assert( ( *queueFamiliesIdx ) < reservedLen );
				queueFamilies[( *queueFamiliesIdx )++] = dev->queues[i].vk.queueFamilyIdx;
			}
			uniqueQueue |= queueBit;
		}
	}
}

VkBool32 VKAPI_PTR __VK_DebugUtilsMessenger( VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
											 VkDebugUtilsMessageTypeFlagsEXT messageType,
											 const VkDebugUtilsMessengerCallbackDataEXT *callbackData,
											 void *userData )
{
	switch( messageSeverity ) {
		case VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:
			// assert(callbackData->messageIdNumber ==0xc1c74a9c );
			Com_Printf( "VK ERROR: %s", callbackData->pMessage );
		 // if( callbackData->messageIdNumber != 0xcc9c32be )
		 // 	assert( false );
			break;
		case VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT:
			Com_Printf( "VK WARNING: %s", callbackData->pMessage );
			break;
		default:
			Com_Printf( "VK INFO: %s", callbackData->pMessage );
			break;
	}
	return VK_FALSE;
}

inline static bool __VK_isExtensionNamesSupported( struct QStrSpan extension, const char **extensions, size_t len )
{
	for( size_t i = 0; i < len; i++ ) {
		if( qStrCompare( qCToStrRef( extensions[i] ), extension ) == 0 ) {
			return true;
		}
	}
	return false;
}

inline static bool __VK_isExtensionSupported( const char *targetExt, VkExtensionProperties *properties, size_t numExtensions )
{
	for( size_t i = 0; i < numExtensions; i++ ) {
		if( strcmp( properties[i].extensionName, targetExt ) == 0 ) {
			return true;
		}
	}
	return false;
}

static bool __VK_SupportExtension( VkExtensionProperties *properties, size_t len, struct QStrSpan extension )
{
	for( size_t i = 0; i < len; i++ ) {
		if( qStrCompare( qCToStrRef( ( properties + i )->extensionName ), extension ) == 0 ) {
			return true;
		}
	}
	return false;
}

#endif

int EnumerateRIAdapters( struct RIPhysicalAdapter_s *adapters, uint32_t *numAdapters )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			uint32_t deviceGroupNum = 0;
			if( !VK_WrapResult( vkEnumeratePhysicalDeviceGroups( g_renderer.vk.instance, &deviceGroupNum, NULL ) ) ) {
				return RI_FAIL;
			}

			if( adapters ) {
				VkPhysicalDeviceGroupProperties *physicalDeviceGroupProperties = calloc( deviceGroupNum, sizeof( VkPhysicalDeviceGroupProperties ) );
				for( size_t i = 0; i < deviceGroupNum; i++ ) {
					physicalDeviceGroupProperties[i].sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GROUP_PROPERTIES;
				}
				if( !VK_WrapResult( vkEnumeratePhysicalDeviceGroups( g_renderer.vk.instance, &deviceGroupNum, physicalDeviceGroupProperties ) ) ) {
					free( physicalDeviceGroupProperties );
					return RI_FAIL;
				}
				assert( ( *numAdapters ) >= deviceGroupNum );
				for( size_t i = 0; i < deviceGroupNum; i++ ) {
					struct RIPhysicalAdapter_s *physicalAdapter = &adapters[i];
					memset( physicalAdapter, 0, sizeof( struct RIPhysicalAdapter_s ) );
					physicalAdapter->vk.physicalDevice = physicalDeviceGroupProperties[i].physicalDevices[0];

					uint32_t extensionNum = 0;
					vkEnumerateDeviceExtensionProperties( physicalAdapter->vk.physicalDevice, NULL, &extensionNum, NULL );
					VkExtensionProperties *extensionProperties = malloc( extensionNum * sizeof( VkExtensionProperties ) );
					vkEnumerateDeviceExtensionProperties( physicalAdapter->vk.physicalDevice, NULL, &extensionNum, extensionProperties );

					VkPhysicalDeviceProperties2 properties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
					VkPhysicalDeviceVulkan11Properties props11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES };
					VkPhysicalDeviceVulkan12Properties props12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES };
					VkPhysicalDeviceVulkan13Properties props13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES };
					VkPhysicalDeviceIDProperties deviceIDProperties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
					R_VK_ADD_STRUCT( &properties, &props11 );
					R_VK_ADD_STRUCT( &properties, &props12 );
					R_VK_ADD_STRUCT( &properties, &props13 );
					R_VK_ADD_STRUCT( &properties, &deviceIDProperties );

					VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
					VkPhysicalDeviceVulkan11Features features11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
					VkPhysicalDeviceVulkan12Features features12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
					VkPhysicalDeviceVulkan13Features features13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };

					R_VK_ADD_STRUCT( &features, &features11 );
					R_VK_ADD_STRUCT( &features, &features12 );
					R_VK_ADD_STRUCT( &features, &features13 );

					VkPhysicalDevicePresentIdFeaturesKHR presentIdFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR };
					if( __VK_SupportExtension( extensionProperties, extensionNum, qCToStrRef( VK_KHR_PRESENT_ID_EXTENSION_NAME ) ) ) {
						R_VK_ADD_STRUCT( &features, &presentIdFeatures );
					}

					VkPhysicalDeviceCoherentMemoryFeaturesAMD coherentMemoryFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COHERENT_MEMORY_FEATURES_AMD };
					if( __VK_SupportExtension( extensionProperties, extensionNum, qCToStrRef( VK_AMD_DEVICE_COHERENT_MEMORY_EXTENSION_NAME ) ) ) {
						R_VK_ADD_STRUCT( &features, &coherentMemoryFeatures );
					}

					VkPhysicalDeviceMemoryProperties memoryProperties = { 0 };
					vkGetPhysicalDeviceMemoryProperties( physicalAdapter->vk.physicalDevice, &memoryProperties );
					vkGetPhysicalDeviceProperties2( physicalAdapter->vk.physicalDevice, &properties );
					vkGetPhysicalDeviceFeatures2( physicalAdapter->vk.physicalDevice, &features );

					// Fill desc
					physicalAdapter->luid = *(uint64_t *)&deviceIDProperties.deviceLUID[0];
					physicalAdapter->deviceId = properties.properties.deviceID;
					memcpy( physicalAdapter->name, properties.properties.deviceName, sizeof( properties.properties.deviceName ) );
					assert( sizeof( physicalAdapter->name ) >= sizeof( properties.properties.deviceName ) );
					physicalAdapter->vendor = VendorFromID( properties.properties.vendorID );
					physicalAdapter->vk.apiVersion = properties.properties.apiVersion;
					physicalAdapter->presetLevel = RI_GPU_PRESET_NONE;
					// selected preset
					for( size_t i = 0; i < Q_ARRAY_COUNT( gpuPCPresets ); i++ ) {
						if( gpuPCPresets[i].vendorId == properties.properties.vendorID && gpuPCPresets[i].modelId == properties.properties.deviceID ) {
							physicalAdapter->presetLevel = gpuPCPresets[i].preset;
							break;
						}
					}

					switch( properties.properties.deviceType ) {
						case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
							physicalAdapter->type = RI_ADAPTER_TYPE_INTEGRATED_GPU;
							break;
						case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
							physicalAdapter->type = RI_ADAPTER_TYPE_DISCRETE_GPU;
							break;
						case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
							physicalAdapter->type = RI_ADAPTER_TYPE_VIRTUAL_GPU;
							break;
						case VK_PHYSICAL_DEVICE_TYPE_CPU:
							physicalAdapter->type = RI_ADAPTER_TYPE_CPU;
							break;
						case VK_PHYSICAL_DEVICE_TYPE_OTHER:
						default:
							physicalAdapter->type = RI_ADAPTER_TYPE_OTHER;
							break;
					}

					physicalAdapter->vk.isSwapChainSupported = __VK_SupportExtension( extensionProperties, extensionNum, qCToStrRef( VK_KHR_SWAPCHAIN_EXTENSION_NAME ) );

					physicalAdapter->vk.isPresentIDSupported = presentIdFeatures.presentId > 0;
					physicalAdapter->vk.isBufferDeviceAddressSupported =
						physicalAdapter->vk.apiVersion >= VK_API_VERSION_1_2 || __VK_SupportExtension( extensionProperties, extensionNum, qCToStrRef( VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME ) );
					physicalAdapter->vk.isAMDDeviceCoherentMemorySupported = coherentMemoryFeatures.deviceCoherentMemory;

					const VkPhysicalDeviceLimits *limits = &properties.properties.limits;

					physicalAdapter->viewportMaxNum = limits->maxViewports;
					physicalAdapter->viewportBoundsRange[0] = limits->viewportBoundsRange[0];
					physicalAdapter->viewportBoundsRange[1] = limits->viewportBoundsRange[1];

					physicalAdapter->attachmentMaxDim = Q_MIN( limits->maxFramebufferWidth, limits->maxFramebufferHeight );
					physicalAdapter->attachmentLayerMaxNum = limits->maxFramebufferLayers;
					physicalAdapter->colorAttachmentMaxNum = limits->maxColorAttachments;

					physicalAdapter->colorSampleMaxNum = limits->framebufferColorSampleCounts;
					physicalAdapter->depthSampleMaxNum = limits->framebufferDepthSampleCounts;
					physicalAdapter->stencilSampleMaxNum = limits->framebufferStencilSampleCounts;
					physicalAdapter->zeroAttachmentsSampleMaxNum = limits->framebufferNoAttachmentsSampleCounts;
					physicalAdapter->textureColorSampleMaxNum = limits->sampledImageColorSampleCounts;
					physicalAdapter->textureIntegerSampleMaxNum = limits->sampledImageIntegerSampleCounts;
					physicalAdapter->textureDepthSampleMaxNum = limits->sampledImageDepthSampleCounts;
					physicalAdapter->textureStencilSampleMaxNum = limits->sampledImageStencilSampleCounts;
					physicalAdapter->storageTextureSampleMaxNum = limits->storageImageSampleCounts;

					physicalAdapter->texture1DMaxDim = limits->maxImageDimension1D;
					physicalAdapter->texture2DMaxDim = limits->maxImageDimension2D;
					physicalAdapter->texture3DMaxDim = limits->maxImageDimension3D;
					physicalAdapter->textureArrayLayerMaxNum = limits->maxImageArrayLayers;
					physicalAdapter->typedBufferMaxDim = limits->maxTexelBufferElements;

					for( uint32_t i = 0; i < memoryProperties.memoryHeapCount; i++ ) {
						if( ( memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ) != 0 && physicalAdapter->type != RI_ADAPTER_TYPE_INTEGRATED_GPU )
							physicalAdapter->videoMemorySize += memoryProperties.memoryHeaps[i].size;
						else
							physicalAdapter->systemMemorySize += memoryProperties.memoryHeaps[i].size;
					}

					{
						uint32_t countedHeaps = 0;
						for( uint32_t i = 0; i < memoryProperties.memoryTypeCount; i++ ) {
							const uint32_t uploadHeapFlags = ( VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT );
							const uint32_t heapIndex = memoryProperties.memoryTypes[i].heapIndex;
							if( ( memoryProperties.memoryTypes[i].propertyFlags & uploadHeapFlags ) == uploadHeapFlags && ( countedHeaps & ( 1u << heapIndex ) ) == 0 ) {
								countedHeaps |= ( 1u << heapIndex );
								physicalAdapter->deviceUploadHeapSize += memoryProperties.memoryHeaps[heapIndex].size;
							}
						}
					}

					physicalAdapter->memoryAllocationMaxNum = limits->maxMemoryAllocationCount;
					physicalAdapter->samplerAllocationMaxNum = limits->maxSamplerAllocationCount;
					physicalAdapter->constantBufferMaxRange = limits->maxUniformBufferRange;
					physicalAdapter->storageBufferMaxRange = limits->maxStorageBufferRange;
					physicalAdapter->bufferTextureGranularity = (uint32_t)limits->bufferImageGranularity;
					physicalAdapter->bufferMaxSize = props13.maxBufferSize;

					physicalAdapter->uploadBufferTextureRowAlignment = (uint32_t)limits->optimalBufferCopyRowPitchAlignment;
					physicalAdapter->uploadBufferOffsetAlignment = (uint32_t)limits->optimalBufferCopyOffsetAlignment;
					physicalAdapter->bufferShaderResourceOffsetAlignment = (uint32_t)Q_MAX( limits->minTexelBufferOffsetAlignment, limits->minStorageBufferOffsetAlignment );
					physicalAdapter->constantBufferOffsetAlignment = (uint32_t)limits->minUniformBufferOffsetAlignment;
					// physicalAdapter->shaderBindingTableAlignment = rayTracingProps.shaderGroupBaseAlignment;

					physicalAdapter->pipelineLayoutDescriptorSetMaxNum = limits->maxBoundDescriptorSets;
					physicalAdapter->pipelineLayoutRootConstantMaxSize = limits->maxPushConstantsSize;
					// physicalAdapter->pipelineLayoutRootDescriptorMaxNum = pushDescriptorProps.maxPushDescriptors;

					physicalAdapter->perStageDescriptorSamplerMaxNum = limits->maxPerStageDescriptorSamplers;
					physicalAdapter->perStageDescriptorConstantBufferMaxNum = limits->maxPerStageDescriptorUniformBuffers;
					physicalAdapter->perStageDescriptorStorageBufferMaxNum = limits->maxPerStageDescriptorStorageBuffers;
					physicalAdapter->perStageDescriptorTextureMaxNum = limits->maxPerStageDescriptorSampledImages;
					physicalAdapter->perStageDescriptorStorageTextureMaxNum = limits->maxPerStageDescriptorStorageImages;
					physicalAdapter->perStageResourceMaxNum = limits->maxPerStageResources;

					physicalAdapter->descriptorSetSamplerMaxNum = limits->maxDescriptorSetSamplers;
					physicalAdapter->descriptorSetConstantBufferMaxNum = limits->maxDescriptorSetUniformBuffers;
					physicalAdapter->descriptorSetStorageBufferMaxNum = limits->maxDescriptorSetStorageBuffers;
					physicalAdapter->descriptorSetTextureMaxNum = limits->maxDescriptorSetSampledImages;
					physicalAdapter->descriptorSetStorageTextureMaxNum = limits->maxDescriptorSetStorageImages;

					physicalAdapter->vertexShaderAttributeMaxNum = limits->maxVertexInputAttributes;
					physicalAdapter->vertexShaderStreamMaxNum = limits->maxVertexInputBindings;
					physicalAdapter->vertexShaderOutputComponentMaxNum = limits->maxVertexOutputComponents;

					physicalAdapter->tessControlShaderGenerationMaxLevel = (float)limits->maxTessellationGenerationLevel;
					physicalAdapter->tessControlShaderPatchPointMaxNum = limits->maxTessellationPatchSize;
					physicalAdapter->tessControlShaderPerVertexInputComponentMaxNum = limits->maxTessellationControlPerVertexInputComponents;
					physicalAdapter->tessControlShaderPerVertexOutputComponentMaxNum = limits->maxTessellationControlPerVertexOutputComponents;
					physicalAdapter->tessControlShaderPerPatchOutputComponentMaxNum = limits->maxTessellationControlPerPatchOutputComponents;
					physicalAdapter->tessControlShaderTotalOutputComponentMaxNum = limits->maxTessellationControlTotalOutputComponents;
					physicalAdapter->tessEvaluationShaderInputComponentMaxNum = limits->maxTessellationEvaluationInputComponents;
					physicalAdapter->tessEvaluationShaderOutputComponentMaxNum = limits->maxTessellationEvaluationOutputComponents;

					physicalAdapter->geometryShaderInvocationMaxNum = limits->maxGeometryShaderInvocations;
					physicalAdapter->geometryShaderInputComponentMaxNum = limits->maxGeometryInputComponents;
					physicalAdapter->geometryShaderOutputComponentMaxNum = limits->maxGeometryOutputComponents;
					physicalAdapter->geometryShaderOutputVertexMaxNum = limits->maxGeometryOutputVertices;
					physicalAdapter->geometryShaderTotalOutputComponentMaxNum = limits->maxGeometryTotalOutputComponents;

					physicalAdapter->fragmentShaderInputComponentMaxNum = limits->maxFragmentInputComponents;
					physicalAdapter->fragmentShaderOutputAttachmentMaxNum = limits->maxFragmentOutputAttachments;
					physicalAdapter->fragmentShaderDualSourceAttachmentMaxNum = limits->maxFragmentDualSrcAttachments;

					physicalAdapter->computeShaderSharedMemoryMaxSize = limits->maxComputeSharedMemorySize;
					physicalAdapter->computeShaderWorkGroupMaxNum[0] = limits->maxComputeWorkGroupCount[0];
					physicalAdapter->computeShaderWorkGroupMaxNum[1] = limits->maxComputeWorkGroupCount[1];
					physicalAdapter->computeShaderWorkGroupMaxNum[2] = limits->maxComputeWorkGroupCount[2];
					physicalAdapter->computeShaderWorkGroupInvocationMaxNum = limits->maxComputeWorkGroupInvocations;
					physicalAdapter->computeShaderWorkGroupMaxDim[0] = limits->maxComputeWorkGroupSize[0];
					physicalAdapter->computeShaderWorkGroupMaxDim[1] = limits->maxComputeWorkGroupSize[1];
					physicalAdapter->computeShaderWorkGroupMaxDim[2] = limits->maxComputeWorkGroupSize[2];

					// physicalAdapter->rayTracingShaderGroupIdentifierSize = rayTracingProps.shaderGroupHandleSize;
					// physicalAdapter->rayTracingShaderTableMaxStride = rayTracingProps.maxShaderGroupStride;
					// physicalAdapter->rayTracingShaderRecursionMaxDepth = rayTracingProps.maxRayRecursionDepth;
					// physicalAdapter->rayTracingGeometryObjectMaxNum = (uint32_t)accelerationStructureProps.maxGeometryCount;

					// physicalAdapter->meshControlSharedMemoryMaxSize = meshShaderProps.maxTaskSharedMemorySize;
					// physicalAdapter->meshControlWorkGroupInvocationMaxNum = meshShaderProps.maxTaskWorkGroupInvocations;
					// physicalAdapter->meshControlPayloadMaxSize = meshShaderProps.maxTaskPayloadSize;
					// physicalAdapter->meshEvaluationOutputVerticesMaxNum = meshShaderProps.maxMeshOutputVertices;
					// physicalAdapter->meshEvaluationOutputPrimitiveMaxNum = meshShaderProps.maxMeshOutputPrimitives;
					// physicalAdapter->meshEvaluationOutputComponentMaxNum = meshShaderProps.maxMeshOutputComponents;
					// physicalAdapter->meshEvaluationSharedMemoryMaxSize = meshShaderProps.maxMeshSharedMemorySize;
					// physicalAdapter->meshEvaluationWorkGroupInvocationMaxNum = meshShaderProps.maxMeshWorkGroupInvocations;

					physicalAdapter->viewportPrecisionBits = limits->viewportSubPixelBits;
					physicalAdapter->subPixelPrecisionBits = limits->subPixelPrecisionBits;
					physicalAdapter->subTexelPrecisionBits = limits->subTexelPrecisionBits;
					physicalAdapter->mipmapPrecisionBits = limits->mipmapPrecisionBits;

					physicalAdapter->timestampFrequencyHz = (uint64_t)( 1e9 / (double)limits->timestampPeriod + 0.5 );
					physicalAdapter->drawIndirectMaxNum = limits->maxDrawIndirectCount;
					physicalAdapter->samplerLodBiasMin = -limits->maxSamplerLodBias;
					physicalAdapter->samplerLodBiasMax = limits->maxSamplerLodBias;
					physicalAdapter->samplerAnisotropyMax = features.features.samplerAnisotropy ? limits->maxSamplerAnisotropy : 1.0f;
					physicalAdapter->texelOffsetMin = limits->minTexelOffset;
					physicalAdapter->texelOffsetMax = limits->maxTexelOffset;
					physicalAdapter->texelGatherOffsetMin = limits->minTexelGatherOffset;
					physicalAdapter->texelGatherOffsetMax = limits->maxTexelGatherOffset;
					physicalAdapter->clipDistanceMaxNum = limits->maxClipDistances;
					physicalAdapter->cullDistanceMaxNum = limits->maxCullDistances;
					physicalAdapter->combinedClipAndCullDistanceMaxNum = limits->maxCombinedClipAndCullDistances;
					// physicalAdapter->shadingRateAttachmentTileSize = (uint8_t)shadingRateProps.minFragmentShadingRateAttachmentTexelSize.width;

					// Based on https://docs.vulkan.org/guide/latest/hlsl.html#_shader_model_coverage // TODO: code below needs to be improved
					// physicalAdapter->shaderModel = 51;
					// if (physicalAdapter->isShaderNativeI64Supported)
					//    physicalAdapter->shaderModel = 60;
					// if (features11.multiview)
					//    physicalAdapter->shaderModel = 61;
					// if (physicalAdapter->isShaderNativeF16Supported || physicalAdapter->isShaderNativeI16Supported)
					//    physicalAdapter->shaderModel = 62;
					// if (physicalAdapter->isRayTracingSupported)
					//    physicalAdapter->shaderModel = 63;
					// if (physicalAdapter->shadingRateTier >= 2)
					//    physicalAdapter->shaderModel = 64;
					// if (physicalAdapter->isMeshShaderSupported || physicalAdapter->rayTracingTier >= 2)
					//    physicalAdapter->shaderModel = 65;
					// if (physicalAdapter->isShaderAtomicsI64Supported)
					//    physicalAdapter->shaderModel = 66;
					// if (features.features.shaderStorageImageMultisample)
					//    physicalAdapter->shaderModel = 67;

					// if (physicalAdapter->conservativeRasterTier) {
					//     if (conservativeRasterProps.primitiveOverestimationSize < 1.0f / 2.0f && conservativeRasterProps.degenerateTrianglesRasterized)
					//         physicalAdapter->conservativeRasterTier = 2;
					//     if (conservativeRasterProps.primitiveOverestimationSize <= 1.0 / 256.0f && conservativeRasterProps.degenerateTrianglesRasterized)
					//         physicalAdapter->conservativeRasterTier = 3;
					// }

					// if (physicalAdapter->sampleLocationsTier) {
					//     if (sampleLocationsProps.variableSampleLocations) // TODO: it's weird...
					//         physicalAdapter->sampleLocationsTier = 2;
					// }

					// if (physicalAdapter->rayTracingTier) {
					//     if (rayTracingPipelineFeatures.rayTracingPipelineTraceRaysIndirect && rayQueryFeatures.rayQuery)
					//         physicalAdapter->rayTracingTier = 2;
					// }

					// if (physicalAdapter->shadingRateTier) {
					//     physicalAdapter->isAdditionalShadingRatesSupported = shadingRateProps.maxFragmentSize.height > 2 || shadingRateProps.maxFragmentSize.width > 2;
					//     if (shadingRateFeatures.primitiveFragmentShadingRate && shadingRateFeatures.attachmentFragmentShadingRate)
					//         physicalAdapter->shadingRateTier = 2;
					// }

					physicalAdapter->bindlessTier = features12.descriptorIndexing ? 1 : 0;

					physicalAdapter->isTextureFilterMinMaxSupported = features12.samplerFilterMinmax;
					physicalAdapter->isLogicFuncSupported = features.features.logicOp;
					physicalAdapter->isDepthBoundsTestSupported = features.features.depthBounds;
					physicalAdapter->isDrawIndirectCountSupported = features12.drawIndirectCount;
					physicalAdapter->isIndependentFrontAndBackStencilReferenceAndMasksSupported = true;
					// physicalAdapter->isLineSmoothingSupported = lineRasterizationFeatures.smoothLines;
					physicalAdapter->isCopyQueueTimestampSupported = limits->timestampComputeAndGraphics;
					// physicalAdapter->isMeshShaderPipelineStatsSupported = meshShaderFeatures.meshShaderQueries == VK_TRUE;
					physicalAdapter->isEnchancedBarrierSupported = true;
					physicalAdapter->isMemoryTier2Supported = true; // TODO: seems to be the best match
					physicalAdapter->isDynamicDepthBiasSupported = true;
					physicalAdapter->isViewportOriginBottomLeftSupported = true;
					physicalAdapter->isRegionResolveSupported = true;

					physicalAdapter->isShaderNativeI16Supported = features.features.shaderInt16;
					physicalAdapter->isShaderNativeF16Supported = features12.shaderFloat16;
					physicalAdapter->isShaderNativeI32Supported = true;
					physicalAdapter->isShaderNativeF32Supported = true;
					physicalAdapter->isShaderNativeI64Supported = features.features.shaderInt64;
					physicalAdapter->isShaderNativeF64Supported = features.features.shaderFloat64;
					// physicalAdapter->isShaderAtomicsF16Supported = (shaderAtomicFloat2Features.shaderBufferFloat16Atomics || shaderAtomicFloat2Features.shaderSharedFloat16Atomics) ? true : false;
					physicalAdapter->isShaderAtomicsI32Supported = true;
					// physicalAdapter->isShaderAtomicsF32Supported = (shaderAtomicFloatFeatures.shaderBufferFloat32Atomics || shaderAtomicFloatFeatures.shaderSharedFloat32Atomics) ? true : false;
					physicalAdapter->isShaderAtomicsI64Supported = ( features12.shaderBufferInt64Atomics || features12.shaderSharedInt64Atomics ) ? true : false;
					// physicalAdapter->isShaderAtomicsF64Supported = (shaderAtomicFloatFeatures.shaderBufferFloat64Atomics || shaderAtomicFloatFeatures.shaderSharedFloat64Atomics) ? true : false;

					free( extensionProperties );
				}
				free( physicalDeviceGroupProperties );
			} else {
				( *numAdapters ) = deviceGroupNum;
			}
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			// Metal exposes a single logical device (the system default). Report one adapter; when queried
			// for capacity only (adapters == NULL) just hand back the count.
			if( adapters == NULL ) {
				*numAdapters = 1;
				return RI_SUCCESS;
			}
			assert( *numAdapters >= 1 );
			struct RIPhysicalAdapter_s *physicalAdapter = &adapters[0];
			memset( physicalAdapter, 0, sizeof( struct RIPhysicalAdapter_s ) );

			struct mtlc_device device = mtlc_create_system_default_device();
			if( mtlc_device_is_nil( device ) ) {
				Com_Printf( "RI: no Metal system default device\n" );
				return RI_FAIL;
			}
			physicalAdapter->mtl.device = device;
			// Not cosmetic: this decides whether InitRIBuffer allocates Shared or Managed, and therefore
			// whether a CPU write has to be published with didModifyRange:. Metal asserts if that is called on
			// a Shared buffer, and silently drops the write if it is skipped on a Managed one, so both
			// directions of getting this wrong are real.
			physicalAdapter->mtl.hasUnifiedMemory = mtlc_device_has_unified_memory( device ) ? 1 : 0;

			// Copy alignments. Metal's direct upload (replaceRegion / CPU memcpy) has no staging row/offset
			// requirement, so 1. Buffer offsets bound via setBuffer:offset: must be aligned; 256 is safe across
			// Apple GPUs. Leaving these 0 (memset default) collapses Q_ALIGN_TO to 0 -> zero-sized staging.
			physicalAdapter->uploadBufferTextureRowAlignment = 1;
			physicalAdapter->uploadBufferOffsetAlignment = 1;
			physicalAdapter->bufferShaderResourceOffsetAlignment = 256;
			physicalAdapter->constantBufferOffsetAlignment = 256;

			const char *name = ns_string_utf8( mtlc_device_name( device ) );
			if( name )
				Q_strncpyz( physicalAdapter->name, name, sizeof( physicalAdapter->name ) );
			physicalAdapter->type = mtlc_device_is_low_power( device ) ? RI_ADAPTER_TYPE_INTEGRATED_GPU : RI_ADAPTER_TYPE_DISCRETE_GPU;
			physicalAdapter->vendor = RI_UNKNOWN;
			physicalAdapter->presetLevel = RI_GPU_PRESET_HIGH;

			*numAdapters = 1;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_EnumerateAdapters( adapters, numAdapters );
	}
#endif
	return RI_SUCCESS;
}

#if ( DEVICE_IMPL_VULKAN )
static inline VkDeviceQueueCreateInfo *__VK_findQueueCreateInfo( VkDeviceQueueCreateInfo *queues, size_t numQueues, uint32_t queueIndex )
{
	for( size_t i = 0; i < numQueues; i++ ) {
		if( queues[i].queueFamilyIndex == queueIndex ) {
			return queues + i;
		}
	}
	return NULL;
}
#endif

int InitRIDevice( struct RIDeviceDesc_s *init, struct RIDevice_s *device )
{
	assert( device );
	assert( init->physicalAdapter );
	memset( device, 0, sizeof( struct RIDevice_s ) );

	enum RIResult_e riResult = RI_SUCCESS;
	struct RIPhysicalAdapter_s *physicalAdapter = init->physicalAdapter;

	device->physicalAdapter = *init->physicalAdapter;

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			const char **enabledExtensionNames = NULL;

			uint32_t extensionNum = 0;
			vkEnumerateDeviceExtensionProperties( physicalAdapter->vk.physicalDevice, NULL, &extensionNum, NULL );
			VkExtensionProperties *extensionProperties = malloc( extensionNum * sizeof( VkExtensionProperties ) );
			vkEnumerateDeviceExtensionProperties( physicalAdapter->vk.physicalDevice, NULL, &extensionNum, extensionProperties );

			for( size_t idx = 0; idx < Q_ARRAY_COUNT( DefaultDeviceExtension ); idx++ ) {
				if( __VK_SupportExtension( extensionProperties, extensionNum, qCToStrRef( DefaultDeviceExtension[idx] ) ) ) {
					Com_Printf( "Enabled Extension: %s", DefaultDeviceExtension[idx] );
					arrpush( enabledExtensionNames, DefaultDeviceExtension[idx] );
				}
			}

			if( init->enableAccelStructures && __VK_SupportExtension( extensionProperties, extensionNum, qCToStrRef( VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME ) ) &&
				__VK_SupportExtension( extensionProperties, extensionNum, qCToStrRef( VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME ) ) ) {
				arrpush( enabledExtensionNames, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME );
				arrpush( enabledExtensionNames, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME );
				if( __VK_SupportExtension( extensionProperties, extensionNum, qCToStrRef( VK_KHR_RAY_QUERY_EXTENSION_NAME ) ) )
					arrpush( enabledExtensionNames, VK_KHR_RAY_QUERY_EXTENSION_NAME );
			}

			for( size_t i = 0; i < extensionNum; i++ ) {
				Com_Printf( "VK Extension %s - %lu", extensionProperties[i].extensionName, extensionProperties[i].specVersion );
			}

			uint32_t familyNum = 0;
			vkGetPhysicalDeviceQueueFamilyProperties( init->physicalAdapter->vk.physicalDevice, &familyNum, NULL );

			VkQueueFamilyProperties *queueFamilyProps = malloc( ( familyNum * sizeof( VkQueueFamilyProperties ) ) );
			vkGetPhysicalDeviceQueueFamilyProperties( init->physicalAdapter->vk.physicalDevice, &familyNum, queueFamilyProps );

			VkDeviceQueueCreateInfo deviceQueueCreateInfo[8] = { 0 };
			VkDeviceCreateInfo deviceCreateInfo = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
			deviceCreateInfo.pQueueCreateInfos = deviceQueueCreateInfo;
			const float priorities[] = { 1.0f, 0.9f, 0.8f, 0.7f, 0.6f, 0.5f };

			{
				struct QStr str = { 0 };
				uint8_t numFeatures = 0;
				struct QStrSpan queueFeatures[9];
				for( size_t i = 0; i < familyNum; i++ ) {
					qStrSetLen( &str, 0 );
					numFeatures = 0;
					if( queueFamilyProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT )
						queueFeatures[numFeatures++] = qCToStrRef( "VK_QUEUE_GRAPHICS_BIT" );
					if( queueFamilyProps[i].queueFlags & VK_QUEUE_COMPUTE_BIT )
						queueFeatures[numFeatures++] = qCToStrRef( "VK_QUEUE_COMPUTE_BIT" );
					if( queueFamilyProps[i].queueFlags & VK_QUEUE_TRANSFER_BIT )
						queueFeatures[numFeatures++] = qCToStrRef( "VK_QUEUE_TRANSFER_BIT" );
					if( queueFamilyProps[i].queueFlags & VK_QUEUE_SPARSE_BINDING_BIT )
						queueFeatures[numFeatures++] = qCToStrRef( "VK_QUEUE_SPARSE_BINDING_BIT" );
					if( queueFamilyProps[i].queueFlags & VK_QUEUE_PROTECTED_BIT )
						queueFeatures[numFeatures++] = qCToStrRef( "VK_QUEUE_PROTECTED_BIT" );
					if( queueFamilyProps[i].queueFlags & VK_QUEUE_VIDEO_DECODE_BIT_KHR )
						queueFeatures[numFeatures++] = qCToStrRef( "VK_QUEUE_VIDEO_DECODE_BIT_KHR" );
					if( queueFamilyProps[i].queueFlags & VK_QUEUE_VIDEO_ENCODE_BIT_KHR )
						queueFeatures[numFeatures++] = qCToStrRef( "VK_QUEUE_VIDEO_ENCODE_BIT_KHR" );
					if( queueFamilyProps[i].queueFlags & VK_QUEUE_OPTICAL_FLOW_BIT_NV )
						queueFeatures[numFeatures++] = qCToStrRef( "VK_QUEUE_OPTICAL_FLOW_BIT_NV" );
					qstrcatprintf( &str, "VK Queue - %lu: ", i );
					qstrcatjoin( &str, queueFeatures, numFeatures, qCToStrRef( "," ) );
					Com_Printf( "%.*s", str.len, str.buf );
				}
				qStrFree( &str );
			}

			struct {
				uint32_t requiredBits;
				uint8_t queueType;
			} configureQueue[] = {
				{ VK_QUEUE_GRAPHICS_BIT, RI_QUEUE_GRAPHICS },
				{ VK_QUEUE_COMPUTE_BIT, RI_QUEUE_COMPUTE },
				{ VK_QUEUE_TRANSFER_BIT, RI_QUEUE_COPY },
			};
			for( uint32_t configureIdx = 0; configureIdx < Q_ARRAY_COUNT( configureQueue ); configureIdx++ ) {
				// bool found = false;
				const uint32_t requiredBits = configureQueue[configureIdx].requiredBits;

				uint32_t minQueueFlag = UINT32_MAX;
				uint32_t bestQueueFamilyIdx = 0;
				for( size_t familyIdx = 0; familyIdx < familyNum; familyIdx++ ) {
					// for the graphics queue we select the first avaliable
					if( configureQueue[configureIdx].queueType == RI_QUEUE_GRAPHICS && ( configureQueue[configureIdx].requiredBits & queueFamilyProps[familyIdx].queueFlags ) > 0 ) {
						bestQueueFamilyIdx = familyIdx;
						break;
					}
					VkDeviceQueueCreateInfo *createInfo = __VK_findQueueCreateInfo( deviceQueueCreateInfo, deviceCreateInfo.queueCreateInfoCount, familyIdx );
					if( queueFamilyProps[familyIdx].queueCount == 0 ) {
						continue;
					}

					const uint32_t matchingQueueFlags = ( queueFamilyProps[familyIdx].queueFlags & requiredBits );
					// Example: Required flag is VK_QUEUE_TRANSFER_BIT and the queue family has only VK_QUEUE_TRANSFER_BIT set
					if( matchingQueueFlags && ( ( queueFamilyProps[familyIdx].queueFlags & ~requiredBits ) == 0 ) &&
						( queueFamilyProps[familyIdx].queueCount - ( createInfo ? createInfo->queueCount : 0 ) ) > 0 ) {
						bestQueueFamilyIdx = familyIdx;
						break;
					}

					// Queue family 1 has VK_QUEUE_TRANSFER_BIT | VK_QUEUE_COMPUTE_BIT
					// Queue family 2 has VK_QUEUE_TRANSFER_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_SPARSE_BINDING_BIT
					// Since 1 has less flags, we choose queue family 1
					if( matchingQueueFlags && ( ( queueFamilyProps[familyIdx].queueFlags - matchingQueueFlags ) < minQueueFlag ) ) {
						bestQueueFamilyIdx = familyIdx;
						minQueueFlag = ( queueFamilyProps[familyIdx].queueFlags - matchingQueueFlags );
					}
				}

				VkDeviceQueueCreateInfo *createInfo = __VK_findQueueCreateInfo( deviceQueueCreateInfo, deviceCreateInfo.queueCreateInfoCount, bestQueueFamilyIdx );
				if( createInfo == NULL ) {
					assert( deviceCreateInfo.queueCreateInfoCount < Q_ARRAY_COUNT( deviceQueueCreateInfo ) );
					createInfo = &deviceQueueCreateInfo[deviceCreateInfo.queueCreateInfoCount++];
				}
				createInfo->queueFamilyIndex = bestQueueFamilyIdx;
				createInfo->pQueuePriorities = priorities;
				createInfo->sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;

				struct RIQueue_s *queue = &device->queues[configureQueue[configureIdx].queueType];
				if( createInfo->queueCount >= queueFamilyProps[createInfo->queueFamilyIndex].queueCount ) {
					struct RIQueue_s *dupQueue = NULL;
					minQueueFlag = UINT32_MAX;
					for( size_t i = 0; i < Q_ARRAY_COUNT( device->queues ); i++ ) {
						const uint32_t matchingQueueFlags = ( device->queues[i].vk.queueFlags & requiredBits );
						if( matchingQueueFlags && ( ( device->queues[i].vk.queueFlags & ~requiredBits ) == 0 ) ) {
							dupQueue = &device->queues[i];
							break;
						}

						if( matchingQueueFlags && ( ( device->queues[i].vk.queueFlags - matchingQueueFlags ) < minQueueFlag ) ) {
							minQueueFlag = ( device->queues[i].vk.queueFlags - matchingQueueFlags );
							dupQueue = &device->queues[i];
						}
					}
					if( dupQueue ) {
						device->queues[configureQueue[configureIdx].queueType] = *dupQueue;
					}
				} else {
					queue->vk.queueFlags = queueFamilyProps[createInfo->queueFamilyIndex].queueFlags;
					queue->vk.slotIdx = createInfo->queueCount++;
					queue->vk.queueFamilyIdx = createInfo->queueFamilyIndex;
				}
			}

			VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };

			VkPhysicalDeviceVulkan11Features features11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
			R_VK_ADD_STRUCT( &features, &features11 );

			VkPhysicalDeviceVulkan12Features features12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
			R_VK_ADD_STRUCT( &features, &features12 );

			VkPhysicalDeviceVulkan13Features features13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
			if( g_renderer.vk.apiVersion >= VK_API_VERSION_1_3 && physicalAdapter->vk.apiVersion >= VK_API_VERSION_1_3 ) {
				R_VK_ADD_STRUCT( &features, &features13 );
			}

			// VMA's AMD_DEVICE_COHERENT_MEMORY flag requires the deviceCoherentMemory feature to be enabled,
			// not just the extension.
			VkPhysicalDeviceCoherentMemoryFeaturesAMD coherentMemoryFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COHERENT_MEMORY_FEATURES_AMD };
			if( __VK_isExtensionNamesSupported( qCToStrRef( VK_AMD_DEVICE_COHERENT_MEMORY_EXTENSION_NAME ), enabledExtensionNames, arrlen( enabledExtensionNames ) ) ) {
				R_VK_ADD_STRUCT( &features, &coherentMemoryFeatures );
			}

			VkPhysicalDeviceMaintenance5FeaturesKHR maintenance5Features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR };
			if( __VK_isExtensionNamesSupported( qCToStrRef( VK_KHR_MAINTENANCE_5_EXTENSION_NAME ), enabledExtensionNames, arrlen( enabledExtensionNames ) ) ) {
				R_VK_ADD_STRUCT( &features, &maintenance5Features );
				device->vk.maintenance5Features = true;
			}

			VkPhysicalDevicePresentIdFeaturesKHR presentIdFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR };
			if( __VK_isExtensionNamesSupported( qCToStrRef( VK_KHR_PRESENT_ID_EXTENSION_NAME ), enabledExtensionNames, arrlen( enabledExtensionNames ) ) ) {
				R_VK_ADD_STRUCT( &features, &presentIdFeatures );
			}

			VkPhysicalDevicePresentWaitFeaturesKHR presentWaitFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR };
			if( __VK_isExtensionNamesSupported( qCToStrRef( VK_KHR_PRESENT_WAIT_EXTENSION_NAME ), enabledExtensionNames, arrlen( enabledExtensionNames ) ) ) {
				R_VK_ADD_STRUCT( &features, &presentWaitFeatures );
			}

			VkPhysicalDeviceLineRasterizationFeaturesKHR lineRasterizationFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_KHR };
			if( __VK_isExtensionNamesSupported( qCToStrRef( VK_KHR_LINE_RASTERIZATION_EXTENSION_NAME ), enabledExtensionNames, arrlen( enabledExtensionNames ) ) ) {
				R_VK_ADD_STRUCT( &features, &lineRasterizationFeatures );
			}

			VkPhysicalDeviceAccelerationStructureFeaturesKHR accelFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
			if( __VK_isExtensionNamesSupported( qCToStrRef( VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME ), enabledExtensionNames, arrlen( enabledExtensionNames ) ) ) {
				R_VK_ADD_STRUCT( &features, &accelFeatures );
			}

			VkPhysicalDeviceRayQueryFeaturesKHR rayQueryFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
			if( __VK_isExtensionNamesSupported( qCToStrRef( VK_KHR_RAY_QUERY_EXTENSION_NAME ), enabledExtensionNames, arrlen( enabledExtensionNames ) ) ) {
				R_VK_ADD_STRUCT( &features, &rayQueryFeatures );
			}

			vkGetPhysicalDeviceFeatures2( physicalAdapter->vk.physicalDevice, &features );
			device->vk.occlusionQueryPrecise = features.features.occlusionQueryPrecise;
			device->accelStructures = accelFeatures.accelerationStructure && features12.bufferDeviceAddress;
			device->rayQuery = device->accelStructures && rayQueryFeatures.rayQuery;
			if( device->accelStructures ) {
				VkPhysicalDeviceAccelerationStructurePropertiesKHR accelProps = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
				VkPhysicalDeviceProperties2 properties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &accelProps };
				vkGetPhysicalDeviceProperties2( physicalAdapter->vk.physicalDevice, &properties );
				device->physicalAdapter.scratchBufferOffsetAlignment = accelProps.minAccelerationStructureScratchOffsetAlignment;
			}
			device->physicalAdapter.vk.isAMDDeviceCoherentMemorySupported = coherentMemoryFeatures.deviceCoherentMemory;
			device->vk.hostQueryReset = features12.hostQueryReset;

			// Timeline semaphores are mandatory on any Vulkan 1.2+ device (and are enabled wholesale via
			// the feature chain above); the frame timeline + GPU profiler now depend on them. Guard
			// defensively so an unexpected driver reports cleanly instead of failing later at submit.
			if( !features12.timelineSemaphore ) {
				Com_Printf( "VK ERROR: device lacks timelineSemaphore (Vulkan 1.2 feature)\n" );
				riResult = RI_INCOMPLETE_DEVICE;
				goto vk_done;
			}

			deviceCreateInfo.pNext = &features;
			deviceCreateInfo.pQueueCreateInfos = deviceQueueCreateInfo;
			deviceCreateInfo.enabledExtensionCount = (uint32_t)arrlen( enabledExtensionNames );
			deviceCreateInfo.ppEnabledExtensionNames = enabledExtensionNames;

			VkResult result = vkCreateDevice( physicalAdapter->vk.physicalDevice, &deviceCreateInfo, NULL, &device->vk.device );
			if( !VK_WrapResult( result ) ) {
				riResult = RI_FAIL;
				goto vk_done;
			}
			volkLoadDevice( device->vk.device );

			// the request size
			for( size_t q = 0; q < Q_ARRAY_COUNT( device->queues ); q++ ) {
				// the queue
				if( device->queues[q].vk.queueFlags == 0 )
					continue;
				vkGetDeviceQueue( device->vk.device, device->queues[q].vk.queueFamilyIdx, device->queues[q].vk.slotIdx, &device->queues[q].vk.queue );
			}

			{
				VmaVulkanFunctions vulkanFunctions = { 0 };
				vulkanFunctions.vkGetPhysicalDeviceProperties = vkGetPhysicalDeviceProperties;
				vulkanFunctions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
				vulkanFunctions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
				vulkanFunctions.vkGetPhysicalDeviceProperties = vkGetPhysicalDeviceProperties;
				vulkanFunctions.vkGetPhysicalDeviceMemoryProperties = vkGetPhysicalDeviceMemoryProperties;
				vulkanFunctions.vkAllocateMemory = vkAllocateMemory;
				vulkanFunctions.vkFreeMemory = vkFreeMemory;
				vulkanFunctions.vkMapMemory = vkMapMemory;
				vulkanFunctions.vkUnmapMemory = vkUnmapMemory;
				vulkanFunctions.vkFlushMappedMemoryRanges = vkFlushMappedMemoryRanges;
				vulkanFunctions.vkInvalidateMappedMemoryRanges = vkInvalidateMappedMemoryRanges;
				vulkanFunctions.vkBindBufferMemory = vkBindBufferMemory;
				vulkanFunctions.vkBindImageMemory = vkBindImageMemory;
				vulkanFunctions.vkGetBufferMemoryRequirements = vkGetBufferMemoryRequirements;
				vulkanFunctions.vkGetImageMemoryRequirements = vkGetImageMemoryRequirements;
				vulkanFunctions.vkCreateBuffer = vkCreateBuffer;
				vulkanFunctions.vkDestroyBuffer = vkDestroyBuffer;
				vulkanFunctions.vkCreateImage = vkCreateImage;
				vulkanFunctions.vkDestroyImage = vkDestroyImage;
				vulkanFunctions.vkCmdCopyBuffer = vkCmdCopyBuffer;
				/// Fetch "vkGetBufferMemoryRequirements2" on Vulkan >= 1.1, fetch "vkGetBufferMemoryRequirements2KHR" when using VK_KHR_dedicated_allocation extension.
				vulkanFunctions.vkGetBufferMemoryRequirements2KHR = vkGetBufferMemoryRequirements2KHR;
				/// Fetch "vkGetImageMemoryRequirements2" on Vulkan >= 1.1, fetch "vkGetImageMemoryRequirements2KHR" when using VK_KHR_dedicated_allocation extension.
				vulkanFunctions.vkGetImageMemoryRequirements2KHR = vkGetImageMemoryRequirements2KHR;
				/// Fetch "vkBindBufferMemory2" on Vulkan >= 1.1, fetch "vkBindBufferMemory2KHR" when using VK_KHR_bind_memory2 extension.
				vulkanFunctions.vkBindBufferMemory2KHR = vkBindBufferMemory2KHR;
				/// Fetch "vkBindImageMemory2" on Vulkan >= 1.1, fetch "vkBindImageMemory2KHR" when using VK_KHR_bind_memory2 extension.
				vulkanFunctions.vkBindImageMemory2KHR = vkBindImageMemory2KHR;
				/// Fetch from "vkGetPhysicalDeviceMemoryProperties2" on Vulkan >= 1.1, but you can also fetch it from "vkGetPhysicalDeviceMemoryProperties2KHR" if you enabled extension
				/// VK_KHR_get_physical_device_properties2.
				vulkanFunctions.vkGetPhysicalDeviceMemoryProperties2KHR = vkGetPhysicalDeviceMemoryProperties2KHR;
				/// Fetch from "vkGetDeviceBufferMemoryRequirements" on Vulkan >= 1.3, but you can also fetch it from "vkGetDeviceBufferMemoryRequirementsKHR" if you enabled extension VK_KHR_maintenance4.
				vulkanFunctions.vkGetDeviceBufferMemoryRequirements = vkGetDeviceBufferMemoryRequirements;
				/// Fetch from "vkGetDeviceImageMemoryRequirements" on Vulkan >= 1.3, but you can also fetch it from "vkGetDeviceImageMemoryRequirementsKHR" if you enabled extension VK_KHR_maintenance4.
				vulkanFunctions.vkGetDeviceImageMemoryRequirements = vkGetDeviceImageMemoryRequirements;

				VmaAllocatorCreateInfo createInfo = { 0 };
				createInfo.physicalDevice = device->physicalAdapter.vk.physicalDevice;
				createInfo.device = device->vk.device;
				createInfo.instance = g_renderer.vk.instance;
				createInfo.pVulkanFunctions = &vulkanFunctions;
				createInfo.vulkanApiVersion = VK_API_VERSION_1_3;

				if( device->physicalAdapter.vk.isBufferDeviceAddressSupported ) {
					createInfo.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
				}

				if( device->physicalAdapter.vk.isAMDDeviceCoherentMemorySupported ) {
					createInfo.flags |= VMA_ALLOCATOR_CREATE_AMD_DEVICE_COHERENT_MEMORY_BIT;
				}

				device->vk.memoryBudget =
					__VK_isExtensionNamesSupported( qCToStrRef( VK_EXT_MEMORY_BUDGET_EXTENSION_NAME ), enabledExtensionNames, arrlen( enabledExtensionNames ) );
				if( device->vk.memoryBudget ) {
					createInfo.flags |= VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;
				}

				result = vmaCreateAllocator( &createInfo, &device->vk.vmaAllocator );
				if( !VK_WrapResult( result ) ) {
					riResult = RI_FAIL;
					goto vk_done;
				}
			}

		vk_done:
			free( queueFamilyProps );
			free( extensionProperties );
			arrfree( enabledExtensionNames );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			// The logical device is the adapter's system device (already copied into device->physicalAdapter).
			struct mtlc_device mtlDevice = device->physicalAdapter.mtl.device;
			if( mtlc_device_is_nil( mtlDevice ) ) {
				riResult = RI_FAIL;
			} else {
				device->mtl.device = mtlDevice;
				// Metal command queues carry no type; create one per RI queue slot so queue selection stays
				// uniform with the VK backend. All draw/compute/copy work can go on any of them.
				for( uint32_t i = 0; i < RI_QUEUE_LEN; i++ ) {
					struct mtlc_command_queue queue = mtlc_device_new_command_queue( mtlDevice );
					device->mtl.queues[i] = queue;
					device->queues[i].mtl.queue = queue;
					device->queues[i].mtl.queueType = (uint8_t)i;
				}
				device->accelStructures = init->enableAccelStructures && mtlc_device_supports_raytracing( mtlDevice );
				device->rayQuery = device->accelStructures;
				device->physicalAdapter.scratchBufferOffsetAlignment = 256;
			}
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		riResult = RI_D3D12_InitDevice( init, device );
	}
#endif
	return riResult;
}

int InitRIRenderer( const struct RIBackendInit_s *init )
{
	memset( &g_renderer, 0, sizeof( g_renderer ) );
	g_renderer.api = init->api;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			volkInitialize();

			VkApplicationInfo appInfo = { 0 };
			appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
			appInfo.pNext = NULL;
			appInfo.pApplicationName = init->applicationName;
			appInfo.applicationVersion = VK_MAKE_VERSION( 1, 0, 0 );
			appInfo.pEngineName = "qfusion";
			appInfo.engineVersion = VK_MAKE_VERSION( 1, 0, 0 );
			appInfo.apiVersion = VK_API_VERSION_1_3;

			g_renderer.vk.apiVersion = appInfo.apiVersion;

			const VkValidationFeatureEnableEXT enabledValidationFeatures[] = { VK_VALIDATION_FEATURE_ENABLE_DEBUG_PRINTF_EXT };

			VkValidationFeaturesEXT validationFeatures = { VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT };
			validationFeatures.enabledValidationFeatureCount = Q_ARRAY_COUNT( enabledValidationFeatures );
			validationFeatures.pEnabledValidationFeatures = enabledValidationFeatures;

			VkInstanceCreateInfo instanceCreateInfo = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
			instanceCreateInfo.pApplicationInfo = &appInfo;
			const char *enabledLayerNames[8] = { 0 };
			const char **enabledExtensionNames = NULL;
			instanceCreateInfo.ppEnabledLayerNames = enabledLayerNames;
			instanceCreateInfo.enabledLayerCount = 0;

			VkLayerProperties *layerProperties = NULL;
			VkExtensionProperties *extProperties = NULL;
			bool debugUtilsSupported = false;
			{
				assert( 1 <= Q_ARRAY_COUNT( enabledLayerNames ) );
				uint32_t enumInstanceLayers = 0;
				vkEnumerateInstanceLayerProperties( &enumInstanceLayers, NULL );
				layerProperties = malloc( enumInstanceLayers * sizeof( VkLayerProperties ) );
				vkEnumerateInstanceLayerProperties( &enumInstanceLayers, layerProperties );
				for( size_t i = 0; i < enumInstanceLayers; i++ ) {
					bool useLayer = false;
					useLayer |= ( init->vk.enableValidationLayer && strcmp( layerProperties[i].layerName, "VK_LAYER_KHRONOS_validation" ) == 0 );
					Com_Printf( "Instance Layer: %s(%d): %s", layerProperties[i].layerName, layerProperties[i].specVersion, useLayer ? "ENABLED" : "DISABLED" );
					if( useLayer ) {
						assert( instanceCreateInfo.enabledLayerCount < Q_ARRAY_COUNT( enabledLayerNames ) );
						enabledLayerNames[instanceCreateInfo.enabledLayerCount++] = layerProperties[i].layerName;
					}
				}
			}
			{
				uint32_t extensionNum = 0;
				vkEnumerateInstanceExtensionProperties( NULL, &extensionNum, NULL );
				extProperties = malloc( extensionNum * sizeof( VkExtensionProperties ) );
				vkEnumerateInstanceExtensionProperties( NULL, &extensionNum, extProperties );

				const bool supportSurfaceExtension = __VK_isExtensionSupported( VK_KHR_SURFACE_EXTENSION_NAME, extProperties, extensionNum );
				for( size_t i = 0; i < extensionNum; i++ ) {
					bool useExtension = false;

					if( supportSurfaceExtension ) {
	#ifdef VK_USE_PLATFORM_WIN32_KHR
						useExtension |= ( strcmp( extProperties[i].extensionName, VK_KHR_WIN32_SURFACE_EXTENSION_NAME ) == 0 );
	#endif
	#ifdef VK_USE_PLATFORM_METAL_EXT
						useExtension |= ( strcmp( extProperties[i].extensionName, VK_EXT_METAL_SURFACE_EXTENSION_NAME ) == 0 );
	#endif
	#ifdef VK_USE_PLATFORM_XLIB_KHR
						useExtension |= ( strcmp( extProperties[i].extensionName, VK_KHR_XLIB_SURFACE_EXTENSION_NAME ) == 0 );
	#endif
	#ifdef VK_USE_PLATFORM_WAYLAND_KHR
						useExtension |= ( strcmp( extProperties[i].extensionName, VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME ) == 0 );
	#endif
					}
					useExtension |= ( strcmp( extProperties[i].extensionName, VK_KHR_SURFACE_EXTENSION_NAME ) == 0 );
					useExtension |= ( strcmp( extProperties[i].extensionName, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME ) == 0 );
					useExtension |= ( strcmp( extProperties[i].extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME ) == 0 );
					Com_Printf( "Instance Extensions: %s(%d): %s", extProperties[i].extensionName, extProperties[i].specVersion, useExtension ? "ENABLED" : "DISABLED" );
					if( useExtension ) {
						arrpush( enabledExtensionNames, extProperties[i].extensionName );
					}
				}
				debugUtilsSupported = __VK_isExtensionSupported( VK_EXT_DEBUG_UTILS_EXTENSION_NAME, extProperties, extensionNum );
			}
			instanceCreateInfo.ppEnabledExtensionNames = enabledExtensionNames;
			instanceCreateInfo.enabledExtensionCount = (uint32_t)arrlen( enabledExtensionNames );

			VkDebugUtilsMessengerCreateInfoEXT messengerCreateInfo = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
			messengerCreateInfo.pUserData = &g_renderer;
			messengerCreateInfo.pfnUserCallback = __VK_DebugUtilsMessenger;
			messengerCreateInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
			messengerCreateInfo.messageSeverity |= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
			messengerCreateInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
			messengerCreateInfo.messageType |= VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;

			if( init->vk.enableValidationLayer ) {
				R_VK_ADD_STRUCT( &instanceCreateInfo, &validationFeatures );
				// Chained into instance creation too, so messages from vkCreateInstance/vkDestroyInstance
				// themselves are reported (the standalone messenger below only exists in between).
				if( debugUtilsSupported ) {
					R_VK_ADD_STRUCT( &instanceCreateInfo, &messengerCreateInfo );
				}
			}

			VkResult result = vkCreateInstance( &instanceCreateInfo, NULL, &g_renderer.vk.instance );
			free( layerProperties );
			free( extProperties );
			arrfree( enabledExtensionNames );
			if( !VK_WrapResult( result ) ) {
				memset( &g_renderer, 0, sizeof( g_renderer ) );
				return RI_FAIL;
			}
			volkLoadInstance( g_renderer.vk.instance );
			if( init->vk.enableValidationLayer && vkCreateDebugUtilsMessengerEXT ) {
				messengerCreateInfo.pNext = NULL;
				vkCreateDebugUtilsMessengerEXT( g_renderer.vk.instance, &messengerCreateInfo, NULL, &g_renderer.vk.debugMessageUtils );
			}
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// Metal has no instance/loader object to create; the system default device is queried per adapter in
		// EnumerateRIAdapters. API validation is enabled out-of-band via the MTL_DEBUG_LAYER env var.
		(void)init;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_InitRenderer( init );
	}
#endif
	return RI_SUCCESS;
}

// Non-owning descriptor builders. Each resolves the referenced resource's backend handle inline and
// derives the set-cache cookie by folding the resource's own (handle-independent) cookie with the
// binding params. A resource cookie of 0 yields an empty descriptor (cookie 0), so RI_IsEmptyDescriptor
// still holds for uncreated resources. `dev` is currently unused but kept for call-site stability.
struct RIDescriptor_s RIDescriptorUniformBuffer( struct RIDevice_s *dev, struct RIBuffer_s *buffer, uint64_t offset, uint64_t range )
{
	(void)dev;
	struct RIDescriptor_s desc = { 0 };
	desc.type = RI_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		desc.vk.buffer.buffer = buffer ? buffer->vk.buffer : VK_NULL_HANDLE;
		desc.vk.buffer.offset = offset;
		desc.vk.buffer.range = range;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		desc.mtl.buffer = buffer ? buffer->mtl.buffer : mtlc_buffer_from_id( NULL );
		desc.mtl.offset = offset;
		desc.mtl.range = range;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		desc.d3d12.gpuAddress = buffer ? buffer->d3d12.gpuAddress + offset : 0;
		desc.d3d12.range = range;
	}
#endif
	if( buffer && buffer->cookie )
		desc.cookie = hash_u64( hash_u64( hash_u64( buffer->cookie, desc.type ), offset ), range );
	return desc;
}

struct RIDescriptor_s RIDescriptorStorageBuffer( struct RIDevice_s *dev, struct RIBuffer_s *buffer, uint64_t offset, uint64_t range )
{
	(void)dev;
	struct RIDescriptor_s desc = { 0 };
	desc.type = RI_DESCRIPTOR_TYPE_STORAGE_BUFFER;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		desc.vk.buffer.buffer = buffer ? buffer->vk.buffer : VK_NULL_HANDLE;
		desc.vk.buffer.offset = offset;
		desc.vk.buffer.range = range;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		desc.mtl.buffer = buffer ? buffer->mtl.buffer : mtlc_buffer_from_id( NULL );
		desc.mtl.offset = offset;
		desc.mtl.range = range;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		desc.d3d12.gpuAddress = buffer ? buffer->d3d12.gpuAddress + offset : 0;
		desc.d3d12.range = range;
	}
#endif
	if( buffer && buffer->cookie )
		desc.cookie = hash_u64( hash_u64( hash_u64( buffer->cookie, desc.type ), offset ), range );
	return desc;
}

struct RIDescriptor_s RIDescriptorSampledImage( struct RIDevice_s *dev, struct RITextureView_s *view, uint32_t state )
{
	(void)dev;
	struct RIDescriptor_s desc = { 0 };
	desc.type = RI_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		desc.vk.image.sampler = VK_NULL_HANDLE;
		desc.vk.image.imageView = view ? view->vk.image : VK_NULL_HANDLE;
		desc.vk.image.imageLayout = RI_VK_ResourceStateToImageLayout( state );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		desc.mtl.texture = view ? view->mtl.texture : mtlc_texture_from_id( NULL );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		desc.d3d12.cpuHandle = view ? RI_D3D12_ViewDescriptor( view, false ) : 0;
	}
#endif
	if( view && view->cookie )
		desc.cookie = hash_u64( hash_u64( view->cookie, desc.type ), (uint64_t)state );
	return desc;
}

struct RIDescriptor_s RIDescriptorStorageImage( struct RIDevice_s *dev, struct RITextureView_s *view )
{
	(void)dev;
	struct RIDescriptor_s desc = { 0 };
	desc.type = RI_DESCRIPTOR_TYPE_STORAGE_IMAGE;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		desc.vk.image.sampler = VK_NULL_HANDLE;
		desc.vk.image.imageView = view ? view->vk.image : VK_NULL_HANDLE;
		desc.vk.image.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		desc.mtl.texture = view ? view->mtl.texture : mtlc_texture_from_id( NULL );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		desc.d3d12.cpuHandle = view ? RI_D3D12_ViewDescriptor( view, true ) : 0;
	}
#endif
	if( view && view->cookie )
		desc.cookie = hash_u64( view->cookie, desc.type );
	return desc;
}

struct RIDescriptor_s RIDescriptorSampler( struct RIDevice_s *dev, struct RISampler_s *sampler )
{
	(void)dev;
	struct RIDescriptor_s desc = { 0 };
	desc.type = RI_DESCRIPTOR_TYPE_SAMPLER;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		desc.vk.image.sampler = sampler ? sampler->vk.sampler : VK_NULL_HANDLE;
		desc.vk.image.imageView = VK_NULL_HANDLE;
		desc.vk.image.imageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		desc.mtl.sampler = sampler ? sampler->mtl.sampler : NULL;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		desc.d3d12.cpuHandle = sampler ? sampler->d3d12.cpuHandle : 0;
	}
#endif
	if( sampler && sampler->cookie )
		desc.cookie = hash_u64( sampler->cookie, desc.type );
	return desc;
}

struct RIDescriptor_s RIDescriptorAccelerationStructure( struct RIDevice_s *dev, struct RIAccelStructure_s *as )
{
	(void)dev;
	struct RIDescriptor_s desc = { 0 };
	desc.type = RI_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		desc.vk.accelStructure = as ? as->vk.handle : VK_NULL_HANDLE;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		desc.d3d12.gpuAddress = as ? as->d3d12.storage.d3d12.gpuAddress : 0;
	}
#endif
	if( as && as->cookie )
		desc.cookie = hash_u64( as->cookie, desc.type );
	return desc;
}

void FreeRISampler( struct RIDevice_s *dev, struct RISampler_s *sampler )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( sampler->vk.sampler )
			vkDestroySampler( dev->vk.device, sampler->vk.sampler, NULL );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		if( sampler->d3d12.cpuHandle )
			RI_D3D12_FreeSampler( dev, sampler );
	}
#endif
	memset( sampler, 0, sizeof( struct RISampler_s ) );
}

// See RIResourceEpoch in ri_renderer.h. Bumped from every destruction path below; a plain counter is
// enough because the renderer records on one thread.
static uint64_t s_riResourceEpoch = 1;

uint64_t RIResourceEpoch( void )
{
	return s_riResourceEpoch;
}

void FreeRIFree( struct RIDevice_s *dev, struct RIFree_s *mem )
{
	assert( mem );
	switch( mem->type ) {
		case RI_FREE_BUFFER:
			FreeRIBuffer( dev, &mem->buffer );
			break;
		case RI_FREE_TEXTURE:
			FreeRITexture( dev, &mem->texture );
			break;
		case RI_FREE_TEXTURE_VIEW:
			FreeRITextureView( dev, &mem->view );
			break;
		case RI_FREE_SAMPLER:
			FreeRISampler( dev, &mem->sampler );
			break;
		case RI_FREE_PIPELINE:
			FreeRIPipeline( dev, &mem->pipeline );
			break;
		default:
			assert( false ); // invalid type to free
			break;
	}
}

void RIDrainFreeList( struct RIDevice_s *dev, struct RIFree_s **freeList )
{
	for( size_t i = 0; i < arrlen( *freeList ); i++ )
		FreeRIFree( dev, &( *freeList )[i] );
	arrsetlen( *freeList, 0 );
}

void RIDeferFreeBuffer( struct RIFree_s **freeList, struct RIBuffer_s *buffer )
{
	if( IsRIBufferValid( buffer ) ) {
		const struct RIFree_s entry = { .type = RI_FREE_BUFFER, .buffer = *buffer };
		arrpush( *freeList, entry );
	}
	memset( buffer, 0, sizeof( *buffer ) );
}

void RIDeferFreeSampler( struct RIFree_s **freeList, struct RISampler_s *sampler )
{
	if( IsRISamplerValid( sampler ) ) {
		const struct RIFree_s entry = { .type = RI_FREE_SAMPLER, .sampler = *sampler };
		arrpush( *freeList, entry );
	}
	memset( sampler, 0, sizeof( *sampler ) );
}

#if ( DEVICE_IMPL_VULKAN )
static VkBufferUsageFlags RI_VK_BufferUsage( uint32_t usage )
{
	// Every RI buffer is a valid copy source/target so the staging uploader can fill and read it back.
	VkBufferUsageFlags flags = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	if( usage & RI_BUFFER_USAGE_VERTEX_BUFFER )
		flags |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
	if( usage & RI_BUFFER_USAGE_INDEX_BUFFER )
		flags |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
	if( usage & RI_BUFFER_USAGE_CONSTANT_BUFFER )
		flags |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
	if( usage & ( RI_BUFFER_USAGE_SHADER_RESOURCE | RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE ) )
		flags |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
	if( usage & RI_BUFFER_USAGE_ARGUMENT_BUFFER )
		flags |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
	if( usage & RI_BUFFER_USAGE_SCRATCH )
		flags |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	if( usage & RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPT )
		flags |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	if( usage & RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE )
		flags |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	return flags;
}
#endif

int InitRIBuffer( struct RIDevice_s *dev, const struct RIBufferDesc_s *desc, struct RIBuffer_s *buffer )
{
	memset( buffer, 0, sizeof( *buffer ) );
	buffer->cookie = hash_random();
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			uint32_t queueFamilies[RI_QUEUE_LEN] = { 0 };
			VkBufferCreateInfo bufferCreateInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
			bufferCreateInfo.size = desc->size;
			bufferCreateInfo.usage = RI_VK_BufferUsage( desc->usage );
			VK_ConfigureBufferQueueFamilies( &bufferCreateInfo, dev->queues, RI_QUEUE_LEN, queueFamilies, RI_QUEUE_LEN );

			VmaAllocationCreateInfo allocInfo = { 0 };
			switch( desc->memoryLocation ) {
				case RI_MEMORY_HOST_UPLOAD:
					allocInfo.usage = VMA_MEMORY_USAGE_AUTO;
					allocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
					break;
				case RI_MEMORY_HOST_READBACK:
					allocInfo.usage = VMA_MEMORY_USAGE_AUTO;
					allocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
					break;
				default: // RI_MEMORY_DEVICE
					allocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
					break;
			}
			// builds need their scratch memory at an aligned device address, which buffers don't get by default
			const VkDeviceSize alignment = ( desc->usage & RI_BUFFER_USAGE_SCRATCH ) ? Q_MAX( dev->physicalAdapter.scratchBufferOffsetAlignment, 1 ) : 1;
			if( !VK_WrapResult( vmaCreateBufferWithAlignment( dev->vk.vmaAllocator, &bufferCreateInfo, &allocInfo, alignment, &buffer->vk.buffer, &buffer->vk.allocation, NULL ) ) )
				return RI_FAIL;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			// On unified memory (Apple Silicon) every buffer is CPU-visible, so even device-local buffers use
			// Shared. Discrete GPUs keep device-local as Private and host as Managed. Index buffers are the
			// exception: 16 bit indices can start on a 2 byte boundary, which a macOS blit can't address, so they
			// stay reachable from the CPU (see RI_ResourceEndCopyBuffer). Sizes are rounded up for the same reason.
			enum mtlc_storage_mode storage;
			mtlc_uinteger options;
			if( dev->physicalAdapter.mtl.hasUnifiedMemory ) {
				storage = MTLC_STORAGE_MODE_SHARED;
				options = MTLC_RESOURCE_STORAGE_MODE_SHARED;
			} else if( desc->memoryLocation == RI_MEMORY_DEVICE && !( desc->usage & RI_BUFFER_USAGE_INDEX_BUFFER ) ) {
				storage = MTLC_STORAGE_MODE_PRIVATE;
				options = MTLC_RESOURCE_STORAGE_MODE_PRIVATE;
			} else {
				storage = MTLC_STORAGE_MODE_MANAGED;
				options = MTLC_RESOURCE_STORAGE_MODE_MANAGED;
			}
			struct mtlc_buffer mtlBuffer = mtlc_device_new_buffer( dev->mtl.device, (mtlc_uinteger)Q_ALIGN_TO( desc->size, 4 ), options );
			if( mtlc_buffer_is_nil( mtlBuffer ) )
				return RI_FAIL;
			buffer->mtl.buffer = mtlBuffer;
			buffer->mtl.storageMode = (uint8_t)storage;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_InitBuffer( dev, desc, buffer );
	}
#endif
	return RI_SUCCESS;
}

void FreeRIBuffer( struct RIDevice_s *dev, struct RIBuffer_s *buffer )
{
	s_riResourceEpoch++;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( buffer->vk.buffer ) {
			if( buffer->vk.allocation )
				vmaDestroyBuffer( dev->vk.vmaAllocator, buffer->vk.buffer, buffer->vk.allocation );
			else
				vkDestroyBuffer( dev->vk.device, buffer->vk.buffer, NULL );
			buffer->vk.buffer = NULL;
			buffer->vk.allocation = NULL;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( !mtlc_buffer_is_nil( buffer->mtl.buffer ) ) {
			mtlc_buffer_release( buffer->mtl.buffer );
			buffer->mtl.buffer = mtlc_buffer_from_id( NULL );
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_FreeBuffer( buffer->d3d12.buffer );
		memset( &buffer->d3d12, 0, sizeof( buffer->d3d12 ) );
	}
#endif
}

void *RIBufferMappedData( struct RIDevice_s *dev, struct RIBuffer_s *buffer )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VmaAllocationInfo info = { 0 };
			vmaGetAllocationInfo( dev->vk.vmaAllocator, buffer->vk.allocation, &info );
			return info.pMappedData; // NULL unless allocated with VMA_ALLOCATION_CREATE_MAPPED_BIT
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( buffer->mtl.storageMode != MTLC_STORAGE_MODE_PRIVATE && !mtlc_buffer_is_nil( buffer->mtl.buffer ) )
			return mtlc_buffer_contents( buffer->mtl.buffer );
		return NULL;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return buffer->d3d12.mapped;
	}
#endif
	return NULL;
}

void RIBufferFlush( struct RIDevice_s *dev, struct RIBuffer_s *buffer, uint64_t offset, uint64_t size )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VK_WrapResult( vmaFlushAllocation( dev->vk.vmaAllocator, buffer->vk.allocation, offset, size ) );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( buffer->mtl.storageMode == MTLC_STORAGE_MODE_MANAGED )
			mtlc_buffer_did_modify_range( buffer->mtl.buffer, (struct ns_range){ offset, size } );
	}
#endif
}

void FreeRITexture( struct RIDevice_s *dev, struct RITexture_s *tex )
{
	s_riResourceEpoch++;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			if( tex->vk.image ) {
				if( tex->vk.allocation ) {
					vmaDestroyImage( dev->vk.vmaAllocator, tex->vk.image, tex->vk.allocation );
					tex->vk.allocation = NULL;
				} else {
					vkDestroyImage( dev->vk.device, tex->vk.image, NULL );
				}
				tex->vk.image = NULL;
			}
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( !mtlc_texture_is_nil( tex->mtl.texture ) ) {
			mtlc_texture_release( tex->mtl.texture );
			tex->mtl.texture = mtlc_texture_from_id( NULL );
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_FreeTexture( tex->d3d12.texture );
		tex->d3d12.texture = NULL;
	}
#endif
}

void FreeRITextureView( struct RIDevice_s *dev, struct RITextureView_s *view )
{
	s_riResourceEpoch++;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			if( view->vk.image ) {
				vkDestroyImageView( dev->vk.device, view->vk.image, NULL );
				view->vk.image = VK_NULL_HANDLE;
			}
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_FreeTextureView( view->d3d12.view );
	}
#endif
	// Metal: every view this renderer makes aliases its texture's handle (InitRITextureView, the swapchain
	// depth attachment, r_image.c), so there is no separate reference to drop -- the texture's own
	// FreeRITexture releases it. A derived newTextureView would need its own release here.
	memset( view, 0, sizeof( struct RITextureView_s ) );
}

#if ( DEVICE_IMPL_VULKAN )
static VkImageUsageFlags RI_VK_TextureUsage( uint32_t usage )
{
	VkImageUsageFlags flags = 0;
	if( usage & RI_USAGE_SHADER_RESOURCE )
		flags |= VK_IMAGE_USAGE_SAMPLED_BIT;
	if( usage & RI_USAGE_SHADER_RESOURCE_STORAGE )
		flags |= VK_IMAGE_USAGE_STORAGE_BIT;
	if( usage & RI_USAGE_COLOR_ATTACHMENT )
		flags |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	if( usage & RI_USAGE_DEPTH_STENCIL_ATTACHMENT )
		flags |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	return flags;
}
#endif

int InitRITexture( struct RIDevice_s *dev, const struct RITextureDesc_s *desc, struct RITexture_s *tex )
{
	memset( tex, 0, sizeof( *tex ) );
	tex->cookie = hash_random();
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			uint32_t queueFamilies[RI_QUEUE_LEN] = { 0 };
			VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
			info.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT; // typeless, like every other image here
			if( desc->cube ) // allow cube views; faces are rendered through per-face 2D views
				info.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
			info.imageType = VK_IMAGE_TYPE_2D;
			info.format = RIFormatToVK( desc->format );
			info.extent.width = desc->width;
			info.extent.height = desc->height;
			info.extent.depth = 1;
			info.mipLevels = 1;
			info.arrayLayers = desc->cube ? 6 : 1;
			info.samples = VK_SAMPLE_COUNT_1_BIT;
			info.tiling = VK_IMAGE_TILING_OPTIMAL;
			info.usage = RI_VK_TextureUsage( desc->usage );
			info.pQueueFamilyIndices = queueFamilies;
			VK_ConfigureImageQueueFamilies( &info, dev->queues, RI_QUEUE_LEN, queueFamilies, RI_QUEUE_LEN );
			info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

			VmaAllocationCreateInfo allocInfo = { 0 };
			allocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
			if( !VK_WrapResult( vmaCreateImage( dev->vk.vmaAllocator, &info, &allocInfo, &tex->vk.image, &tex->vk.allocation, NULL ) ) )
				return RI_FAIL;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			const enum mtlc_pixel_format fmt = RIFormatToMTL( desc->format );
			if( fmt == MTLC_PIXEL_FORMAT_INVALID )
				return RI_FAIL; // RIFormatToMTL has already printed which format is unmapped
			// texture2DDescriptorWithPixelFormat:... is autoreleased; nothing to release here.
			struct mtlc_texture_descriptor td = mtlc_texture_descriptor_texture_2d( fmt, desc->width, desc->height, false );
			if( desc->cube ) // the same square 2D descriptor retyped to Cube (see __R_CreateMTLTexture)
				mtlc_texture_descriptor_set_texture_type( td, MTLC_TEXTURE_TYPE_CUBE );
			mtlc_uinteger usage = MTLC_TEXTURE_USAGE_UNKNOWN;
			if( desc->usage & RI_USAGE_SHADER_RESOURCE )
				usage |= MTLC_TEXTURE_USAGE_SHADER_READ;
			if( desc->usage & RI_USAGE_SHADER_RESOURCE_STORAGE )
				usage |= MTLC_TEXTURE_USAGE_SHADER_READ | MTLC_TEXTURE_USAGE_SHADER_WRITE;
			if( desc->usage & ( RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_DEPTH_STENCIL_ATTACHMENT ) )
				usage |= MTLC_TEXTURE_USAGE_RENDER_TARGET;
			mtlc_texture_descriptor_set_usage( td, usage );
			// GPU-only: attachments are neither uploaded from nor read back to the CPU.
			mtlc_texture_descriptor_set_storage_mode( td, MTLC_STORAGE_MODE_PRIVATE );
			struct mtlc_texture texture = mtlc_device_new_texture( dev->mtl.device, td );
			if( mtlc_texture_is_nil( texture ) )
				return RI_FAIL;
			tex->mtl.texture = texture;
			tex->mtl.fmt = (uint32_t)fmt;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		const struct RID3D12TextureDesc_s d3d12Desc = {
			.width = desc->width,
			.height = desc->height,
			.format = desc->format,
			.usage = desc->usage,
			.mipNum = 1,
			.layerNum = desc->cube ? 6 : 1,
			.cube = desc->cube,
		};
		return RI_D3D12_InitTexture( dev, &d3d12Desc, tex );
	}
#endif
	return RI_SUCCESS;
}

int InitRITextureView( struct RIDevice_s *dev, const struct RITextureDesc_s *desc, const struct RITexture_s *tex, struct RITextureView_s *view )
{
	memset( view, 0, sizeof( *view ) );
	view->cookie = hash_random();
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			const struct RIFormatProps_s *props = GetRIFormatProps( desc->format );
			VkImageSubresourceRange range = { 0 };
			// One aspect per view: a depth view is what both the attachment and the shadow sampler want, and
			// nothing here creates a stencil-bearing format yet.
			range.aspectMask = props->isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
			range.levelCount = 1;
			range.layerCount = desc->cube ? 6 : 1;

			// The image is created with EXTENDED_USAGE, so this chain *replaces* the usage for the view rather
			// than adding to it: a view that is both rendered into and sampled has to carry both bits, or it is
			// illegal as an attachment.
			VkImageViewUsageCreateInfo usageInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO };
			usageInfo.usage = RI_VK_TextureUsage( desc->usage );

		VkImageViewCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		createInfo.pNext = &usageInfo;
		createInfo.viewType = desc->cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
		createInfo.format = RIFormatToVK( desc->format );
		createInfo.subresourceRange = range;
		createInfo.image = tex->vk.image;
		if( !VK_WrapResult( vkCreateImageView( dev->vk.device, &createInfo, NULL, &view->vk.image ) ) )
			return RI_FAIL;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// A whole-texture, same-format view needs no MTLTexture view object; alias the handle (non-owning).
		view->mtl.texture = tex->mtl.texture;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_InitTextureView( dev, tex, -1, view );
	}
#endif
	return RI_SUCCESS;
}

int InitRITextureFaceView( struct RIDevice_s *dev, const struct RITextureDesc_s *desc, const struct RITexture_s *tex,
	struct RITextureView_s *view, uint32_t face )
{
	memset( view, 0, sizeof( *view ) );
	view->cookie = hash_random();
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			const struct RIFormatProps_s *props = GetRIFormatProps( desc->format );
			VkImageSubresourceRange range = { 0 };
			range.aspectMask = props->isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
			range.baseArrayLayer = face; // a cube face is array layer 0..5 of a CUBE_COMPATIBLE 2D image
			range.levelCount = 1;
			range.layerCount = 1;

			VkImageViewUsageCreateInfo usageInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO };
			usageInfo.usage = RI_VK_TextureUsage( desc->usage );

			VkImageViewCreateInfo createInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
			createInfo.pNext = &usageInfo;
			createInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
			createInfo.format = RIFormatToVK( desc->format );
			createInfo.subresourceRange = range;
			createInfo.image = tex->vk.image;
			if( !VK_WrapResult( vkCreateImageView( dev->vk.device, &createInfo, NULL, &view->vk.image ) ) )
				return RI_FAIL;
			return RI_SUCCESS;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_InitTextureView( dev, tex, (int)face, view );
	}
#endif
	// Metal: the mtlc bindings do not expose per-slice texture views yet; cubemap face
	// rendering is Vulkan-only for now (the capture gates on this).
	(void)dev; (void)tex; (void)desc; (void)face;
	return RI_FAIL;
}

void RIDeferFreeTexture( struct RIFree_s **freeList, struct RITexture_s *tex, struct RITextureView_s *view )
{
	// The view before the texture it was made from: RIDrainFreeList walks the list in order.
	if( view ) {
		if( IsRITextureViewValid( view ) ) {
			const struct RIFree_s entry = { .type = RI_FREE_TEXTURE_VIEW, .view = *view };
			arrpush( *freeList, entry );
		}
		memset( view, 0, sizeof( *view ) );
	}
	if( IsRITextureValid( tex ) ) {
		const struct RIFree_s entry = { .type = RI_FREE_TEXTURE, .texture = *tex };
		arrpush( *freeList, entry );
	}
	memset( tex, 0, sizeof( *tex ) );
}


void InitRIPool( struct RIDevice_s *dev, struct RIPool_s *pool, struct RIQueue_s *queue )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VkCommandPoolCreateInfo cmdPoolCreateInfo = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
			cmdPoolCreateInfo.queueFamilyIndex = queue->vk.queueFamilyIdx;
			cmdPoolCreateInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
			VK_WrapResult( vkCreateCommandPool( dev->vk.device, &cmdPoolCreateInfo, NULL, &pool->vk.pool ) );
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			// Metal has no command-pool object; the pool just remembers the queue that command buffers are
			// vended from (see BeginRICmd). Nothing to allocate.
			pool->mtl.queue = queue->mtl.queue;
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return; // every command list owns its allocator
	}
#endif
	assert( false );
}

void FreeRIPool( struct RIDevice_s *dev, struct RIPool_s *pool )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			vkDestroyCommandPool( dev->vk.device, pool->vk.pool, NULL );
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		return; // no pool object to destroy
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return; // no pool object to destroy
	}
#endif
	assert( false );
}

void ResetRIPool( struct RIDevice_s *dev, struct RIPool_s *pool )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VK_WrapResult( vkResetCommandPool( dev->vk.device, pool->vk.pool, 0 ) );
		}
	}
#endif
}

void InitRICmd( struct RIDevice_s *dev, struct RIPool_s *pool, struct RICmd_s *cmd )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			struct VkCommandBufferAllocateInfo command_allocate_info = {
				.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, 
				.commandPool = pool->vk.pool, 
				.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, 
				.commandBufferCount = 1 
			};
			VK_WrapResult( vkAllocateCommandBuffers( dev->vk.device, &command_allocate_info, &cmd->vk.cmd ) );
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_InitCmd( dev, cmd );
	}
#endif
}

void BeginRICmd( struct RIDevice_s *dev, struct RICmd_s *cmd )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VkCommandBuffer saved = cmd->vk.cmd;
			memset( &cmd->vk, 0, sizeof( cmd->vk ) );
			cmd->vk.cmd = saved;
			VkCommandBufferBeginInfo info = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
			VK_WrapResult( vkBeginCommandBuffer( cmd->vk.cmd, &info ) );
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			// Metal command buffers are single-use and autoreleased, so a fresh one is vended from the queue
			// each time recording begins (there is no separate pool allocation as in InitRICmd for VK).
			cmd->mtl.cmd = mtlc_command_queue_command_buffer( dev->mtl.queues[RI_QUEUE_GRAPHICS] );
			cmd->mtl.encoder = mtlc_render_command_encoder_from_id( NULL );
			cmd->mtl.tsBuffer = mtlc_counter_sample_buffer_from_id( NULL );
			cmd->mtl.tsEncoderCount = NULL;
			cmd->mtl.tsEncoderCap = 0;
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_BeginCmd( dev, cmd );
	}
#endif
}

void EndRICmd( struct RIDevice_s *dev, struct RICmd_s *cmd )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VK_WrapResult( vkEndCommandBuffer( cmd->vk.cmd ) );
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_EndCmd( cmd );
	}
#endif
}

void RICmdBarrier( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIBarrierGroupDesc_s *desc )
{
	(void)dev;
	const size_t total = desc->numMemoryBarriers + desc->numBufferBarriers + desc->numImageBarriers;
	if( total == 0 )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VkMemoryBarrier2 *vkMemory = desc->numMemoryBarriers ? alloca( sizeof( VkMemoryBarrier2 ) * desc->numMemoryBarriers ) : NULL;
			VkBufferMemoryBarrier2 *vkBuffer = desc->numBufferBarriers ? alloca( sizeof( VkBufferMemoryBarrier2 ) * desc->numBufferBarriers ) : NULL;
			VkImageMemoryBarrier2 *vkImage = desc->numImageBarriers ? alloca( sizeof( VkImageMemoryBarrier2 ) * desc->numImageBarriers ) : NULL;

			for( size_t i = 0; i < desc->numMemoryBarriers; i++ ) {
				const struct RIMemoryBarrier_s *b = &desc->memoryBarriers[i];
				vkMemory[i] = (VkMemoryBarrier2){
					.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
					.srcStageMask = RI_VK_BarrierStages( b->beforeStages, b->before ),
					.srcAccessMask = RI_VK_BarrierSourceAccess( b->beforeStages, b->before ),
					.dstStageMask = RI_VK_BarrierStages( b->afterStages, b->after ),
					.dstAccessMask = RI_VK_ResourceStateToAccess( b->after ),
				};
			}

			for( size_t i = 0; i < desc->numBufferBarriers; i++ ) {
				const struct RIBufferBarrier_s *b = &desc->bufferBarriers[i];
				vkBuffer[i] = (VkBufferMemoryBarrier2){
					.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
					.srcStageMask = RI_VK_BarrierStages( b->beforeStages, b->before ),
					.srcAccessMask = RI_VK_BarrierSourceAccess( b->beforeStages, b->before ),
					.dstStageMask = RI_VK_BarrierStages( b->afterStages, b->after ),
					.dstAccessMask = RI_VK_ResourceStateToAccess( b->after ),
					.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
					.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
					.buffer = b->buffer->vk.buffer,
					.offset = b->offset,
					.size = b->size ? b->size : VK_WHOLE_SIZE,
				};
			}

			for( size_t i = 0; i < desc->numImageBarriers; i++ ) {
				const struct RIImageBarrier_s *b = &desc->imageBarriers[i];
				vkImage[i] = (VkImageMemoryBarrier2){
					.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
					.srcStageMask = RI_VK_BarrierStages( b->beforeStages, b->before ),
					.srcAccessMask = RI_VK_BarrierSourceAccess( b->beforeStages, b->before ),
					.dstStageMask = RI_VK_BarrierStages( b->afterStages, b->after ),
					.dstAccessMask = RI_VK_ResourceStateToAccess( b->after ),
					.oldLayout = RI_VK_ResourceStateToImageAspectLayout( b->before, b->aspect ),
					.newLayout = RI_VK_ResourceStateToImageAspectLayout( b->after, b->aspect ),
					.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
					.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
					.image = b->texture->vk.image,
					.subresourceRange = {
						.aspectMask = RI_VK_BarrierAspect( b->aspect ),
						.baseMipLevel = b->baseMip,
						.levelCount = b->mipCount ? b->mipCount : VK_REMAINING_MIP_LEVELS,
						.baseArrayLayer = b->baseLayer,
						.layerCount = b->layerCount ? b->layerCount : VK_REMAINING_ARRAY_LAYERS,
					},
				};
			}

			VkDependencyInfo dependencyInfo = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
			dependencyInfo.memoryBarrierCount = desc->numMemoryBarriers;
			dependencyInfo.pMemoryBarriers = vkMemory;
			dependencyInfo.bufferMemoryBarrierCount = desc->numBufferBarriers;
			dependencyInfo.pBufferMemoryBarriers = vkBuffer;
			dependencyInfo.imageMemoryBarrierCount = desc->numImageBarriers;
			dependencyInfo.pImageMemoryBarriers = vkImage;
			vkCmdPipelineBarrier2( cmd->vk.cmd, &dependencyInfo );
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// Deliberately a no-op. Metal tracks hazards automatically for resources created with the default
		// MTLHazardTrackingModeTracked, which is every resource this renderer allocates, and it inserts the
		// dependencies between encoders on a command buffer itself. The RI barriers exist so the frontend
		// can spell out its intent portably; on Metal that intent is already satisfied. This would need
		// real work only if untracked heaps or cross-queue sharing were introduced.
		(void)cmd;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdBarrier( cmd, desc );
	}
#endif
}

void RICmdImageBarrier( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIImageBarrier_s *barrier )
{
	const struct RIBarrierGroupDesc_s desc = { .imageBarriers = barrier, .numImageBarriers = 1 };
	RICmdBarrier( dev, cmd, &desc );
}

void RICmdBufferBarrier( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIBufferBarrier_s *barrier )
{
	const struct RIBarrierGroupDesc_s desc = { .bufferBarriers = barrier, .numBufferBarriers = 1 };
	RICmdBarrier( dev, cmd, &desc );
}

void RICmdBeginRendering( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIRenderingDesc_s *desc )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			VkRenderingAttachmentInfo colorAttachments[Q_ARRAY_COUNT( desc->colors )];
			for( uint32_t i = 0; i < desc->colorNum; i++ )
				RI_VK_FillColorAttachment( &colorAttachments[i], desc->colors[i].view, desc->colors[i].clear, desc->colors[i].clearColor );

			VkRenderingAttachmentInfo depthAttachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
			if( desc->hasDepth )
				RI_VK_FillDepthAttachment( &depthAttachment, desc->depth.view, desc->depth.clear );

			VkRenderingInfo renderingInfo = { VK_STRUCTURE_TYPE_RENDERING_INFO };
			renderingInfo.renderArea.extent.width = desc->width;
			renderingInfo.renderArea.extent.height = desc->height;
			renderingInfo.layerCount = 1;
			renderingInfo.colorAttachmentCount = desc->colorNum;
			renderingInfo.pColorAttachments = desc->colorNum ? colorAttachments : NULL;
			renderingInfo.pDepthAttachment = desc->hasDepth ? &depthAttachment : NULL;
			vkCmdBeginRendering( cmd->vk.cmd, &renderingInfo );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			struct mtlc_render_pass_descriptor rp = mtlc_render_pass_descriptor_new();
			struct mtlc_render_pass_color_attachment_descriptor_array colorArray = mtlc_render_pass_descriptor_color_attachments( rp );
			for( uint32_t i = 0; i < desc->colorNum; i++ ) {
				struct mtlc_render_pass_color_attachment_descriptor att = mtlc_render_pass_color_attachment_descriptor_array_object( colorArray, i );
				mtlc_render_pass_color_attachment_descriptor_set_texture( att, desc->colors[i].view.mtl.texture );
				mtlc_render_pass_color_attachment_descriptor_set_load_action( att, desc->colors[i].clear ? MTLC_LOAD_ACTION_CLEAR : MTLC_LOAD_ACTION_LOAD );
				mtlc_render_pass_color_attachment_descriptor_set_store_action( att, MTLC_STORE_ACTION_STORE );
				if( desc->colors[i].clear )
					mtlc_render_pass_color_attachment_descriptor_set_clear_color( att, ( struct mtlc_clear_color ){
						desc->colors[i].clearColor[0], desc->colors[i].clearColor[1], desc->colors[i].clearColor[2], desc->colors[i].clearColor[3] } );
			}
			if( desc->hasDepth ) {
				struct mtlc_render_pass_depth_attachment_descriptor depthAtt = mtlc_render_pass_descriptor_depth_attachment( rp );
				mtlc_render_pass_depth_attachment_descriptor_set_texture( depthAtt, desc->depth.view.mtl.texture );
				mtlc_render_pass_depth_attachment_descriptor_set_load_action( depthAtt, desc->depth.clear ? MTLC_LOAD_ACTION_CLEAR : MTLC_LOAD_ACTION_LOAD );
				mtlc_render_pass_depth_attachment_descriptor_set_store_action( depthAtt, MTLC_STORE_ACTION_STORE );
				if( desc->depth.clear )
					mtlc_render_pass_depth_attachment_descriptor_set_clear_depth( depthAtt, 1.0 );
			}
			if( !mtlc_buffer_is_nil( dev->mtl.visibilityBuffer ) )
				mtlc_render_pass_descriptor_set_visibility_result_buffer( rp, dev->mtl.visibilityBuffer );
			if( !mtlc_counter_sample_buffer_is_nil( cmd->mtl.tsBuffer ) && *cmd->mtl.tsEncoderCount < cmd->mtl.tsEncoderCap ) {
				const uint32_t encoder = ( *cmd->mtl.tsEncoderCount )++;
				mtlc_render_pass_descriptor_set_timestamp_samples( rp, cmd->mtl.tsBuffer, encoder * 2, encoder * 2 + 1 );
			}
			cmd->mtl.encoder = mtlc_command_buffer_render_command_encoder( cmd->mtl.cmd, rp );
			// A fresh encoder starts with no residency declared, so anything that cached "already resident"
			// against the previous one has to miss. See RICmd_s.mtl.encoderEpoch.
			static uint64_t s_encoderEpoch = 0;
			cmd->mtl.encoderEpoch = ++s_encoderEpoch;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdBeginRendering( cmd, desc ); // there is nothing to end
	}
#endif
}

void RICmdEndRendering( struct RIDevice_s *dev, struct RICmd_s *cmd )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkCmdEndRendering( cmd->vk.cmd );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		mtlc_render_command_encoder_end_encoding( cmd->mtl.encoder );
		cmd->mtl.encoder = mtlc_render_command_encoder_from_id( NULL );
	}
#endif
}

void RICmdAttachmentReuseBarrier( struct RIDevice_s *dev, struct RICmd_s *cmd )
{
	const struct RIMemoryBarrier_s barrier = {
		.before = RI_RESOURCE_STATE_RENDER_TARGET | RI_RESOURCE_STATE_DEPTH_WRITE,
		.after = RI_RESOURCE_STATE_RENDER_TARGET_READ | RI_RESOURCE_STATE_DEPTH_WRITE,
	};
	RICmdBarrier( dev, cmd, &( struct RIBarrierGroupDesc_s ){ .memoryBarriers = &barrier, .numMemoryBarriers = 1 } );
}

void RICmdSetViewport( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIViewport_s *viewport )
{
	(void)dev;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		const VkViewport vkViewport = RIToVKViewport( viewport );
		vkCmdSetViewport( cmd->vk.cmd, 0, 1, &vkViewport );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		mtlc_render_command_encoder_set_viewport( cmd->mtl.encoder, RIToMTLViewport( viewport ) );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdSetViewport( cmd, viewport );
	}
#endif
}

void RICmdSetScissor( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIRect_s *scissor )
{
	(void)dev;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		const VkRect2D vkScissor = RIToVKRect2D( scissor );
		vkCmdSetScissor( cmd->vk.cmd, 0, 1, &vkScissor );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		mtlc_render_command_encoder_set_scissor_rect( cmd->mtl.encoder, RIToMTLScissorRect( scissor ) );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdSetScissor( cmd, scissor );
	}
#endif
}

void RICmdBindVertexBuffer( struct RIDevice_s *dev, struct RICmd_s *cmd, uint32_t slot, const struct RIBuffer_s *buffer, uint64_t offset )
{
	(void)dev;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		assert( slot < Q_ARRAY_COUNT( cmd->vk.boundVertexBuffers ) );
		if( cmd->vk.boundVertexBuffers[slot] == buffer->vk.buffer && cmd->vk.boundVertexOffsets[slot] == offset )
			return;
		vkCmdBindVertexBuffers( cmd->vk.cmd, slot, 1, &buffer->vk.buffer, &offset );
		cmd->vk.boundVertexBuffers[slot] = buffer->vk.buffer;
		cmd->vk.boundVertexOffsets[slot] = offset;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		mtlc_render_command_encoder_set_vertex_buffer( cmd->mtl.encoder, buffer->mtl.buffer, offset, RI_MTL_VERTEX_BUFFER_BASE + slot );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdBindVertexBuffer( cmd, slot, buffer, offset );
	}
#endif
}

void RICmdBindIndexBuffer( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIBuffer_s *buffer, uint64_t offset, enum RIIndexType_e indexType )
{
	(void)dev;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( cmd->vk.boundIndexBuffer == buffer->vk.buffer && cmd->vk.boundIndexOffset == offset && cmd->vk.boundIndexType == (uint16_t)indexType )
			return;
		vkCmdBindIndexBuffer( cmd->vk.cmd, buffer->vk.buffer, offset, ri_vk_RIIndexTypeToVK( indexType ) );
		cmd->vk.boundIndexBuffer = buffer->vk.buffer;
		cmd->vk.boundIndexOffset = offset;
		cmd->vk.boundIndexType = (uint16_t)indexType;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		cmd->mtl.indexBuffer = buffer->mtl.buffer;
		cmd->mtl.indexOffset = offset;
		cmd->mtl.indexType = (uint8_t)indexType;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdBindIndexBuffer( cmd, buffer, offset, indexType );
	}
#endif
}

void RICmdBindPipeline( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIPipeline_s *pipeline )
{
	(void)dev;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( cmd->vk.boundPipeline == pipeline->vk.handle )
			return;
		vkCmdBindPipeline( cmd->vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->vk.handle );
		cmd->vk.boundPipeline = pipeline->vk.handle;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		cmd->mtl.topology = pipeline->topology;
		// A nil state means the program failed to build; skip the bind rather than assert so one bad
		// shader does not take the frame down.
		if( pipeline->mtl.state )
			mtlc_render_command_encoder_set_render_pipeline_state( cmd->mtl.encoder, mtlc_render_pipeline_state_from_id( pipeline->mtl.state ) );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdBindPipeline( cmd, pipeline );
	}
#endif
}

void RICmdDraw( struct RIDevice_s *dev, struct RICmd_s *cmd, uint32_t vertexNum, uint32_t instanceNum, uint32_t baseVertex, uint32_t baseInstance )
{
	(void)dev;
	// legal but pointless on Vulkan, a validation error on Metal
	if( vertexNum == 0 )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkCmdDraw( cmd->vk.cmd, vertexNum, Q_MAX( 1, instanceNum ), baseVertex, baseInstance );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		mtlc_render_command_encoder_draw_primitives( cmd->mtl.encoder, RITopologyToMTL( cmd->mtl.topology ), baseVertex, vertexNum, Q_MAX( 1, instanceNum ), baseInstance );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdDraw( cmd, vertexNum, Q_MAX( 1, instanceNum ), baseVertex, baseInstance );
	}
#endif
}

void RICmdDrawIndexed( struct RIDevice_s *dev, struct RICmd_s *cmd, uint32_t indexNum, uint32_t instanceNum, uint32_t baseIndex, int32_t baseVertex, uint32_t baseInstance )
{
	(void)dev;
	if( indexNum == 0 )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkCmdDrawIndexed( cmd->vk.cmd, indexNum, Q_MAX( 1, instanceNum ), baseIndex, baseVertex, baseInstance );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// drawIndexedPrimitives has no firstIndex parameter; fold baseIndex into the byte offset
		const uint64_t indexSize = ( cmd->mtl.indexType == RI_INDEX_TYPE_16 ) ? 2 : 4;
		mtlc_render_command_encoder_draw_indexed_primitives( cmd->mtl.encoder, RITopologyToMTL( cmd->mtl.topology ), indexNum, RIIndexTypeToMTL( cmd->mtl.indexType ),
															 cmd->mtl.indexBuffer, cmd->mtl.indexOffset + (uint64_t)baseIndex * indexSize, Q_MAX( 1, instanceNum ),
															 (mtlc_integer)baseVertex, baseInstance );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdDrawIndexed( cmd, indexNum, Q_MAX( 1, instanceNum ), baseIndex, baseVertex, baseInstance );
	}
#endif
}

void RICmdCopyTextureToBuffer( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RICopyTextureToBufferDesc_s *desc )
{
	(void)dev;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		{
			const VkBufferImageCopy region = {
				.bufferOffset = desc->bufferOffset,
				.bufferRowLength = desc->bufferRowLength,
				.bufferImageHeight = desc->bufferImageHeight,
				.imageSubresource = {
					.aspectMask = RI_VK_BarrierAspect( desc->aspect ),
					.mipLevel = desc->mipLevel,
					.baseArrayLayer = desc->baseArrayLayer,
					.layerCount = desc->layerCount ? desc->layerCount : 1,
				},
				.imageOffset = { desc->x, desc->y, desc->z },
				.imageExtent = { desc->width, desc->height, desc->depth ? desc->depth : 1 },
			};
			vkCmdCopyImageToBuffer( cmd->vk.cmd, desc->src->vk.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, desc->dst->vk.buffer, 1, &region );
			return;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdCopyTextureToBuffer( cmd, desc );
	}
#endif
}

void FreeRICmd( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIPool_s *pool )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		assert( cmd->vk.cmd );
		{
			if( cmd->vk.cmd ) {
				vkFreeCommandBuffers( dev->vk.device, pool->vk.pool, 1, &cmd->vk.cmd );
			}
			cmd->vk.cmd = VK_NULL_HANDLE;
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_FreeCmd( cmd );
	}
#endif
}

void ShutdownRIRenderer( void )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( g_renderer.vk.debugMessageUtils )
			vkDestroyDebugUtilsMessengerEXT( g_renderer.vk.instance, g_renderer.vk.debugMessageUtils, NULL );
		if( g_renderer.vk.instance )
			vkDestroyInstance( g_renderer.vk.instance, NULL );
		volkFinalize();
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_ShutdownRenderer();
	}
#endif
	memset( &g_renderer, 0, sizeof( g_renderer ) );
}

bool RIQueryMemoryStats( struct RIDevice_s *dev, struct RIMemoryStats_s *stats )
{
	memset( stats, 0, sizeof( *stats ) );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( !dev->vk.vmaAllocator )
			return false;
		const VkPhysicalDeviceMemoryProperties *props = NULL;
		vmaGetMemoryProperties( dev->vk.vmaAllocator, &props );
		// VMA only re-reads the driver's budget when the frame index moves (or after many allocations)
		vmaSetCurrentFrameIndex( dev->vk.vmaAllocator, ++dev->vk.memoryStatsQueries );
		VmaBudget budgets[VK_MAX_MEMORY_HEAPS] = { 0 };
		vmaGetHeapBudgets( dev->vk.vmaAllocator, budgets );
		for( uint32_t i = 0; i < props->memoryHeapCount; i++ ) {
			if( props->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ) {
				stats->localUsage += budgets[i].usage;
				stats->localBudget += budgets[i].budget;
			} else {
				stats->nonLocalUsage += budgets[i].usage;
				stats->nonLocalBudget += budgets[i].budget;
			}
			stats->allocatorBlockBytes += budgets[i].statistics.blockBytes;
			stats->allocatorAllocationBytes += budgets[i].statistics.allocationBytes;
		}
		stats->estimated = !dev->vk.memoryBudget;
		return true;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// Metal reports one figure for everything the device has allocated; there is no separate allocator.
		stats->localUsage = mtlc_device_current_allocated_size( dev->mtl.device );
		stats->localBudget = mtlc_device_recommended_max_working_set_size( dev->mtl.device );
		stats->allocatorBlockBytes = stats->allocatorAllocationBytes = stats->localUsage;
		return true;
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_QueryMemoryStats( dev, stats );
	}
#endif
	return false;
}

void WaitRIQueueIdle( struct RIDevice_s *device, struct RIQueue_s *queue )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VK_WrapResult( vkQueueWaitIdle( queue->vk.queue ) );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		// Metal has no idle wait, but a queue finishes its command buffers in the order they were committed
		void *pool = objc_autoreleasePoolPush();
		struct mtlc_command_buffer last = mtlc_command_queue_command_buffer( queue->mtl.queue );
		mtlc_command_buffer_commit( last );
		mtlc_command_buffer_wait_until_completed( last );
		objc_autoreleasePoolPop( pool );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_WaitQueueIdle( device, queue );
	}
#endif
}

int FreeRIDevice( struct RIDevice_s *dev )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		assert( dev );
		assert( dev->vk.vmaAllocator );
		assert( dev->vk.device );

		if( dev->vk.vmaAllocator ) {
			// vmaDestroyAllocator asserts if anything is still allocated; report what leaked first. The
			// per-block JSON carries sizes, which is usually enough to identify the resource.
			VmaTotalStatistics stats = { 0 };
			vmaCalculateStatistics( dev->vk.vmaAllocator, &stats );
			if( stats.total.statistics.allocationCount > 0 ) {
				Com_Printf( S_COLOR_RED "VMA LEAK: %u allocation(s) still live at device teardown, %llu bytes\n", stats.total.statistics.allocationCount,
							(unsigned long long)stats.total.statistics.allocationBytes );
				char *json = NULL;
				vmaBuildStatsString( dev->vk.vmaAllocator, &json, VK_TRUE );
				if( json ) {
					Com_Printf( "VMA LEAK: %s\n", json );
					vmaFreeStatsString( dev->vk.vmaAllocator, json );
				}
			}
			vmaDestroyAllocator( dev->vk.vmaAllocator );
		}
		vkDestroyDevice( dev->vk.device, NULL );

		dev->vk.device = NULL;
		dev->vk.vmaAllocator = NULL;
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		if( !mtlc_buffer_is_nil( dev->mtl.visibilityBuffer ) )
			mtlc_buffer_release( dev->mtl.visibilityBuffer );
		dev->mtl.visibilityBuffer = mtlc_buffer_from_id( NULL );
		dev->mtl.visibilityUsed = 0;
		arrfree( dev->mtl.accelStructures );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_FreeDevice( dev );
	}
#endif
	return RI_SUCCESS;
}

void InitRICommandRingBuffer( struct RIDevice_s *dev, struct RIQueue_s *queue, struct RICommandRingBuffer_s *ring, uint32_t poolCount, uint32_t cmdPerPool, bool syncPrimitives )
{
	assert( poolCount > 0 && poolCount <= RI_COMMAND_RING_POOL_COUNT );
	assert( cmdPerPool > 0 && cmdPerPool <= RI_COMMAND_RING_CMD_PER_POOL );
	memset( ring, 0, sizeof( struct RICommandRingBuffer_s ) );
	ring->poolCount = poolCount;
	ring->cmdPerPool = cmdPerPool;
	ring->syncPrimitive = syncPrimitives;

	ring->poolIndex = 0;
	ring->cmdIndex = 0;
	ring->fenceIndex = 0;

	for( uint32_t poolIndex = 0; poolIndex < ring->poolCount; poolIndex++ ) {
		InitRIPool( dev, &ring->pools[poolIndex], queue );
		for( uint32_t cmdIndex = 0; cmdIndex < ring->cmdPerPool; cmdIndex++ ) {
			InitRICmd( dev, &ring->pools[poolIndex], &ring->cmds[poolIndex][cmdIndex] );
#if ( DEVICE_IMPL_VULKAN )
			if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
				if( syncPrimitives ) {
					VkSemaphoreCreateInfo semaphoreCreateInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
					VK_WrapResult( vkCreateSemaphore( dev->vk.device, &semaphoreCreateInfo, NULL, &ring->vk.semaphores[poolIndex][cmdIndex] ) );

					VkFenceCreateInfo fenceCreateInfo = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
					VK_WrapResult( vkCreateFence( dev->vk.device, &fenceCreateInfo, NULL, &ring->vk.fences[poolIndex][cmdIndex] ) );
				}
			}
#endif
		}
	}
}

void FreeRICommandRingBuffer( struct RIDevice_s *dev, struct RICommandRingBuffer_s *ring )
{
	for( uint32_t poolIndex = 0; poolIndex < ring->poolCount; poolIndex++ ) {
		for( uint32_t cmdIndex = 0; cmdIndex < ring->cmdPerPool; cmdIndex++ ) {
			FreeRICmd( dev, &ring->cmds[poolIndex][cmdIndex], &ring->pools[poolIndex] );
#if ( DEVICE_IMPL_VULKAN )
			if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
				if( ring->syncPrimitive ) {
					vkDestroySemaphore( dev->vk.device, ring->vk.semaphores[poolIndex][cmdIndex], NULL );
					vkDestroyFence( dev->vk.device, ring->vk.fences[poolIndex][cmdIndex], NULL );
				}
			}
#endif
		}
		FreeRIPool( dev, &ring->pools[poolIndex] );
	}
}

void AdvanceRICommandRingBuffer( struct RICommandRingBuffer_s *ring )
{
	ring->poolIndex = ( ring->poolIndex + 1 ) % ring->poolCount;
	ring->cmdIndex = 0;
	ring->fenceIndex = 0;
}

struct RICommandRingElement_s GetRICommandRingElement( struct RIDevice_s *dev, struct RICommandRingBuffer_s *ring, uint32_t numCmds )
{
	struct RICommandRingElement_s result;
	memset( &result, 0, sizeof( struct RICommandRingElement_s ) );

	assert( numCmds <= ring->cmdPerPool );
	assert( numCmds + ring->cmdIndex <= ring->cmdPerPool );

	result.cmds = &ring->cmds[ring->poolIndex][ring->cmdIndex];
	result.numCmds = numCmds;
	result.pool = &ring->pools[ring->poolIndex];
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( ring->syncPrimitive ) {
			result.vk.semaphore = ring->vk.semaphores[ring->poolIndex][ring->fenceIndex];
			result.vk.fence = ring->vk.fences[ring->poolIndex][ring->fenceIndex];
		}
	}
#endif

	ring->fenceIndex += 1;
	ring->cmdIndex += numCmds;

	return result;
}

void WaitRICommandRingElement( struct RIDevice_s *dev, struct RICommandRingElement_s *element )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( element->vk.fence ) {
			VK_WrapResult( vkWaitForFences( dev->vk.device, 1, &element->vk.fence, VK_TRUE, UINT64_MAX ) );
		}
	}
#endif
}
