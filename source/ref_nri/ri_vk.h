#ifndef RI_VK_H
#define RI_VK_H

#include "ri_types.h"
#include "ri_format.h"

#if DEVICE_IMPL_VULKAN
#define RI_VK_DESCRIPTOR_IS_IMAGE( desc ) ( ( desc ).type == RI_DESCRIPTOR_TYPE_SAMPLER || ( desc ).type == RI_DESCRIPTOR_TYPE_STORAGE_IMAGE || ( desc ).type == RI_DESCRIPTOR_TYPE_SAMPLED_IMAGE )

// Backend-neutral RIDescriptorType_e -> VkDescriptorType, applied only at descriptor-set write time.
static inline VkDescriptorType RI_VK_BindlessDescriptorType( uint8_t type )
{
	switch( (enum RIDescriptorType_e)type ) {
		case RI_DESCRIPTOR_TYPE_SAMPLED_IMAGE: return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
		case RI_DESCRIPTOR_TYPE_STORAGE_IMAGE: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		case RI_DESCRIPTOR_TYPE_SAMPLER: return VK_DESCRIPTOR_TYPE_SAMPLER;
		case RI_DESCRIPTOR_TYPE_UNIFORM_BUFFER: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
		case RI_DESCRIPTOR_TYPE_STORAGE_BUFFER: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		case RI_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE: return VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
	}
	return VK_DESCRIPTOR_TYPE_MAX_ENUM;
}

// state is a set of RIResourceState_e bits. GENERAL wins over the optimal layouts: a state that mixes
// storage access with anything else (e.g. a sampled view of a storage image) can only be satisfied by
// the GENERAL layout, so the order of these tests is load-bearing.
static inline VkImageLayout RI_VK_ResourceStateToImageLayout( uint32_t state )
{
	if( state & ( RI_RESOURCE_STATE_GENERAL | RI_RESOURCE_STATE_STORAGE_READ | RI_RESOURCE_STATE_STORAGE_WRITE | RI_RESOURCE_STATE_CLEAR_STORAGE ) )
		return VK_IMAGE_LAYOUT_GENERAL;
	if( state & ( RI_RESOURCE_STATE_RENDER_TARGET | RI_RESOURCE_STATE_RENDER_TARGET_READ ) )
		return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	if( state & RI_RESOURCE_STATE_DEPTH_WRITE )
		return VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
	if( state & RI_RESOURCE_STATE_DEPTH_READ )
		return VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL;
	if( state & RI_RESOURCE_STATE_SHADER_RESOURCE )
		return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	if( state & RI_RESOURCE_STATE_COPY_SRC )
		return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	if( state & RI_RESOURCE_STATE_COPY_DST )
		return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	if( state & RI_RESOURCE_STATE_PRESENT )
		return VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	// UNDEFINED, or buffer-only / accel states that carry no image layout.
	return VK_IMAGE_LAYOUT_UNDEFINED;
}

// Aspect-aware variant for images: when a barrier or attachment covers stencil, the depth states select
// the stencil-only or combined layouts. COLOR and DEPTH share the mapping above.
static inline VkImageLayout RI_VK_ResourceStateToImageAspectLayout( uint32_t state, uint8_t aspect )
{
	const VkImageLayout layout = RI_VK_ResourceStateToImageLayout( state );
	if( aspect == RI_BARRIER_ASPECT_STENCIL ) {
		if( layout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL )
			return VK_IMAGE_LAYOUT_STENCIL_ATTACHMENT_OPTIMAL;
		if( layout == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL )
			return VK_IMAGE_LAYOUT_STENCIL_READ_ONLY_OPTIMAL;
	} else if( aspect == RI_BARRIER_ASPECT_DEPTH_STENCIL ) {
		if( layout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL )
			return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		if( layout == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL )
			return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
	}
	return layout;
}

static inline VkAccessFlags2 RI_VK_ResourceStateToAccess( uint32_t state )
{
	VkAccessFlags2 access = VK_ACCESS_2_NONE;
	if( state & RI_RESOURCE_STATE_GENERAL )
		access |= VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
	if( state & RI_RESOURCE_STATE_RENDER_TARGET )
		access |= VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	if( state & RI_RESOURCE_STATE_RENDER_TARGET_READ )
		access |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	if( state & RI_RESOURCE_STATE_DEPTH_WRITE )
		access |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	if( state & RI_RESOURCE_STATE_DEPTH_READ )
		access |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
	if( state & RI_RESOURCE_STATE_SHADER_RESOURCE )
		access |= VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT;
	if( state & RI_RESOURCE_STATE_STORAGE_READ )
		access |= VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
	if( state & RI_RESOURCE_STATE_STORAGE_WRITE )
		access |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
	if( state & RI_RESOURCE_STATE_COPY_SRC )
		access |= VK_ACCESS_2_TRANSFER_READ_BIT;
	if( state & RI_RESOURCE_STATE_COPY_DST )
		access |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
	if( state & RI_RESOURCE_STATE_INDIRECT_ARGUMENT )
		access |= VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
	if( state & RI_RESOURCE_STATE_VERTEX_BUFFER )
		access |= VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT;
	if( state & RI_RESOURCE_STATE_INDEX_BUFFER )
		access |= VK_ACCESS_2_INDEX_READ_BIT;
	if( state & RI_RESOURCE_STATE_CONSTANT_BUFFER )
		access |= VK_ACCESS_2_UNIFORM_READ_BIT;
	if( state & RI_RESOURCE_STATE_ACCEL_READ )
		access |= VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
	if( state & RI_RESOURCE_STATE_ACCEL_WRITE )
		access |= VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
	if( state & RI_RESOURCE_STATE_ACCEL_BUILD_INPUT )
		access |= VK_ACCESS_2_SHADER_READ_BIT;
	if( state & RI_RESOURCE_STATE_CLEAR_STORAGE )
		access |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
	if( state & RI_RESOURCE_STATE_HOST_READ )
		access |= VK_ACCESS_2_HOST_READ_BIT;
	return access;
}

// Source-side access of a barrier. An ALL_COMMANDS hint waits for work the state doesn't describe, so its
// writes have to be made available as well.
static inline VkAccessFlags2 RI_VK_BarrierSourceAccess( uint32_t hint, uint32_t state )
{
	VkAccessFlags2 access = RI_VK_ResourceStateToAccess( state );
	if( hint & RI_BARRIER_STAGE_ALL_COMMANDS )
		access |= VK_ACCESS_2_MEMORY_WRITE_BIT;
	// attachment stages only ever write one way, so naming one covers its earlier writes too
	if( hint & RI_BARRIER_STAGE_COLOR_ATTACHMENT )
		access |= VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	if( hint & RI_BARRIER_STAGE_DEPTH_STENCIL )
		access |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	return access;
}

static inline VkPipelineStageFlags2 RI_VK_ResourceStateToStages( uint32_t state )
{
	VkPipelineStageFlags2 flags = VK_PIPELINE_STAGE_2_NONE;
	if( state & ( RI_RESOURCE_STATE_GENERAL | RI_RESOURCE_STATE_SHADER_RESOURCE | RI_RESOURCE_STATE_STORAGE_READ |
	              RI_RESOURCE_STATE_STORAGE_WRITE | RI_RESOURCE_STATE_CONSTANT_BUFFER ) )
		flags |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	if( state & ( RI_RESOURCE_STATE_RENDER_TARGET | RI_RESOURCE_STATE_RENDER_TARGET_READ ) )
		flags |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	if( state & ( RI_RESOURCE_STATE_DEPTH_WRITE | RI_RESOURCE_STATE_DEPTH_READ ) )
		flags |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	if( state & ( RI_RESOURCE_STATE_COPY_SRC | RI_RESOURCE_STATE_COPY_DST ) )
		flags |= VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT;
	if( state & RI_RESOURCE_STATE_INDIRECT_ARGUMENT )
		flags |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
	if( state & ( RI_RESOURCE_STATE_VERTEX_BUFFER | RI_RESOURCE_STATE_INDEX_BUFFER ) )
		flags |= VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
	if( state & RI_RESOURCE_STATE_CLEAR_STORAGE )
		flags |= VK_PIPELINE_STAGE_2_CLEAR_BIT;
	if( state & RI_RESOURCE_STATE_HOST_READ )
		flags |= VK_PIPELINE_STAGE_2_HOST_BIT;
	// Tracing in a shader has to name its stage: that is only legal with the ray query feature enabled.
	if( state & ( RI_RESOURCE_STATE_ACCEL_READ | RI_RESOURCE_STATE_ACCEL_WRITE | RI_RESOURCE_STATE_ACCEL_BUILD_INPUT ) )
		flags |= VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
	// UNDEFINED / PRESENT contribute no stages; that is what RI_BARRIER_STAGE_COLOR_ATTACHMENT exists
	// to work around on the first barrier after a swapchain acquire.
	return flags;
}

// hint is a set of RIBarrierStages_e bits; RI_BARRIER_STAGE_NONE derives from stateFallback instead.
// A hint only narrows the shader stages: the fixed-function stages the state's accesses require
// (attachment output, depth tests, vertex input, ...) are always ORed in from the state, otherwise a
// shader-stage hint on e.g. a render-target barrier yields an access/stage mismatch
// (VUID-VkImageMemoryBarrier2-srcAccessMask-03911/03893).
static inline VkPipelineStageFlags2 RI_VK_BarrierStages( uint32_t hint, uint32_t stateFallback )
{
	if( hint == RI_BARRIER_STAGE_NONE )
		return RI_VK_ResourceStateToStages( stateFallback );

	if( hint & RI_BARRIER_STAGE_ALL_COMMANDS ) {
		// covers every device stage; HOST is the one stage it does not include
		const bool host = ( hint & RI_BARRIER_STAGE_HOST ) || ( stateFallback & RI_RESOURCE_STATE_HOST_READ );
		return VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | ( host ? VK_PIPELINE_STAGE_2_HOST_BIT : VK_PIPELINE_STAGE_2_NONE );
	}

	VkPipelineStageFlags2 flags = VK_PIPELINE_STAGE_2_NONE;
	if( stateFallback & ( RI_RESOURCE_STATE_RENDER_TARGET | RI_RESOURCE_STATE_RENDER_TARGET_READ ) )
		flags |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	if( stateFallback & ( RI_RESOURCE_STATE_DEPTH_WRITE | RI_RESOURCE_STATE_DEPTH_READ ) )
		flags |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	if( ( stateFallback & ( RI_RESOURCE_STATE_COPY_SRC | RI_RESOURCE_STATE_COPY_DST ) ) &&
		( hint & ( RI_BARRIER_STAGE_COPY | RI_BARRIER_STAGE_BLIT | RI_BARRIER_STAGE_CLEAR ) ) == 0 )
		flags |= VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT;
	if( stateFallback & RI_RESOURCE_STATE_CLEAR_STORAGE )
		flags |= VK_PIPELINE_STAGE_2_CLEAR_BIT;
	if( stateFallback & RI_RESOURCE_STATE_INDIRECT_ARGUMENT )
		flags |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
	if( stateFallback & ( RI_RESOURCE_STATE_VERTEX_BUFFER | RI_RESOURCE_STATE_INDEX_BUFFER ) )
		flags |= VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
	if( stateFallback & RI_RESOURCE_STATE_HOST_READ )
		flags |= VK_PIPELINE_STAGE_2_HOST_BIT;

	// only a build writes a structure or reads its inputs; ACCEL_READ belongs to whichever stage was named
	if( ( stateFallback & ( RI_RESOURCE_STATE_ACCEL_WRITE | RI_RESOURCE_STATE_ACCEL_BUILD_INPUT ) ) || ( hint & RI_BARRIER_STAGE_ACCEL_BUILD ) )
		flags |= VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;

	if( hint & RI_BARRIER_STAGE_VERTEX )
		flags |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
	if( hint & RI_BARRIER_STAGE_FRAGMENT )
		flags |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
	if( hint & RI_BARRIER_STAGE_COMPUTE )
		flags |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	if( hint & RI_BARRIER_STAGE_DRAW_INDIRECT )
		flags |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
	if( hint & RI_BARRIER_STAGE_COPY )
		flags |= VK_PIPELINE_STAGE_2_COPY_BIT;
	if( hint & RI_BARRIER_STAGE_BLIT )
		flags |= VK_PIPELINE_STAGE_2_BLIT_BIT;
	if( hint & RI_BARRIER_STAGE_CLEAR )
		flags |= VK_PIPELINE_STAGE_2_CLEAR_BIT;
	if( hint & RI_BARRIER_STAGE_COLOR_ATTACHMENT )
		flags |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	if( hint & RI_BARRIER_STAGE_DEPTH_STENCIL )
		flags |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	if( hint & RI_BARRIER_STAGE_HOST )
		flags |= VK_PIPELINE_STAGE_2_HOST_BIT;
	return flags;
}

static inline VkImageAspectFlags RI_VK_BarrierAspect( uint8_t aspect )
{
	switch( (enum RIBarrierAspect_e)aspect ) {
		case RI_BARRIER_ASPECT_COLOR: return VK_IMAGE_ASPECT_COLOR_BIT;
		case RI_BARRIER_ASPECT_DEPTH: return VK_IMAGE_ASPECT_DEPTH_BIT;
		case RI_BARRIER_ASPECT_STENCIL: return VK_IMAGE_ASPECT_STENCIL_BIT;
		case RI_BARRIER_ASPECT_DEPTH_STENCIL: return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
	}
	return VK_IMAGE_ASPECT_COLOR_BIT;
}

// clearColor may be NULL for transparent black
static inline void RI_VK_FillColorAttachment( VkRenderingAttachmentInfo *info, struct RITextureView_s view, bool attachAndClear, const float clearColor[4] )
{
	info->sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	info->pNext = NULL;
	info->imageView = view.vk.image;
	info->imageLayout = RI_VK_ResourceStateToImageAspectLayout( RI_RESOURCE_STATE_RENDER_TARGET, RI_BARRIER_ASPECT_COLOR );
	info->resolveMode = VK_RESOLVE_MODE_NONE;
	info->resolveImageView = VK_NULL_HANDLE;
	info->resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	info->loadOp = attachAndClear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
	info->storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	for( size_t i = 0; i < 4; i++ )
		info->clearValue.color.float32[i] = clearColor ? clearColor[i] : 0.0f;
}

static inline void RI_VK_FillDepthAttachment( VkRenderingAttachmentInfo *info, struct RITextureView_s view, bool attachAndClear )
{
	info->sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	info->pNext = NULL;
	info->imageView = view.vk.image;
	info->imageLayout = RI_VK_ResourceStateToImageAspectLayout( RI_RESOURCE_STATE_DEPTH_WRITE, RI_BARRIER_ASPECT_DEPTH );
	info->resolveMode = VK_RESOLVE_MODE_NONE;
	info->resolveImageView = VK_NULL_HANDLE;
	info->resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	info->loadOp = attachAndClear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
	info->storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	info->clearValue.depthStencil.depth = 1.0f;
}

// Labels a Vulkan object for validation messages and capture tools; a no-op without VK_EXT_debug_utils.
static inline void RI_VK_SetObjectName( VkDevice device, VkObjectType type, uint64_t handle, const char *name )
{
	if( !vkSetDebugUtilsObjectNameEXT || !handle || !name )
		return;
	VkDebugUtilsObjectNameInfoEXT nameInfo = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT, NULL, type, handle, name };
	vkSetDebugUtilsObjectNameEXT( device, &nameInfo );
}

static inline VkRect2D RI_VK_ClampRect2D( VkRect2D area, VkRect2D bounds )
{
	const int64_t minX = bounds.offset.x;
	const int64_t minY = bounds.offset.y;
	const int64_t maxX = (int64_t)bounds.offset.x + (int64_t)bounds.extent.width;
	const int64_t maxY = (int64_t)bounds.offset.y + (int64_t)bounds.extent.height;

	int64_t x0 = area.offset.x;
	int64_t y0 = area.offset.y;
	int64_t x1 = x0 + (int64_t)area.extent.width;
	int64_t y1 = y0 + (int64_t)area.extent.height;

	if( x0 < minX ) x0 = minX;
	if( y0 < minY ) y0 = minY;
	if( x1 > maxX ) x1 = maxX;
	if( y1 > maxY ) y1 = maxY;

	VkRect2D out = { { 0, 0 }, { 0, 0 } };
	if( x1 > x0 && y1 > y0 ) {
		out.offset.x = (int32_t)x0;
		out.offset.y = (int32_t)y0;
		out.extent.width = (uint32_t)( x1 - x0 );
		out.extent.height = (uint32_t)( y1 - y0 );
	}
	return out;
}

// Mid-pass clear of the first colorNum color attachments (clearColor NULL => transparent black) and/or depth.
static inline void RI_VK_CmdClearAttachments( VkCommandBuffer cmd, VkRect2D rect, VkRect2D bounds, uint32_t colorNum, const float clearColor[4], bool clearDepth )
{
	rect = RI_VK_ClampRect2D( rect, bounds );
	if( rect.extent.width == 0 || rect.extent.height == 0 )
		return;
	VkClearAttachment attachments[9] = { 0 };
	uint32_t num = 0;
	assert( colorNum < Q_ARRAY_COUNT( attachments ) );
	for( uint32_t i = 0; i < colorNum; i++, num++ ) {
		attachments[num].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		attachments[num].colorAttachment = i;
		for( size_t c = 0; c < 4; c++ )
			attachments[num].clearValue.color.float32[c] = clearColor ? clearColor[c] : 0.0f;
	}
	if( clearDepth ) {
		attachments[num].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
		attachments[num].clearValue.depthStencil.depth = 1.0f;
		num++;
	}
	const VkClearRect clearRect = { .rect = rect, .baseArrayLayer = 0, .layerCount = 1 };
	if( num > 0 )
		vkCmdClearAttachments( cmd, num, attachments, 1, &clearRect );
}

const VkFormat RIFormatToVK(uint32_t format);
const enum RI_Format_e VKToRIFormat(VkFormat);  

#endif

#endif
