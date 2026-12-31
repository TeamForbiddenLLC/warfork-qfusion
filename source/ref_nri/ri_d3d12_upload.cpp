// D3D12 backend: the copies behind the resource uploader, and mip generation.
#include "ri_d3d12_local.h"

#if ( DEVICE_IMPL_D3D12 )

void RI_D3D12_CmdCopyBuffer( struct RICmd_s *cmd, const struct RIMappedMemoryRange *src, const struct RIBuffer_s *dst, uint64_t dstOffset, uint64_t size )
{
	cmd->d3d12.cmd->list->CopyBufferRegion( dst->d3d12.buffer->resource, dstOffset, src->d3d12Buffer->resource, src->offset, size );
}

void RI_D3D12_CmdCopyToTexture( struct RICmd_s *cmd, const struct RIResourceTextureTransaction_s *trans )
{
	const RID3D12Texture_s *t = trans->target.d3d12.texture;
	const struct RIFormatProps_s *props = GetRIFormatProps( trans->format );
	D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
	dst.pResource = t->resource;
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = RI_D3D12_Subresource( t, trans->mipOffset, trans->arrayOffset, 0 );
	src.pResource = trans->mapped.d3d12Buffer->resource;
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint.Offset = trans->mapped.offset;
	src.PlacedFootprint.Footprint.Format = t->format;
	// whole blocks, also where the mip is smaller than one
	src.PlacedFootprint.Footprint.Width = ( trans->width + props->blockWidth - 1 ) / props->blockWidth * props->blockWidth;
	src.PlacedFootprint.Footprint.Height = ( trans->height + props->blockHeight - 1 ) / props->blockHeight * props->blockHeight;
	src.PlacedFootprint.Footprint.Depth = std::max<UINT>( trans->depth, 1 );
	src.PlacedFootprint.Footprint.RowPitch = trans->alignRowPitch;
	cmd->d3d12.cmd->list->CopyTextureRegion( &dst, trans->x, trans->y, trans->z, &src, nullptr );
}

// ------------------------------------------------------------------------------------------- mip generation

// D3D12 has no blit. This is what vkCmdBlitImage does with a linear filter: one bilinear tap at the centre of
// every destination texel.
static const char *const mipSource =
	"Texture2DArray<float4> source : register(t0);\n"
	"RWTexture2DArray<float4> target : register(u0);\n"
	"SamplerState linearClamp : register(s0);\n"
	"cbuffer Constants : register(b0) { float2 texelSize; };\n"
	"[numthreads(8, 8, 1)]\n"
	"void main(uint3 id : SV_DispatchThreadID) {\n"
	"	target[id] = source.SampleLevel(linearClamp, float3((id.xy + 0.5) * texelSize, id.z), 0);\n"
	"}\n";

bool RI_D3D12_FormatSupportsMipGeneration( struct RIDevice_s *dev, uint32_t format )
{
	// sRGB can't be written by a shader
	if( format == RI_FORMAT_RGBA8_SRGB || format == RI_FORMAT_BGRA8_SRGB )
		return false;
	D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {};
	support.Format = RIFormatToD3D12( format );
	if( support.Format == DXGI_FORMAT_UNKNOWN || FAILED( dev->d3d12.device->device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof( support ) ) ) )
		return false;
	const UINT required = D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE | D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW | D3D12_FORMAT_SUPPORT1_MIP;
	return ( support.Support1 & required ) == required && ( support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE );
}

static bool __InitMipPipeline( RID3D12Device_s *device )
{
	if( device->mipPipeline )
		return true;
	if( device->mipFailed )
		return false;
	device->mipFailed = true;

	D3D12_DESCRIPTOR_RANGE ranges[2] = {};
	ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	ranges[0].NumDescriptors = 1;
	ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
	ranges[1].NumDescriptors = 1;
	ranges[1].OffsetInDescriptorsFromTableStart = 1;
	D3D12_ROOT_PARAMETER params[2] = {};
	params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[0].DescriptorTable.NumDescriptorRanges = 2;
	params[0].DescriptorTable.pDescriptorRanges = ranges;
	params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	params[1].Constants.Num32BitValues = 2;
	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
	rootDesc.NumParameters = 2;
	rootDesc.pParameters = params;
	rootDesc.NumStaticSamplers = 1;
	rootDesc.pStaticSamplers = &sampler;

	ID3DBlob *blob = nullptr;
	void *code = nullptr;
	size_t size = 0;
	if( D3D12_WrapResult( D3D12SerializeRootSignature( &rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr ) ) &&
		D3D12_WrapResult( device->device->CreateRootSignature( 0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS( &device->mipRootSignature ) ) ) &&
		RI_D3D12_CompileHLSL( mipSource, "mips", "cs_5_1", &code, &size ) ) {
		D3D12_COMPUTE_PIPELINE_STATE_DESC pso = {};
		pso.pRootSignature = device->mipRootSignature;
		pso.CS.pShaderBytecode = code;
		pso.CS.BytecodeLength = size;
		device->mipFailed = !D3D12_WrapResult( device->device->CreateComputePipelineState( &pso, IID_PPV_ARGS( &device->mipPipeline ) ) );
	}
	free( code );
	RI_D3D12_Release( blob );
	return !device->mipFailed;
}

void RI_D3D12_ReclaimMips( struct RIDevice_s *dev, uint32_t set )
{
	RID3D12MipSet_s *mipSet = &dev->d3d12.device->mipSets[set];
	for( RITexture_s &texture : mipSet->textures )
		RI_D3D12_FreeTexture( texture.d3d12.texture );
	for( uint64_t block : mipSet->descriptors )
		RI_D3D12_FreeDescriptors( dev, block );
	mipSet->textures.clear();
	mipSet->descriptors.clear();
}

void RI_D3D12_ShutdownMips( RIDevice_s *dev )
{
	RID3D12Device_s *device = dev->d3d12.device;
	if( device->resourceBlock ) {
		for( uint32_t i = 0; i < RI_RESOURCE_MAX_SETS; i++ )
			RI_D3D12_ReclaimMips( dev, i );
	}
	RI_D3D12_Release( device->mipPipeline );
	RI_D3D12_Release( device->mipRootSignature );
}

static struct RIImageBarrier_s __MipBarrier( const struct RITexture_s *texture, uint32_t mip, uint32_t mipNum, uint32_t layer, uint32_t layerNum, uint32_t before, uint32_t after )
{
	struct RIImageBarrier_s barrier = {};
	barrier.texture = texture;
	barrier.before = before;
	barrier.after = after;
	barrier.aspect = RI_BARRIER_ASPECT_COLOR;
	barrier.baseMip = (uint16_t)mip;
	barrier.mipCount = (uint16_t)mipNum;
	barrier.baseLayer = (uint16_t)layer;
	barrier.layerCount = (uint16_t)layerNum;
	return barrier;
}

static void __CmdImageBarriers( struct RICmd_s *cmd, const struct RIImageBarrier_s *barriers, size_t num )
{
	struct RIBarrierGroupDesc_s group = {};
	group.imageBarriers = barriers;
	group.numImageBarriers = num;
	RI_D3D12_CmdBarrier( cmd, &group );
}

void RI_D3D12_CmdGenerateMips( struct RIDevice_s *dev, struct RICmd_s *cmd, uint32_t set, const struct RIGenerateMipsDesc_s *desc )
{
	RID3D12Device_s *device = dev->d3d12.device;
	RID3D12Cmd_s *c = cmd->d3d12.cmd;
	const RID3D12Texture_s *target = desc->target.d3d12.texture;
	const uint32_t layerNum = std::max( desc->layerNum, 1u );
	const uint32_t levelNum = desc->mipNum - 1;

	// The target isn't writable by shaders, so the levels are made in a texture that is and copied over. Its
	// level 0 is the target's level 1.
	struct RITexture_s scratch = {};
	struct RID3D12TextureDesc_s scratchDesc = {};
	scratchDesc.width = std::max( desc->width >> 1, 1u );
	scratchDesc.height = std::max( desc->height >> 1, 1u );
	scratchDesc.format = target->riFormat;
	scratchDesc.usage = RI_USAGE_SHADER_RESOURCE | RI_USAGE_SHADER_RESOURCE_STORAGE;
	scratchDesc.mipNum = (uint16_t)levelNum;
	scratchDesc.layerNum = (uint16_t)layerNum;
	scratchDesc.name = "mip scratch";
	uint64_t descriptors = 0;
	uint32_t offset = 0;
	const bool ready = __InitMipPipeline( device ) && RI_D3D12_InitTexture( dev, &scratchDesc, &scratch ) == RI_SUCCESS && RI_D3D12_AllocDescriptors( dev, levelNum * 2, &descriptors, &offset );
	if( scratch.d3d12.texture )
		device->mipSets[set].textures.push_back( scratch );
	if( !ready ) {
		// leaves the smaller levels undefined, but usable
		Com_Printf( S_COLOR_YELLOW "D3D12: failed to generate mips\n" );
		const struct RIImageBarrier_s post[2] = {
			__MipBarrier( &desc->target, 0, 1, desc->arrayOffset, layerNum, desc->currentState, desc->postState ),
			__MipBarrier( &desc->target, 1, levelNum, desc->arrayOffset, layerNum, RI_RESOURCE_STATE_UNDEFINED, desc->postState ),
		};
		__CmdImageBarriers( cmd, post, 2 );
		return;
	}
	device->mipSets[set].descriptors.push_back( descriptors );

	const struct RIImageBarrier_s begin[3] = {
		__MipBarrier( &desc->target, 0, 1, desc->arrayOffset, layerNum, desc->currentState, RI_RESOURCE_STATE_SHADER_RESOURCE ),
		__MipBarrier( &desc->target, 1, levelNum, desc->arrayOffset, layerNum, RI_RESOURCE_STATE_UNDEFINED, RI_RESOURCE_STATE_COPY_DST ),
		__MipBarrier( &scratch, 0, 0, 0, 0, RI_RESOURCE_STATE_UNDEFINED, RI_RESOURCE_STATE_STORAGE_WRITE ),
	};
	__CmdImageBarriers( cmd, begin, 3 );

	c->list->SetComputeRootSignature( device->mipRootSignature );
	c->list->SetPipelineState( device->mipPipeline );
	c->pipeline = nullptr;
	D3D12_CPU_DESCRIPTOR_HANDLE cpu = device->resourceHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12_GPU_DESCRIPTOR_HANDLE gpu = device->resourceHeap->GetGPUDescriptorHandleForHeapStart();
	cpu.ptr += (SIZE_T)offset * device->resourceStride;
	gpu.ptr += (UINT64)offset * device->resourceStride;
	for( uint32_t level = 0; level < levelNum; level++ ) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Format = target->format;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.Texture2DArray.MostDetailedMip = level == 0 ? 0 : level - 1;
		srv.Texture2DArray.MipLevels = 1;
		srv.Texture2DArray.FirstArraySlice = level == 0 ? desc->arrayOffset : 0;
		srv.Texture2DArray.ArraySize = layerNum;
		device->device->CreateShaderResourceView( level == 0 ? target->resource : scratch.d3d12.texture->resource, &srv, cpu );
		cpu.ptr += device->resourceStride;
		D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
		uav.Format = target->format;
		uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
		uav.Texture2DArray.MipSlice = level;
		uav.Texture2DArray.ArraySize = layerNum;
		device->device->CreateUnorderedAccessView( scratch.d3d12.texture->resource, nullptr, &uav, cpu );
		cpu.ptr += device->resourceStride;

		const uint32_t width = std::max( desc->width >> ( level + 1 ), 1u ), height = std::max( desc->height >> ( level + 1 ), 1u );
		const float texelSize[2] = { 1.0f / width, 1.0f / height };
		c->list->SetComputeRootDescriptorTable( 0, gpu );
		c->list->SetComputeRoot32BitConstants( 1, 2, texelSize, 0 );
		c->list->Dispatch( ( width + 7 ) / 8, ( height + 7 ) / 8, layerNum );
		gpu.ptr += 2 * (UINT64)device->resourceStride;

		// this level is the next one's source
		const struct RIImageBarrier_s toSource = __MipBarrier( &scratch, level, 1, 0, 0, RI_RESOURCE_STATE_STORAGE_WRITE, RI_RESOURCE_STATE_SHADER_RESOURCE );
		__CmdImageBarriers( cmd, &toSource, 1 );
	}

	const struct RIImageBarrier_s toCopy = __MipBarrier( &scratch, 0, 0, 0, 0, RI_RESOURCE_STATE_SHADER_RESOURCE, RI_RESOURCE_STATE_COPY_SRC );
	__CmdImageBarriers( cmd, &toCopy, 1 );
	for( uint32_t layer = 0; layer < layerNum; layer++ ) {
		for( uint32_t level = 0; level < levelNum; level++ ) {
			D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
			src.pResource = scratch.d3d12.texture->resource;
			src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			src.SubresourceIndex = RI_D3D12_Subresource( scratch.d3d12.texture, level, layer, 0 );
			dst.pResource = target->resource;
			dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			dst.SubresourceIndex = RI_D3D12_Subresource( target, level + 1, desc->arrayOffset + layer, 0 );
			c->list->CopyTextureRegion( &dst, 0, 0, 0, &src, nullptr );
		}
	}
	const struct RIImageBarrier_s end[2] = {
		__MipBarrier( &desc->target, 0, 1, desc->arrayOffset, layerNum, RI_RESOURCE_STATE_SHADER_RESOURCE, desc->postState ),
		__MipBarrier( &desc->target, 1, levelNum, desc->arrayOffset, layerNum, RI_RESOURCE_STATE_COPY_DST, desc->postState ),
	};
	__CmdImageBarriers( cmd, end, 2 );
}

#endif
