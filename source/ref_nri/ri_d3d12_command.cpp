// D3D12 backend: command lists, barriers, render passes, draws, queries.
//
// Barriers are the original ResourceBarrier kind, which every runtime has. They name exact states, where RI's
// callers may say UNDEFINED, so textures remember the state they were last moved to.
#include "ri_d3d12_local.h"

#if ( DEVICE_IMPL_D3D12 )

#include <atomic>

void RI_D3D12_InitCmd( struct RIDevice_s *dev, struct RICmd_s *cmd )
{
	RID3D12Device_s *device = dev->d3d12.device;
	RID3D12Cmd_s *c = new RID3D12Cmd_s();
	c->device = device;
	cmd->d3d12.cmd = c;
	if( !D3D12_WrapResult( device->device->CreateCommandAllocator( D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS( &c->allocator ) ) ) ||
		!D3D12_WrapResult( device->device->CreateCommandList( 0, D3D12_COMMAND_LIST_TYPE_DIRECT, c->allocator, nullptr, IID_PPV_ARGS( &c->list ) ) ) )
		Sys_Error( "D3D12: failed to create a command list" );
	c->list->Close(); // they start out recording
	if( FAILED( c->list->QueryInterface( IID_PPV_ARGS( &c->list4 ) ) ) )
		c->list4 = nullptr;
}

void RI_D3D12_FreeCmd( struct RICmd_s *cmd )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	if( !c )
		return;
	RI_D3D12_Release( c->list4 );
	RI_D3D12_Release( c->list );
	RI_D3D12_Release( c->allocator );
	delete c;
	cmd->d3d12.cmd = nullptr;
}

void RI_D3D12_BeginCmd( struct RIDevice_s *dev, struct RICmd_s *cmd )
{
	static std::atomic<uint64_t> serial;
	RID3D12Device_s *device = dev->d3d12.device;
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	D3D12_WrapResult( c->allocator->Reset() );
	D3D12_WrapResult( c->list->Reset( c->allocator, nullptr ) );
	c->serial = ++serial;
	c->pipeline = nullptr;
	c->rootSignature = nullptr;
	c->topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	memset( c->streams, 0, sizeof( c->streams ) );
	c->indexBuffer = 0;
	c->indexSize = 0;
	c->indexFormat = DXGI_FORMAT_UNKNOWN;
	ID3D12DescriptorHeap *heaps[] = { device->resourceHeap, device->samplerHeap };
	c->list->SetDescriptorHeaps( 2, heaps );
}

void RI_D3D12_EndCmd( struct RICmd_s *cmd )
{
	D3D12_WrapResult( cmd->d3d12.cmd->list->Close() );
}

// --------------------------------------------------------------------------------------------- barriers

static D3D12_RESOURCE_STATES __ToStates( uint32_t state, bool storage )
{
	// a state that writes can't be combined with any other
	if( state & ( RI_RESOURCE_STATE_RENDER_TARGET | RI_RESOURCE_STATE_RENDER_TARGET_READ ) )
		return D3D12_RESOURCE_STATE_RENDER_TARGET;
	if( state & RI_RESOURCE_STATE_DEPTH_WRITE )
		return D3D12_RESOURCE_STATE_DEPTH_WRITE;
	if( state & ( RI_RESOURCE_STATE_UNORDERED_ACCESS | RI_RESOURCE_STATE_CLEAR_STORAGE | RI_RESOURCE_STATE_ACCEL_READ | RI_RESOURCE_STATE_ACCEL_WRITE ) )
		return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
	if( state & RI_RESOURCE_STATE_COPY_DST )
		return D3D12_RESOURCE_STATE_COPY_DEST;
	if( state & RI_RESOURCE_STATE_GENERAL )
		return storage ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_COMMON;

	D3D12_RESOURCE_STATES result = D3D12_RESOURCE_STATE_COMMON; // PRESENT is the same
	if( state & RI_RESOURCE_STATE_DEPTH_READ )
		result |= D3D12_RESOURCE_STATE_DEPTH_READ;
	if( state & RI_RESOURCE_STATE_SHADER_RESOURCE )
		result |= D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	if( state & RI_RESOURCE_STATE_ACCEL_BUILD_INPUT )
		result |= D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	if( state & RI_RESOURCE_STATE_COPY_SRC )
		result |= D3D12_RESOURCE_STATE_COPY_SOURCE;
	if( state & RI_RESOURCE_STATE_INDIRECT_ARGUMENT )
		result |= D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
	if( state & ( RI_RESOURCE_STATE_VERTEX_BUFFER | RI_RESOURCE_STATE_CONSTANT_BUFFER ) )
		result |= D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
	if( state & RI_RESOURCE_STATE_INDEX_BUFFER )
		result |= D3D12_RESOURCE_STATE_INDEX_BUFFER;
	return result;
}

static void __PushTransition( RID3D12Cmd_s *cmd, ID3D12Resource *resource, UINT subresource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after )
{
	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = resource;
	barrier.Transition.Subresource = subresource;
	barrier.Transition.StateBefore = before;
	barrier.Transition.StateAfter = after;
	cmd->barriers.push_back( barrier );
}

static void __PushUav( RID3D12Cmd_s *cmd, ID3D12Resource *resource )
{
	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	barrier.UAV.pResource = resource;
	cmd->barriers.push_back( barrier );
}

static void __FlushBarriers( RID3D12Cmd_s *cmd )
{
	if( !cmd->barriers.empty() )
		cmd->list->ResourceBarrier( (UINT)cmd->barriers.size(), cmd->barriers.data() );
	cmd->barriers.clear();
}

static void __BufferBarrier( RID3D12Cmd_s *cmd, RID3D12Buffer_s *buffer, D3D12_RESOURCE_STATES after )
{
	if( buffer->memoryLocation != RI_MEMORY_DEVICE )
		return; // fixed to the one state their heap allows
	if( buffer->accelStorage ) {
		__PushUav( cmd, buffer->resource );
		return;
	}
	if( buffer->stateSerial != cmd->serial ) {
		buffer->stateSerial = cmd->serial;
		buffer->state = D3D12_RESOURCE_STATE_COMMON;
	}
	if( buffer->state != after )
		__PushTransition( cmd, buffer->resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, buffer->state, after );
	else if( after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS )
		__PushUav( cmd, buffer->resource );
	buffer->state = after;
}

void RI_D3D12_CmdRequireBufferState( RID3D12Cmd_s *cmd, RID3D12Buffer_s *buffer, D3D12_RESOURCE_STATES state )
{
	__BufferBarrier( cmd, buffer, state );
	__FlushBarriers( cmd );
}

static void __ImageBarrier( RID3D12Cmd_s *cmd, const struct RIImageBarrier_s *b )
{
	RID3D12Texture_s *t = b->texture->d3d12.texture;
	if( !t )
		return;
	const bool storage = ( t->usage & RI_USAGE_SHADER_RESOURCE_STORAGE ) != 0;
	const uint32_t mipNum = b->mipCount ? b->mipCount : t->mipNum - b->baseMip;
	const uint32_t layerNum = b->layerCount ? b->layerCount : t->layerNum - b->baseLayer;
	const D3D12_RESOURCE_STATES after = __ToStates( b->after, storage );
	assert( b->baseMip + mipNum <= t->mipNum && b->baseLayer + layerNum <= t->layerNum );
	bool uav = false;

	// Stencil is a plane of its own here. Whatever happens to the depth of a combined format happens to both,
	// which is what the other backends' layouts amount to.
	const size_t first = cmd->barriers.size();
	bool uniform = mipNum == t->mipNum && layerNum == t->layerNum;
	D3D12_RESOURCE_STATES common = D3D12_RESOURCE_STATE_COMMON;
	for( uint32_t plane = 0; plane < t->planeNum; plane++ ) {
		for( uint32_t layer = b->baseLayer; layer < b->baseLayer + layerNum; layer++ ) {
			for( uint32_t mip = b->baseMip; mip < b->baseMip + mipNum; mip++ ) {
				const UINT subresource = RI_D3D12_Subresource( t, mip, layer, plane );
				// The caller knows better than the last recorded barrier: uploads are recorded any time, but run
				// ahead of the frame. Only a discard leaves it open.
				const D3D12_RESOURCE_STATES before = b->before == RI_RESOURCE_STATE_UNDEFINED ? t->states[subresource] : __ToStates( b->before, storage );
				if( subresource == 0 )
					common = before;
				uniform = uniform && before == common;
				if( before != after )
					__PushTransition( cmd, t->resource, subresource, before, after );
				else if( after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS )
					uav = true;
				t->states[subresource] = after;
			}
		}
	}
	if( uniform && cmd->barriers.size() > first + 1 ) {
		cmd->barriers.resize( first );
		__PushTransition( cmd, t->resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, common, after );
	}
	if( uav )
		__PushUav( cmd, t->resource );
}

void RI_D3D12_CmdBarrier( struct RICmd_s *cmd, const struct RIBarrierGroupDesc_s *desc )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	if( desc->numMemoryBarriers )
		__PushUav( c, nullptr );
	for( size_t i = 0; i < desc->numBufferBarriers; i++ ) {
		const struct RIBufferBarrier_s *b = &desc->bufferBarriers[i];
		if( b->buffer->d3d12.buffer )
			__BufferBarrier( c, b->buffer->d3d12.buffer, __ToStates( b->after, true ) );
	}
	for( size_t i = 0; i < desc->numImageBarriers; i++ )
		__ImageBarrier( c, &desc->imageBarriers[i] );
	__FlushBarriers( c );
}

// ------------------------------------------------------------------------------------------------ passes

void RI_D3D12_CmdBeginRendering( struct RICmd_s *cmd, const struct RIRenderingDesc_s *desc )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	D3D12_CPU_DESCRIPTOR_HANDLE colors[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT];
	D3D12_CPU_DESCRIPTOR_HANDLE depth = {};
	assert( desc->colorNum <= D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT );
	for( uint32_t i = 0; i < desc->colorNum; i++ ) {
		colors[i].ptr = desc->colors[i].view.d3d12.view->renderTarget;
		assert( colors[i].ptr );
	}
	if( desc->hasDepth ) {
		depth.ptr = desc->depth.view.d3d12.view->depthStencil;
		assert( depth.ptr );
	}
	c->list->OMSetRenderTargets( desc->colorNum, colors, FALSE, desc->hasDepth ? &depth : nullptr );

	const D3D12_RECT area = { 0, 0, desc->width, desc->height };
	for( uint32_t i = 0; i < desc->colorNum; i++ ) {
		if( desc->colors[i].clear )
			c->list->ClearRenderTargetView( colors[i], desc->colors[i].clearColor, 1, &area );
	}
	if( desc->hasDepth && desc->depth.clear )
		c->list->ClearDepthStencilView( depth, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 1, &area );
}

static D3D12_RECT __ToRect( const struct RIRect_s *rect )
{
	D3D12_RECT out;
	out.left = std::max<LONG>( rect->x, 0 );
	out.top = std::max<LONG>( rect->y, 0 );
	out.right = std::max<LONG>( (LONG)rect->x + rect->width, out.left );
	out.bottom = std::max<LONG>( (LONG)rect->y + rect->height, out.top );
	return out;
}

void RI_D3D12_CmdClearAttachments( struct RICmd_s *cmd, const struct RIRenderingDesc_s *pass, const struct RIRect_s *rect, bool colors, const float *color, bool depth )
{
	static const float black[4] = { 0, 0, 0, 0 };
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	D3D12_RECT area = __ToRect( rect );
	area.right = std::min<LONG>( area.right, pass->width );
	area.bottom = std::min<LONG>( area.bottom, pass->height );
	if( area.right <= area.left || area.bottom <= area.top )
		return;
	for( uint32_t i = 0; colors && i < pass->colorNum; i++ )
		c->list->ClearRenderTargetView( D3D12_CPU_DESCRIPTOR_HANDLE{ pass->colors[i].view.d3d12.view->renderTarget }, color ? color : black, 1, &area );
	if( depth && pass->hasDepth )
		c->list->ClearDepthStencilView( D3D12_CPU_DESCRIPTOR_HANDLE{ pass->depth.view.d3d12.view->depthStencil }, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 1, &area );
}

// ------------------------------------------------------------------------------------------------- draws

// D3D12's NDC has y pointing up where Vulkan's points down, and RIToVKViewport flips everything that isn't
// originBottomLeft. So those already match, and what is originBottomLeft is mirrored in the projection matrix
// (R_SetupViewMatrices), as on Metal.
void RI_D3D12_CmdSetViewport( struct RICmd_s *cmd, const struct RIViewport_s *viewport )
{
	const D3D12_VIEWPORT vp = { viewport->x, viewport->y, viewport->width, viewport->height, viewport->depthMin, viewport->depthMax };
	cmd->d3d12.cmd->list->RSSetViewports( 1, &vp );
}

void RI_D3D12_CmdSetScissor( struct RICmd_s *cmd, const struct RIRect_s *scissor )
{
	const D3D12_RECT rect = __ToRect( scissor );
	cmd->d3d12.cmd->list->RSSetScissorRects( 1, &rect );
}

void RI_D3D12_CmdBindVertexBuffer( struct RICmd_s *cmd, uint32_t slot, const struct RIBuffer_s *buffer, uint64_t offset )
{
	assert( slot < RI_MAX_VERTEX_BINDINGS );
	RID3D12VertexStream_s *stream = &cmd->d3d12.cmd->streams[slot];
	const D3D12_GPU_VIRTUAL_ADDRESS address = buffer->d3d12.gpuAddress + offset;
	const uint32_t size = (uint32_t)( buffer->d3d12.size > offset ? buffer->d3d12.size - offset : 0 );
	if( stream->address == address && stream->size == size )
		return;
	stream->address = address;
	stream->size = size;
	stream->dirty = true;
}

void RI_D3D12_CmdBindIndexBuffer( struct RICmd_s *cmd, const struct RIBuffer_s *buffer, uint64_t offset, enum RIIndexType_e indexType )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	const D3D12_GPU_VIRTUAL_ADDRESS addr = buffer->d3d12.gpuAddress + offset;
	const UINT size = (UINT)( buffer->d3d12.size > offset ? buffer->d3d12.size - offset : 0 );
	const DXGI_FORMAT format = indexType == RI_INDEX_TYPE_32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
	if( c->indexBuffer == addr && c->indexSize == size && c->indexFormat == format )
		return;
	D3D12_INDEX_BUFFER_VIEW view;
	view.BufferLocation = addr;
	view.SizeInBytes = size;
	view.Format = format;
	c->list->IASetIndexBuffer( &view );
	c->indexBuffer = addr;
	c->indexSize = size;
	c->indexFormat = format;
}

void RI_D3D12_CmdSetRootSignature( RID3D12Cmd_s *cmd, ID3D12RootSignature *rootSignature )
{
	if( cmd->rootSignature == rootSignature )
		return; // setting it would drop everything bound through it
	cmd->rootSignature = rootSignature;
	cmd->list->SetGraphicsRootSignature( rootSignature );
}

void RI_D3D12_CmdBindPipeline( struct RICmd_s *cmd, const struct RIPipeline_s *pipeline )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	const RID3D12Pipeline_s *p = pipeline->d3d12.pipeline;
	if( !p )
		return;
	RI_D3D12_CmdSetRootSignature( c, p->rootSignature );
	if( c->pipeline != p )
		c->list->SetPipelineState( p->state );
	c->pipeline = p;
	if( c->topology != p->topology )
		c->list->IASetPrimitiveTopology( p->topology );
	c->topology = p->topology;
}

// The stride belongs to the pipeline in RI, but to the buffer binding here.
static void __FlushVertexStreams( RID3D12Cmd_s *cmd )
{
	if( !cmd->pipeline )
		return;
	for( uint32_t slot = 0; slot < RI_MAX_VERTEX_BINDINGS; slot++ ) {
		RID3D12VertexStream_s *stream = &cmd->streams[slot];
		const uint32_t stride = cmd->pipeline->strides[slot];
		if( !( cmd->pipeline->bindingMask & ( 1u << slot ) ) || !stream->address || ( !stream->dirty && stream->setStride == stride ) )
			continue;
		const D3D12_VERTEX_BUFFER_VIEW view = { stream->address, stream->size, stride };
		cmd->list->IASetVertexBuffers( slot, 1, &view );
		stream->setStride = stride;
		stream->dirty = false;
	}
}

void RI_D3D12_CmdDraw( struct RICmd_s *cmd, uint32_t vertexNum, uint32_t instanceNum, uint32_t baseVertex, uint32_t baseInstance )
{
	__FlushVertexStreams( cmd->d3d12.cmd );
	cmd->d3d12.cmd->list->DrawInstanced( vertexNum, instanceNum, baseVertex, baseInstance );
}

void RI_D3D12_CmdDrawIndexed( struct RICmd_s *cmd, uint32_t indexNum, uint32_t instanceNum, uint32_t baseIndex, int32_t baseVertex, uint32_t baseInstance )
{
	__FlushVertexStreams( cmd->d3d12.cmd );
	cmd->d3d12.cmd->list->DrawIndexedInstanced( indexNum, instanceNum, baseIndex, baseVertex, baseInstance );
}

void RI_D3D12_CmdBindResourceTable( struct RICmd_s *cmd, struct ID3D12RootSignature *rootSignature, uint32_t param, uint32_t offset )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	D3D12_GPU_DESCRIPTOR_HANDLE handle = c->device->resourceHeap->GetGPUDescriptorHandleForHeapStart();
	handle.ptr += (UINT64)offset * c->device->resourceStride;
	RI_D3D12_CmdSetRootSignature( c, rootSignature );
	c->list->SetGraphicsRootDescriptorTable( param, handle );
}

void RI_D3D12_CmdBindSamplerTable( struct RICmd_s *cmd, struct ID3D12RootSignature *rootSignature, uint32_t param, uint32_t offset )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	D3D12_GPU_DESCRIPTOR_HANDLE handle = c->device->samplerHeap->GetGPUDescriptorHandleForHeapStart();
	handle.ptr += (UINT64)offset * c->device->samplerStride;
	RI_D3D12_CmdSetRootSignature( c, rootSignature );
	c->list->SetGraphicsRootDescriptorTable( param, handle );
}

void RI_D3D12_CmdPushConstants( struct RICmd_s *cmd, struct ID3D12RootSignature *rootSignature, uint32_t param, const void *data, uint32_t size )
{
	assert( size % 4 == 0 );
	RI_D3D12_CmdSetRootSignature( cmd->d3d12.cmd, rootSignature );
	cmd->d3d12.cmd->list->SetGraphicsRoot32BitConstants( param, size / 4, data, 0 );
}

void RI_D3D12_CmdCopyTextureToBuffer( struct RICmd_s *cmd, const struct RICopyTextureToBufferDesc_s *desc )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	const RID3D12Texture_s *t = desc->src->d3d12.texture;
	const uint32_t layerNum = desc->layerCount ? desc->layerCount : 1;
	const uint32_t rowLength = desc->bufferRowLength ? desc->bufferRowLength : desc->width;
	const uint32_t imageHeight = desc->bufferImageHeight ? desc->bufferImageHeight : desc->height;
	const uint32_t plane = desc->aspect == RI_BARRIER_ASPECT_STENCIL ? 1 : 0;
	const struct RIFormatProps_s *props = GetRIFormatProps( t->riFormat );
	const uint32_t rowPitch = rowLength / props->blockWidth * props->stride;
	const uint64_t layerPitch = (uint64_t)rowPitch * ( imageHeight / props->blockHeight );
	assert( rowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0 );

	const D3D12_RESOURCE_DESC resourceDesc = t->resource->GetDesc();
	for( uint32_t i = 0; i < layerNum; i++ ) {
		D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
		src.pResource = t->resource;
		src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		src.SubresourceIndex = RI_D3D12_Subresource( t, desc->mipLevel, desc->baseArrayLayer + i, plane );
		dst.pResource = desc->dst->d3d12.buffer->resource;
		dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		// for the format, which isn't the resource's for planar ones
		c->device->device->GetCopyableFootprints( &resourceDesc, src.SubresourceIndex, 1, 0, &dst.PlacedFootprint, nullptr, nullptr, nullptr );
		dst.PlacedFootprint.Offset = desc->bufferOffset + layerPitch * i;
		dst.PlacedFootprint.Footprint.Width = desc->width;
		dst.PlacedFootprint.Footprint.Height = desc->height;
		dst.PlacedFootprint.Footprint.Depth = 1;
		dst.PlacedFootprint.Footprint.RowPitch = rowPitch;
		const D3D12_BOX box = { (UINT)desc->x, (UINT)desc->y, 0, (UINT)desc->x + desc->width, (UINT)desc->y + desc->height, 1 };
		c->list->CopyTextureRegion( &dst, 0, 0, 0, &src, &box );
	}
}

// ----------------------------------------------------------------------------------------------- queries

struct RID3D12QueryPool_s *RI_D3D12_CreateQueryPool( struct RIDevice_s *dev, uint8_t type, uint32_t queryNum )
{
	RID3D12Device_s *device = dev->d3d12.device;
	RID3D12QueryPool_s *pool = new RID3D12QueryPool_s();
	pool->type = type;
	struct RIBufferDesc_s bufferDesc = {};
	bufferDesc.size = (uint64_t)queryNum * sizeof( uint64_t );
	bufferDesc.memoryLocation = RI_MEMORY_HOST_READBACK;
	bool ok = InitRIBuffer( dev, &bufferDesc, &pool->readback ) == RI_SUCCESS;
	if( type == RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE ) {
		bufferDesc.usage = RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE;
		bufferDesc.memoryLocation = RI_MEMORY_DEVICE;
		ok = ok && InitRIBuffer( dev, &bufferDesc, &pool->sizes ) == RI_SUCCESS;
	} else {
		D3D12_QUERY_HEAP_DESC heapDesc = {};
		heapDesc.Type = type == RI_D3D12_QUERY_TIMESTAMP ? D3D12_QUERY_HEAP_TYPE_TIMESTAMP : D3D12_QUERY_HEAP_TYPE_OCCLUSION;
		heapDesc.Count = queryNum;
		ok = ok && D3D12_WrapResult( device->device->CreateQueryHeap( &heapDesc, IID_PPV_ARGS( &pool->heap ) ) );
	}
	if( !ok ) {
		RI_D3D12_FreeQueryPool( pool );
		return nullptr;
	}
	return pool;
}

void RI_D3D12_FreeQueryPool( struct RID3D12QueryPool_s *pool )
{
	if( !pool )
		return;
	RI_D3D12_Release( pool->heap );
	RI_D3D12_FreeBuffer( pool->sizes.d3d12.buffer );
	RI_D3D12_FreeBuffer( pool->readback.d3d12.buffer );
	delete pool;
}

static D3D12_QUERY_TYPE __QueryType( const RID3D12QueryPool_s *pool )
{
	if( pool->type == RI_D3D12_QUERY_TIMESTAMP )
		return D3D12_QUERY_TYPE_TIMESTAMP;
	return pool->type == RI_QUERY_TYPE_OCCLUSION_BINARY ? D3D12_QUERY_TYPE_BINARY_OCCLUSION : D3D12_QUERY_TYPE_OCCLUSION;
}

void RI_D3D12_CmdBeginQuery( struct RICmd_s *cmd, struct RID3D12QueryPool_s *pool, uint32_t index )
{
	cmd->d3d12.cmd->list->BeginQuery( pool->heap, __QueryType( pool ), index );
}

void RI_D3D12_CmdEndQuery( struct RICmd_s *cmd, struct RID3D12QueryPool_s *pool, uint32_t index )
{
	cmd->d3d12.cmd->list->EndQuery( pool->heap, __QueryType( pool ), index );
}

void RI_D3D12_CmdResolveQueries( struct RICmd_s *cmd, struct RID3D12QueryPool_s *pool, uint32_t first, uint32_t num )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	ID3D12Resource *readback = pool->readback.d3d12.buffer->resource;
	const UINT64 offset = (UINT64)first * sizeof( uint64_t );
	if( pool->heap ) {
		c->list->ResolveQueryData( pool->heap, __QueryType( pool ), first, num, readback, offset );
		return;
	}
	RI_D3D12_CmdRequireBufferState( c, pool->sizes.d3d12.buffer, D3D12_RESOURCE_STATE_COPY_SOURCE );
	c->list->CopyBufferRegion( readback, offset, pool->sizes.d3d12.buffer->resource, offset, (UINT64)num * sizeof( uint64_t ) );
}

const uint64_t *RI_D3D12_QueryResults( const struct RID3D12QueryPool_s *pool )
{
	return (const uint64_t *)pool->readback.d3d12.mapped;
}

void RI_D3D12_CmdWriteAccelCompactedSize( struct RICmd_s *cmd, struct RID3D12QueryPool_s *pool, uint32_t index, const struct RIAccelStructure_s *as )
{
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	RI_D3D12_CmdRequireBufferState( c, pool->sizes.d3d12.buffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS );
	D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC info = {};
	info.DestBuffer = pool->sizes.d3d12.gpuAddress + (UINT64)index * sizeof( uint64_t );
	info.InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE;
	const D3D12_GPU_VIRTUAL_ADDRESS source = as->d3d12.storage.d3d12.gpuAddress;
	c->list4->EmitRaytracingAccelerationStructurePostbuildInfo( &info, 1, &source );
}

// ------------------------------------------------------------------------------------------------ labels

void RI_D3D12_CmdBeginLabel( struct RICmd_s *cmd, const char *name )
{
	cmd->d3d12.cmd->list->BeginEvent( 1, name, (UINT)strlen( name ) + 1 ); // 1: PIX_EVENT_ANSI_VERSION
}

void RI_D3D12_CmdEndLabel( struct RICmd_s *cmd )
{
	cmd->d3d12.cmd->list->EndEvent();
}

#endif
