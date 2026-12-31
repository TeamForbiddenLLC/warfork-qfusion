#include "r_frame_cmd_buffer.h"

#include "r_local.h"
#include "r_resource.h"

#include "r_model.h"

#include "ri_conversion.h"
#include "ri_renderer.h"
#include "ri_vk.h"
#include "ri_d3d12.h"
#include "ri_conversion_mtl.h"
#include "ri_types.h"
#include "stb_ds.h"
#include "qhash.h"

void FR_CmdResetCmdState( struct FrameState_s *cmd, enum CmdStateResetBits bits )
{
	memset( cmd->vertexBuffers, 0, sizeof( struct RIBuffer_s ) * MAX_VERTEX_BINDINGS );
	cmd->dirtyVertexBuffers = 0;
}

void FR_CmdSetDepthRangeAll(struct FrameState_s *cmd, float depthMin, float depthMax) {
	assert(cmd);
	cmd->viewport.depthMin = depthMin;
	cmd->viewport.depthMax = depthMax;
	cmd->dirty |= CMD_DIRT_VIEWPORT;
}

void FR_CmdSetScissor( struct FrameState_s *cmd, const struct RIRect_s scissors )
{
	assert(cmd);
	cmd->scissor = scissors;
	cmd->dirty |= CMD_DIRT_SCISSOR;
}

void FR_CmdSetViewport( struct FrameState_s *cmd, const struct RIViewport_s viewport )
{
	assert(cmd);
	cmd->viewport = viewport;
	cmd->dirty |= CMD_DIRT_VIEWPORT;
}

void FR_CmdSetIndexBuffer( struct FrameState_s *cmd, struct RIBuffer_s* buffer, uint64_t offset, enum RIIndexType_e indexType )
{
	assert(cmd);
	cmd->dirty |= CMD_DIRT_INDEX_BUFFER;
	cmd->indexType = indexType;
	cmd->indexBufferOffset = offset;
	cmd->indexBuffer = *buffer;
}

void FR_CmdSetVertexBuffer( struct FrameState_s *cmd, uint32_t slot, struct RIBuffer_s *buffer, uint64_t offset )
{
	assert(cmd);
	assert( slot < MAX_VERTEX_BINDINGS );
	cmd->dirtyVertexBuffers |= ( 0x1 << slot );
	cmd->offsets[slot] = offset;
	cmd->vertexBuffers[slot] = *buffer;
}

void FR_CmdResetCommandState( struct FrameState_s *cmd, enum CmdResetBits bits)
{
	if(bits & CMD_RESET_INDEX_BUFFER) {
		cmd->dirty &= ~CMD_DIRT_INDEX_BUFFER;
	}
	if(bits & CMD_RESET_VERTEX_BUFFER) {
		cmd->dirtyVertexBuffers = 0;
	}
	if(bits & CMD_RESET_DEFAULT_PIPELINE_LAYOUT ) {
		cmd->pipeline.colorSrcFactor = RI_BLEND_ONE;
		cmd->pipeline.colorDstFactor = RI_BLEND_ZERO;
		cmd->pipeline.colorWriteMask = RI_COLOR_WRITE_RGB;
		cmd->pipeline.colorBlendEnabled = false;
		cmd->pipeline.flippedViewport = false;
		cmd->pipeline.frontFace = false;
		cmd->pipeline.depthWrite = false;
		cmd->pipeline.cullMode = RI_CULL_MODE_FRONT;
		cmd->pipeline.depthBiasConstant = 0.0f;
		cmd->pipeline.depthBiasClamp = 0.0f;
		cmd->pipeline.depthBiasSlope = 0.0f;
		cmd->pipeline.compareFunc = RI_COMPARE_ALWAYS;
	}
	
}

void UpdateFrameUBO( struct FrameState_s *cmd, struct RIDescriptor_s *req, void *data, size_t size )
{
	struct r_frame_set_s *activeSet = R_GetActiveFrameSet();
	const hash_t hash = hash_data_hsieh( HASH_INITIAL_VALUE + rsh.frameSetCount, data, size );
	if( req->cookie != hash ) {
		req->cookie = hash;
		struct RIBufferScratchAllocReq_s scratchReq = RIAllocBufferFromScratchAlloc( &rsh.device, &activeSet->uboScratchAlloc, size );
		if( !scratchReq.pMappedAddress ) {
			// Out of memory (already logged): leave the descriptor as it was and force a retry next time.
			req->cookie = 0;
			return;
		}
		// Scratch UBOs reuse the same backing buffer handle each frame at varying offsets, so the buffer's
		// handle is not a stable identity; the content hash above IS the cookie (set directly, not via a
		// builder — RIDescriptorUniformBuffer needs an RIBuffer_s, which the scratch allocator doesn't expose).
		req->type = RI_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
#if ( DEVICE_IMPL_VULKAN )
		if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
			req->vk.buffer.buffer = scratchReq.block.vk.buffer;
			req->vk.buffer.offset = scratchReq.bufferOffset;
			req->vk.buffer.range = size;
		}
#endif
#if ( DEVICE_IMPL_MTL )
		if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
			req->mtl.buffer = scratchReq.block.mtl.buffer;
			req->mtl.offset = scratchReq.bufferOffset;
			req->mtl.range = size;
		}
#endif
#if ( DEVICE_IMPL_D3D12 )
		if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
			req->d3d12.gpuAddress = scratchReq.block.d3d12.buffer.d3d12.gpuAddress + scratchReq.bufferOffset;
			req->d3d12.range = size;
		}
#endif
		memcpy( (uint8_t*)scratchReq.pMappedAddress + scratchReq.bufferOffset, data, size );
		RIFinishScrachReq( &rsh.device, &scratchReq );
	}
}

void FR_ConfigurePipelineAttachment( struct pipeline_desc_s *desc, enum RI_Format_e *formats, size_t numAttachment, enum RI_Format_e depthFormat ) {
	assert(desc);
	assert( numAttachment <= Q_ARRAY_COUNT( desc->colorAttachments ) );
	desc->numColorsAttachments = numAttachment;
	for(size_t i = 0; i < numAttachment; i++) {
		desc->colorAttachments[i] = formats[i];
	}
	desc->depthFormat = depthFormat;
}

void FR_CmdBeginRendering( struct RIDevice_s *device, struct FrameState_s *cmd, const struct RIRenderingDesc_s *desc )
{
	assert( cmd );
	cmd->activeRendering = *desc;
	RICmdBeginRendering( device, &cmd->handle, desc );

	// Re-dirty everything the draw path flushes lazily. Only slots holding a live buffer are marked:
	// re-binding an empty slot would hand Metal a nil buffer. Redundant but harmless on Vulkan, which
	// keeps both backends on one code path rather than making Metal a special case at the call sites.
	cmd->dirty |= CMD_DIRT_VIEWPORT | CMD_DIRT_SCISSOR;
	if( IsRIBufferValid( &cmd->indexBuffer ) )
		cmd->dirty |= CMD_DIRT_INDEX_BUFFER;
	for( uint32_t slot = 0; slot < MAX_VERTEX_BINDINGS; slot++ ) {
		if( IsRIBufferValid( &cmd->vertexBuffers[slot] ) )
			cmd->dirtyVertexBuffers |= ( 0x1u << slot );
	}
}

void FR_CmdClearAttachments( struct FrameState_s *cmd, bool clearColors, const float clearColor[4], bool clearDepth )
{
	assert( cmd );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		if( cmd->pipeline.numColorsAttachments == 0 )
			return;
		if( cmd->viewport.width <= 0.0f || cmd->viewport.height <= 0.0f )
			return;
		const VkRect2D bounds = {
			{ 0, 0 },
			{
				cmd->activeRendering.width ? cmd->activeRendering.width : rsh.swapchain.width,
				cmd->activeRendering.height ? cmd->activeRendering.height : rsh.swapchain.height,
			},
		};
		RI_VK_CmdClearAttachments( cmd->handle.vk.cmd, RIViewportToRect2D( &cmd->viewport ), bounds, clearColors ? cmd->pipeline.numColorsAttachments : 0, clearColor, clearDepth );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		{
			// Metal has no mid-pass clear; end the encoder and re-begin the same pass with the requested
			// attachments cleared. FR_CmdBeginRendering re-dirties the lazily-flushed state and the fresh
			// encoderEpoch invalidates residency caching, so the restart is transparent to the draw path.
			struct RIRenderingDesc_s desc = cmd->activeRendering;
			for( uint32_t i = 0; i < desc.colorNum; i++ ) {
				desc.colors[i].clear = clearColors;
				for( size_t c = 0; c < 4; c++ )
					desc.colors[i].clearColor[c] = clearColor ? clearColor[c] : 0.0f;
			}
			desc.depth.clear = clearDepth && desc.hasDepth;
			RICmdEndRendering( &rsh.device, &cmd->handle );
			FR_CmdBeginRendering( &rsh.device, cmd, &desc );
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		// as on Vulkan, whatever the viewport covers
		const struct RIRect_s area = { .x = (int16_t)cmd->viewport.x, .y = (int16_t)cmd->viewport.y, .width = (int16_t)cmd->viewport.width, .height = (int16_t)cmd->viewport.height };
		RI_D3D12_CmdClearAttachments( &cmd->handle, &cmd->activeRendering, &area, clearColors, clearColor, clearDepth );
	}
#endif
}

static void __FR_FlushViewportScissor( struct FrameState_s *cmd )
{
	if( cmd->dirty & CMD_DIRT_VIEWPORT ) {
		RICmdSetViewport( &rsh.device, &cmd->handle, &cmd->viewport );
		cmd->dirty &= ~CMD_DIRT_VIEWPORT;
	}
	if( cmd->dirty & CMD_DIRT_SCISSOR ) {
		RICmdSetScissor( &rsh.device, &cmd->handle, &cmd->scissor );
		cmd->dirty &= ~CMD_DIRT_SCISSOR;
	}
}

void FR_CmdDraw( struct FrameState_s *cmd, uint32_t vertexNum, uint32_t instanceNum, uint32_t baseVertex, uint32_t baseInstance )
{
	__FR_FlushViewportScissor( cmd );
	RICmdDraw( &rsh.device, &cmd->handle, vertexNum, instanceNum, baseVertex, baseInstance );
}

void FR_CmdDrawElements( struct FrameState_s *cmd, uint32_t indexNum, uint32_t instanceNum, uint32_t baseIndex, uint32_t baseVertex, uint32_t baseInstance )
{
	uint32_t vertexSlot = 0;
	for( uint32_t attr = cmd->dirtyVertexBuffers; attr > 0; attr >>= 1, vertexSlot++ ) {
		if( attr & 1 )
			RICmdBindVertexBuffer( &rsh.device, &cmd->handle, vertexSlot, &cmd->vertexBuffers[vertexSlot], cmd->offsets[vertexSlot] );
	}
	cmd->dirtyVertexBuffers = 0;

	if( cmd->dirty & CMD_DIRT_INDEX_BUFFER ) {
		RICmdBindIndexBuffer( &rsh.device, &cmd->handle, &cmd->indexBuffer, cmd->indexBufferOffset, (enum RIIndexType_e)cmd->indexType );
		cmd->dirty &= ~CMD_DIRT_INDEX_BUFFER;
	}
	__FR_FlushViewportScissor( cmd );
	RICmdDrawIndexed( &rsh.device, &cmd->handle, indexNum, instanceNum, baseIndex, (int32_t)baseVertex, baseInstance );
}
