#include "ri_renderer.h"

#include "../qcommon/qcommon.h"
#include "stb_ds.h"

#include "ri_conversion.h"
#include "ri_conversion_mtl.h"
#include "ri_format.h"
#include "ri_mtl.h"
#include "ri_vk.h"
#include "ri_d3d12.h"

#if ( DEVICE_IMPL_VULKAN )
static int __VK_InitGraphicsPipeline( struct RIDevice_s *dev, const struct RIGraphicsPipelineInit_s *init, struct RIPipeline_s *pipeline )
{
	const struct RIGraphicsPipelineDesc_s *desc = init->desc;
	int result = RI_FAIL;

	VkVertexInputBindingDescription bindings[RI_MAX_VERTEX_BINDINGS];
	for( uint32_t i = 0; i < desc->bindingCount; i++ )
		bindings[i] = (VkVertexInputBindingDescription){ .binding = desc->bindings[i].binding, .stride = desc->bindings[i].stride, .inputRate = VK_VERTEX_INPUT_RATE_VERTEX };
	VkVertexInputAttributeDescription attributes[RI_MAX_VERTEX_ATTRIBUTES];
	for( uint32_t i = 0; i < desc->attributeCount; i++ ) {
		const struct RIVertexAttributeDesc_s *a = &desc->attributes[i];
		attributes[i] = (VkVertexInputAttributeDescription){ .location = a->location, .binding = a->binding, .format = RIFormatToVK( a->format ), .offset = a->offset };
	}
	VkPipelineVertexInputStateCreateInfo vertexInputState = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
	vertexInputState.vertexBindingDescriptionCount = desc->bindingCount;
	vertexInputState.pVertexBindingDescriptions = bindings;
	vertexInputState.vertexAttributeDescriptionCount = desc->attributeCount;
	vertexInputState.pVertexAttributeDescriptions = attributes;

	VkPipelineInputAssemblyStateCreateInfo inputAssemblyState = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
	inputAssemblyState.topology = ri_vk_RITopologyToVK( desc->topology );

	VkPipelineViewportStateCreateInfo viewportState = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
	viewportState.viewportCount = 1;
	viewportState.scissorCount = 1;

	VkPipelineRasterizationStateCreateInfo rasterizationState = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
	rasterizationState.polygonMode = VK_POLYGON_MODE_FILL;
	rasterizationState.cullMode = ri_vk_RICullModeToVK( desc->cullMode );
	rasterizationState.frontFace = desc->frontFaceCW ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
	rasterizationState.depthBiasEnable = desc->depthBiasEnable;
	rasterizationState.depthBiasConstantFactor = desc->depthBiasConstant;
	rasterizationState.depthBiasClamp = desc->depthBiasClamp;
	rasterizationState.depthBiasSlopeFactor = desc->depthBiasSlope;
	rasterizationState.lineWidth = 1.0f;

	VkPipelineMultisampleStateCreateInfo multisampleState = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
	multisampleState.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	const bool hasDepth = ( desc->depthFormat != (uint32_t)RI_FORMAT_UNKNOWN );
	VkPipelineDepthStencilStateCreateInfo depthStencilState = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
	depthStencilState.depthTestEnable = hasDepth && ( desc->depthCompare != RI_COMPARE_NONE );
	depthStencilState.depthWriteEnable = hasDepth && desc->depthWrite;
	depthStencilState.depthCompareOp = hasDepth ? ri_vk_RICompareOpToVK( desc->depthCompare ) : VK_COMPARE_OP_ALWAYS;
	depthStencilState.minDepthBounds = 0.0f;
	depthStencilState.maxDepthBounds = 1.0f;

	VkPipelineColorBlendAttachmentState blendAttachments[RI_MAX_COLOR_ATTACHMENTS] = { 0 };
	VkFormat colorFormats[RI_MAX_COLOR_ATTACHMENTS];
	for( uint32_t i = 0; i < desc->colorCount; i++ ) {
		colorFormats[i] = RIFormatToVK( desc->colorFormats[i] );
		blendAttachments[i].blendEnable = desc->blendEnable;
		blendAttachments[i].srcColorBlendFactor = ri_vk_RIBlendFactorToVK( desc->srcColor );
		blendAttachments[i].dstColorBlendFactor = ri_vk_RIBlendFactorToVK( desc->dstColor );
		blendAttachments[i].colorBlendOp = VK_BLEND_OP_ADD;
		blendAttachments[i].srcAlphaBlendFactor = ri_vk_RIBlendFactorToVK( desc->srcAlpha );
		blendAttachments[i].dstAlphaBlendFactor = ri_vk_RIBlendFactorToVK( desc->dstAlpha );
		blendAttachments[i].alphaBlendOp = VK_BLEND_OP_ADD;
		blendAttachments[i].colorWriteMask = ri_vk_RIColorWriteMaskToVK( desc->colorWriteMask );
	}
	VkPipelineColorBlendStateCreateInfo colorBlendState = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
	colorBlendState.attachmentCount = desc->colorCount;
	colorBlendState.pAttachments = blendAttachments;

	const VkDynamicState dynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo dynamicState = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
	dynamicState.dynamicStateCount = Q_ARRAY_COUNT( dynamicStates );
	dynamicState.pDynamicStates = dynamicStates;

	VkPipelineRenderingCreateInfo renderingInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
	renderingInfo.colorAttachmentCount = desc->colorCount;
	renderingInfo.pColorAttachmentFormats = colorFormats;
	renderingInfo.depthAttachmentFormat = RIFormatToVK( desc->depthFormat );
	renderingInfo.stencilAttachmentFormat = GetRIFormatProps( desc->depthFormat )->isStencil ? RIFormatToVK( desc->depthFormat ) : VK_FORMAT_UNDEFINED;

	const struct {
		VkShaderStageFlagBits stage;
		const void *code;
		size_t size;
	} stages[] = {
		{ VK_SHADER_STAGE_VERTEX_BIT, init->vk.vertexSpirv, init->vk.vertexSpirvSize },
		{ VK_SHADER_STAGE_FRAGMENT_BIT, init->vk.fragmentSpirv, init->vk.fragmentSpirvSize },
	};
	VkPipelineShaderStageCreateInfo stageInfo[Q_ARRAY_COUNT( stages )] = { 0 };
	bool modulesValid = true;
	for( size_t i = 0; i < Q_ARRAY_COUNT( stages ); i++ ) {
		assert( stages[i].code && stages[i].size );
		VkShaderModuleCreateInfo moduleInfo = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		moduleInfo.codeSize = stages[i].size;
		moduleInfo.pCode = stages[i].code;
		stageInfo[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stageInfo[i].stage = stages[i].stage;
		stageInfo[i].pName = "main";
		if( !VK_WrapResult( vkCreateShaderModule( dev->vk.device, &moduleInfo, NULL, &stageInfo[i].module ) ) )
			modulesValid = false;
	}

	if( modulesValid ) {
		VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
		info.pNext = &renderingInfo;
		info.stageCount = Q_ARRAY_COUNT( stages );
		info.pStages = stageInfo;
		info.pVertexInputState = &vertexInputState;
		info.pInputAssemblyState = &inputAssemblyState;
		info.pViewportState = &viewportState;
		info.pRasterizationState = &rasterizationState;
		info.pMultisampleState = &multisampleState;
		info.pDepthStencilState = &depthStencilState;
		info.pColorBlendState = desc->colorCount ? &colorBlendState : NULL;
		info.pDynamicState = &dynamicState;
		info.layout = init->vk.layout;
		info.basePipelineIndex = -1;
		if( VK_WrapResult( vkCreateGraphicsPipelines( dev->vk.device, init->vk.cache, 1, &info, NULL, &pipeline->vk.handle ) ) ) {
			RI_VK_SetObjectName( dev->vk.device, VK_OBJECT_TYPE_PIPELINE, (uint64_t)pipeline->vk.handle, init->name );
			result = RI_SUCCESS;
		}
	}

	for( size_t i = 0; i < Q_ARRAY_COUNT( stages ); i++ ) {
		if( stageInfo[i].module )
			vkDestroyShaderModule( dev->vk.device, stageInfo[i].module, NULL );
	}
	return result;
}
#endif

#if ( DEVICE_IMPL_MTL )
// Cull mode, winding, depth bias and depth test/write are encoder state on Metal, so they are not part of
// the object built here; whoever binds the pipeline applies them.
static int __MTL_InitGraphicsPipeline( struct RIDevice_s *dev, const struct RIGraphicsPipelineInit_s *init, struct RIPipeline_s *pipeline )
{
	const struct RIGraphicsPipelineDesc_s *state = init->desc;
	if( mtlc_function_is_nil( init->mtl.vertexFn ) )
		return RI_FAIL;

	struct mtlc_vertex_descriptor vertexDesc = mtlc_vertex_descriptor_new();
	struct mtlc_vertex_attribute_descriptor_array attrArray = mtlc_vertex_descriptor_attributes( vertexDesc );
	struct mtlc_vertex_buffer_layout_descriptor_array layoutArray = mtlc_vertex_descriptor_layouts( vertexDesc );
	for( uint32_t i = 0; i < state->attributeCount; i++ ) {
		const struct RIVertexAttributeDesc_s *a = &state->attributes[i];
		struct mtlc_vertex_attribute_descriptor attr = mtlc_vertex_attribute_descriptor_array_object( attrArray, a->location );
		mtlc_vertex_attribute_descriptor_set_format( attr, RIFormatToMTLVertex( a->format ) );
		mtlc_vertex_attribute_descriptor_set_offset( attr, a->offset );
		mtlc_vertex_attribute_descriptor_set_buffer_index( attr, RI_MTL_VERTEX_BUFFER_BASE + a->binding );
	}
	for( uint32_t i = 0; i < state->bindingCount; i++ ) {
		struct mtlc_vertex_buffer_layout_descriptor layout = mtlc_vertex_buffer_layout_descriptor_array_object( layoutArray, RI_MTL_VERTEX_BUFFER_BASE + state->bindings[i].binding );
		mtlc_vertex_buffer_layout_descriptor_set_stride( layout, state->bindings[i].stride );
		mtlc_vertex_buffer_layout_descriptor_set_step_function( layout, MTLC_VERTEX_STEP_FUNCTION_PER_VERTEX );
		mtlc_vertex_buffer_layout_descriptor_set_step_rate( layout, 1 );
	}

	struct mtlc_render_pipeline_descriptor desc = mtlc_render_pipeline_descriptor_init();
	mtlc_render_pipeline_descriptor_set_vertex_function( desc, init->mtl.vertexFn );
	if( !mtlc_function_is_nil( init->mtl.fragmentFn ) )
		mtlc_render_pipeline_descriptor_set_fragment_function( desc, init->mtl.fragmentFn );
	mtlc_render_pipeline_descriptor_set_vertex_descriptor( desc, vertexDesc );

	struct mtlc_render_pipeline_color_attachment_descriptor_array colorArray = mtlc_render_pipeline_descriptor_color_attachments( desc );
	for( uint32_t i = 0; i < state->colorCount; i++ ) {
		struct mtlc_render_pipeline_color_attachment_descriptor att = mtlc_render_pipeline_color_attachment_descriptor_array_object( colorArray, i );
		mtlc_render_pipeline_color_attachment_descriptor_set_pixel_format( att, RIFormatToMTL( state->colorFormats[i] ) );
		mtlc_render_pipeline_color_attachment_descriptor_set_write_mask( att, RIColorWriteMaskToMTL( state->colorWriteMask ) );
		mtlc_render_pipeline_color_attachment_descriptor_set_blending_enabled( att, state->blendEnable );
		if( state->blendEnable ) {
			mtlc_render_pipeline_color_attachment_descriptor_set_rgb_blend_factors( att, RIBlendFactorToMTL( state->srcColor ), RIBlendFactorToMTL( state->dstColor ) );
			mtlc_render_pipeline_color_attachment_descriptor_set_alpha_blend_factors( att, RIBlendFactorToMTL( state->srcAlpha ), RIBlendFactorToMTL( state->dstAlpha ) );
			mtlc_render_pipeline_color_attachment_descriptor_set_blend_operations( att, MTLC_BLEND_OPERATION_ADD, MTLC_BLEND_OPERATION_ADD );
		}
	}
	if( state->depthFormat != RI_FORMAT_UNKNOWN )
		mtlc_render_pipeline_descriptor_set_depth_attachment_pixel_format( desc, RIFormatToMTL( state->depthFormat ) );

	// without a label every pipeline shows up unnamed in an Xcode GPU capture
	if( init->name )
		mtlc_render_pipeline_descriptor_set_label( desc, ns_string_from_utf8( init->name ) );

	struct ns_error err = ns_error_from_id( NULL );
	struct mtlc_render_pipeline_state object = mtlc_device_new_render_pipeline_state( dev->mtl.device, desc, &err );
	// `desc` came from _init, so it is caller-owned and has to go back on both paths. The vertex
	// descriptor does not: mtlc_vertex_descriptor_new returns an autoreleased object.
	mtlc_render_pipeline_descriptor_release( desc );
	if( mtlc_render_pipeline_state_is_nil( object ) ) {
		Com_Printf( S_COLOR_YELLOW "MTLRenderPipelineState failed (%s): %s\n", init->name ? init->name : "<unnamed>",
					ns_error_is_nil( err ) ? "unknown" : ns_string_utf8( ns_error_localized_description( err ) ) );
		return RI_FAIL;
	}
	pipeline->mtl.state = object.obj;
	return RI_SUCCESS;
}
#endif

int InitRIGraphicsPipeline( struct RIDevice_s *dev, const struct RIGraphicsPipelineInit_s *init, struct RIPipeline_s *pipeline )
{
	memset( pipeline, 0, sizeof( *pipeline ) );
	pipeline->topology = init->desc->topology;
	assert( init->desc->bindingCount <= RI_MAX_VERTEX_BINDINGS );
	assert( init->desc->attributeCount <= RI_MAX_VERTEX_ATTRIBUTES );
	assert( init->desc->colorCount <= RI_MAX_COLOR_ATTACHMENTS );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) )
		return __VK_InitGraphicsPipeline( dev, init, pipeline );
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		return __MTL_InitGraphicsPipeline( dev, init, pipeline );
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_InitGraphicsPipeline( dev, init, pipeline );
	}
#endif
	return RI_FAIL;
}

bool IsRIPipelineValid( const struct RIPipeline_s *pipeline )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) )
		return pipeline->vk.handle != VK_NULL_HANDLE;
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		return pipeline->mtl.state != NULL;
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return pipeline->d3d12.pipeline != NULL;
	}
#endif
	return false;
}

void FreeRIPipeline( struct RIDevice_s *dev, struct RIPipeline_s *pipeline )
{
	if( !IsRIPipelineValid( pipeline ) )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) )
		vkDestroyPipeline( dev->vk.device, pipeline->vk.handle, NULL );
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		mtlc_render_pipeline_state_release( mtlc_render_pipeline_state_from_id( pipeline->mtl.state ) );
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_FreePipeline( pipeline->d3d12.pipeline );
	}
#endif
	memset( pipeline, 0, sizeof( *pipeline ) );
}

void RIDeferFreePipeline( struct RIFree_s **freeList, struct RIPipeline_s *pipeline )
{
	if( IsRIPipelineValid( pipeline ) ) {
		const struct RIFree_s entry = { .type = RI_FREE_PIPELINE, .pipeline = *pipeline };
		arrpush( *freeList, entry );
	}
	memset( pipeline, 0, sizeof( *pipeline ) );
}
