// D3D12 backend: root signatures, shaders, pipelines and the shader visible descriptor heaps.
#include "ri_d3d12_local.h"

#if ( DEVICE_IMPL_D3D12 )

#include <d3d12shader.h>

// --------------------------------------------------------------------------------------- root signatures

struct ID3D12RootSignature *RI_D3D12_CreateRootSignature( struct RIDevice_s *dev, const struct RID3D12RootSignatureDesc_s *desc, struct RID3D12RootLayout_s *layout )
{
	std::vector<D3D12_DESCRIPTOR_RANGE> ranges[RI_D3D12_MAX_SETS][2]; // resources, samplers
	std::vector<D3D12_ROOT_PARAMETER> params;
	memset( layout, RI_D3D12_ROOT_PARAM_UNUSED, sizeof( *layout ) );

	for( uint32_t i = 0; i < desc->bindingNum; i++ ) {
		const struct RID3D12BindingDesc_s *binding = &desc->bindings[i];
		assert( binding->set < RI_D3D12_MAX_SETS );
		D3D12_DESCRIPTOR_RANGE range = {};
		switch( binding->kind ) {
			case RI_D3D12_BIND_CONSTANT_BUFFER: range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_CBV; break;
			case RI_D3D12_BIND_SAMPLER: range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER; break;
			default: range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; break;
		}
		range.NumDescriptors = binding->count;
		range.BaseShaderRegister = binding->binding;
		range.RegisterSpace = binding->set;
		range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
		ranges[binding->set][binding->kind == RI_D3D12_BIND_SAMPLER].push_back( range );
	}
	for( uint32_t set = 0; set < RI_D3D12_MAX_SETS; set++ ) {
		for( uint32_t table = 0; table < 2; table++ ) {
			if( ranges[set][table].empty() )
				continue;
			D3D12_ROOT_PARAMETER param = {};
			param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
			param.DescriptorTable.NumDescriptorRanges = (UINT)ranges[set][table].size();
			param.DescriptorTable.pDescriptorRanges = ranges[set][table].data();
			( table ? layout->samplerParam : layout->resourceParam )[set] = (uint8_t)params.size();
			params.push_back( param );
		}
	}
	if( desc->pushConstantSize ) {
		D3D12_ROOT_PARAMETER param = {};
		param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		param.Constants.RegisterSpace = desc->pushConstantSpace;
		param.Constants.Num32BitValues = ( desc->pushConstantSize + 3 ) / 4;
		layout->pushConstantParam = (uint8_t)params.size();
		params.push_back( param );
	}

	D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
	rootDesc.NumParameters = (UINT)params.size();
	rootDesc.pParameters = params.data();
	rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	ID3DBlob *blob = nullptr, *errors = nullptr;
	ID3D12RootSignature *rootSignature = nullptr;
	if( !D3D12_WrapResult( D3D12SerializeRootSignature( &rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors ) ) )
		Com_Printf( S_COLOR_YELLOW "D3D12: root signature of %s: %s\n", desc->name ? desc->name : "<unnamed>", errors ? (const char *)errors->GetBufferPointer() : "no details" );
	else if( D3D12_WrapResult( dev->d3d12.device->device->CreateRootSignature( 0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS( &rootSignature ) ) ) )
		RI_D3D12_SetName( rootSignature, desc->name );
	RI_D3D12_Release( blob );
	RI_D3D12_Release( errors );
	return rootSignature;
}

void RI_D3D12_FreeRootSignature( struct ID3D12RootSignature *rootSignature )
{
	RI_D3D12_Release( rootSignature );
}

// ---------------------------------------------------------------------------------------------- shaders

bool RI_D3D12_CompileHLSL( const char *source, const char *name, const char *target, void **code, size_t *size )
{
	ID3DBlob *blob = nullptr, *errors = nullptr;
	const HRESULT hr = D3DCompile( source, strlen( source ), name, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &errors );
	if( FAILED( hr ) )
		Com_Printf( S_COLOR_YELLOW "D3DCompile failed (%s %s): %s\n", name, target, errors ? (const char *)errors->GetBufferPointer() : "no details" );
	bool ok = false;
	if( SUCCEEDED( hr ) ) {
		*size = blob->GetBufferSize();
		*code = malloc( *size );
		if( *code ) {
			memcpy( *code, blob->GetBufferPointer(), *size );
			ok = true;
		}
	}
	RI_D3D12_Release( blob );
	RI_D3D12_Release( errors );
	return ok;
}

bool RI_D3D12_CheckLinkage( const void *vertexCode, size_t vertexSize, const void *pixelCode, size_t pixelSize, const char *name )
{
	ID3D12ShaderReflection *vs = nullptr, *ps = nullptr;
	D3D12_SHADER_DESC vsDesc = {}, psDesc = {};
	bool ok = true;
	// not being able to look isn't a mismatch
	if( SUCCEEDED( D3DReflect( vertexCode, vertexSize, IID_PPV_ARGS( &vs ) ) ) && SUCCEEDED( D3DReflect( pixelCode, pixelSize, IID_PPV_ARGS( &ps ) ) ) ) {
		vs->GetDesc( &vsDesc );
		ps->GetDesc( &psDesc );
	}
	for( UINT i = 0; i < psDesc.InputParameters; i++ ) {
		D3D12_SIGNATURE_PARAMETER_DESC in = {};
		ps->GetInputParameterDesc( i, &in );
		if( in.SystemValueType != D3D_NAME_UNDEFINED && in.SystemValueType != D3D_NAME_POSITION )
			continue; // made by the rasterizer
		bool found = false;
		for( UINT j = 0; j < vsDesc.OutputParameters && !found; j++ ) {
			D3D12_SIGNATURE_PARAMETER_DESC out = {};
			vs->GetOutputParameterDesc( j, &out );
			found = !strcmp( in.SemanticName, out.SemanticName ) && in.SemanticIndex == out.SemanticIndex && in.Register == out.Register && ( in.Mask & ~out.Mask ) == 0;
		}
		if( !found ) {
			Com_Printf( S_COLOR_YELLOW "D3D12: %s: pixel shader input %s%u in register %u is not where the vertex shader writes it\n", name, in.SemanticName, in.SemanticIndex, in.Register );
			ok = false;
		}
	}
	RI_D3D12_Release( vs );
	RI_D3D12_Release( ps );
	return ok;
}

// -------------------------------------------------------------------------------------------- pipelines

static D3D12_BLEND __ToBlend( uint8_t factor )
{
	switch( factor ) {
		case RI_BLEND_ONE: return D3D12_BLEND_ONE;
		case RI_BLEND_SRC_COLOR: return D3D12_BLEND_SRC_COLOR;
		case RI_BLEND_ONE_MINUS_SRC_COLOR: return D3D12_BLEND_INV_SRC_COLOR;
		case RI_BLEND_DST_COLOR: return D3D12_BLEND_DEST_COLOR;
		case RI_BLEND_ONE_MINUS_DST_COLOR: return D3D12_BLEND_INV_DEST_COLOR;
		case RI_BLEND_SRC_ALPHA: return D3D12_BLEND_SRC_ALPHA;
		case RI_BLEND_ONE_MINUS_SRC_ALPHA: return D3D12_BLEND_INV_SRC_ALPHA;
		case RI_BLEND_DST_ALPHA: return D3D12_BLEND_DEST_ALPHA;
		case RI_BLEND_ONE_MINUS_DST_ALPHA: return D3D12_BLEND_INV_DEST_ALPHA;
		case RI_BLEND_CONSTANT_COLOR:
		case RI_BLEND_CONSTANT_ALPHA: return D3D12_BLEND_BLEND_FACTOR;
		case RI_BLEND_ONE_MINUS_CONSTANT_COLOR:
		case RI_BLEND_ONE_MINUS_CONSTANT_ALPHA: return D3D12_BLEND_INV_BLEND_FACTOR;
		case RI_BLEND_SRC_ALPHA_SATURATE: return D3D12_BLEND_SRC_ALPHA_SAT;
		case RI_BLEND_SRC1_COLOR: return D3D12_BLEND_SRC1_COLOR;
		case RI_BLEND_ONE_MINUS_SRC1_COLOR: return D3D12_BLEND_INV_SRC1_COLOR;
		case RI_BLEND_SRC1_ALPHA: return D3D12_BLEND_SRC1_ALPHA;
		case RI_BLEND_ONE_MINUS_SRC1_ALPHA: return D3D12_BLEND_INV_SRC1_ALPHA;
		default: return D3D12_BLEND_ZERO;
	}
}

// The colour factors aren't allowed for alpha, where they mean the same as the alpha ones.
static D3D12_BLEND __ToAlphaBlend( uint8_t factor )
{
	switch( factor ) {
		case RI_BLEND_SRC_COLOR: return D3D12_BLEND_SRC_ALPHA;
		case RI_BLEND_ONE_MINUS_SRC_COLOR: return D3D12_BLEND_INV_SRC_ALPHA;
		case RI_BLEND_DST_COLOR: return D3D12_BLEND_DEST_ALPHA;
		case RI_BLEND_ONE_MINUS_DST_COLOR: return D3D12_BLEND_INV_DEST_ALPHA;
		case RI_BLEND_SRC_ALPHA_SATURATE: return D3D12_BLEND_ONE;
		case RI_BLEND_SRC1_COLOR: return D3D12_BLEND_SRC1_ALPHA;
		case RI_BLEND_ONE_MINUS_SRC1_COLOR: return D3D12_BLEND_INV_SRC1_ALPHA;
		default: return __ToBlend( factor );
	}
}

static D3D12_COMPARISON_FUNC __ToCompare( uint8_t compare )
{
	switch( compare ) {
		case RI_COMPARE_NEVER: return D3D12_COMPARISON_FUNC_NEVER;
		case RI_COMPARE_EQUAL: return D3D12_COMPARISON_FUNC_EQUAL;
		case RI_COMPARE_NOT_EQUAL: return D3D12_COMPARISON_FUNC_NOT_EQUAL;
		case RI_COMPARE_LESS: return D3D12_COMPARISON_FUNC_LESS;
		case RI_COMPARE_LESS_EQUAL: return D3D12_COMPARISON_FUNC_LESS_EQUAL;
		case RI_COMPARE_GREATER: return D3D12_COMPARISON_FUNC_GREATER;
		case RI_COMPARE_GREATER_EQUAL: return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
		default: return D3D12_COMPARISON_FUNC_ALWAYS;
	}
}

static D3D12_PRIMITIVE_TOPOLOGY __ToTopology( uint8_t topology, D3D12_PRIMITIVE_TOPOLOGY_TYPE *type )
{
	*type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
	switch( topology ) {
		case RI_TOPOLOGY_POINT_LIST: *type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT; return D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
		case RI_TOPOLOGY_LINE_LIST: return D3D_PRIMITIVE_TOPOLOGY_LINELIST;
		case RI_TOPOLOGY_LINE_STRIP: return D3D_PRIMITIVE_TOPOLOGY_LINESTRIP;
		case RI_TOPOLOGY_LINE_LIST_WITH_ADJACENCY: return D3D_PRIMITIVE_TOPOLOGY_LINELIST_ADJ;
		case RI_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY: return D3D_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ;
		default: break;
	}
	*type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	switch( topology ) {
		case RI_TOPOLOGY_TRIANGLE_STRIP: return D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
		case RI_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY: return D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ;
		case RI_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY: return D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ;
		default: return D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
	}
}

int RI_D3D12_InitGraphicsPipeline( struct RIDevice_s *dev, const struct RIGraphicsPipelineInit_s *init, struct RIPipeline_s *pipeline )
{
	const struct RIGraphicsPipelineDesc_s *desc = init->desc;
	RID3D12Pipeline_s *p = new RID3D12Pipeline_s();
	D3D12_GRAPHICS_PIPELINE_STATE_DESC pso = {};
	pso.pRootSignature = init->d3d12.rootSignature;
	pso.VS.pShaderBytecode = init->d3d12.vertexCode;
	pso.VS.BytecodeLength = init->d3d12.vertexCodeSize;
	pso.PS.pShaderBytecode = init->d3d12.fragmentCode;
	pso.PS.BytecodeLength = init->d3d12.fragmentCodeSize;

	D3D12_INPUT_ELEMENT_DESC elements[RI_MAX_VERTEX_ATTRIBUTES];
	for( uint32_t i = 0; i < desc->attributeCount; i++ ) {
		const struct RIVertexAttributeDesc_s *attribute = &desc->attributes[i];
		elements[i] = {};
		elements[i].SemanticName = "TEXCOORD"; // SPIRV-Cross names inputs after their location
		elements[i].SemanticIndex = attribute->location;
		elements[i].Format = RIFormatToD3D12( attribute->format );
		elements[i].InputSlot = attribute->binding;
		elements[i].AlignedByteOffset = attribute->offset;
		elements[i].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	}
	pso.InputLayout.pInputElementDescs = elements;
	pso.InputLayout.NumElements = desc->attributeCount;
	for( uint32_t i = 0; i < desc->bindingCount; i++ ) {
		assert( desc->bindings[i].binding < RI_MAX_VERTEX_BINDINGS );
		p->bindingMask |= 1u << desc->bindings[i].binding;
		p->strides[desc->bindings[i].binding] = desc->bindings[i].stride;
	}
	p->topology = __ToTopology( desc->topology, &pso.PrimitiveTopologyType );

	pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	pso.RasterizerState.CullMode = desc->cullMode == RI_CULL_MODE_FRONT ? D3D12_CULL_MODE_FRONT : desc->cullMode == RI_CULL_MODE_BACK ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
	pso.RasterizerState.FrontCounterClockwise = !desc->frontFaceCW;
	pso.RasterizerState.DepthClipEnable = TRUE;
	if( desc->depthBiasEnable ) {
		pso.RasterizerState.DepthBias = (INT)desc->depthBiasConstant;
		pso.RasterizerState.DepthBiasClamp = desc->depthBiasClamp;
		pso.RasterizerState.SlopeScaledDepthBias = desc->depthBiasSlope;
	}
	// culling both sides can't be asked for, but covering no sample comes to the same
	pso.SampleMask = desc->cullMode == RI_CULL_MODE_BOTH ? 0 : UINT_MAX;
	pso.SampleDesc.Count = 1;

	const bool hasDepth = ( desc->depthFormat != RI_FORMAT_UNKNOWN );
	pso.DepthStencilState.DepthEnable = hasDepth && ( desc->depthCompare != RI_COMPARE_NONE );
	pso.DepthStencilState.DepthWriteMask = ( hasDepth && desc->depthWrite ) ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	pso.DepthStencilState.DepthFunc = hasDepth ? __ToCompare( desc->depthCompare ) : D3D12_COMPARISON_FUNC_ALWAYS;
	pso.DSVFormat = hasDepth ? RIFormatToD3D12( desc->depthFormat ) : DXGI_FORMAT_UNKNOWN;

	// only the first entry counts without IndependentBlendEnable
	D3D12_RENDER_TARGET_BLEND_DESC *blend = &pso.BlendState.RenderTarget[0];
	blend->BlendEnable = desc->blendEnable;
	blend->SrcBlend = __ToBlend( desc->srcColor );
	blend->DestBlend = __ToBlend( desc->dstColor );
	blend->BlendOp = D3D12_BLEND_OP_ADD;
	blend->SrcBlendAlpha = __ToAlphaBlend( desc->srcAlpha );
	blend->DestBlendAlpha = __ToAlphaBlend( desc->dstAlpha );
	blend->BlendOpAlpha = D3D12_BLEND_OP_ADD;
	blend->LogicOp = D3D12_LOGIC_OP_NOOP;
	blend->RenderTargetWriteMask = desc->colorWriteMask; // same bits
	pso.NumRenderTargets = desc->colorCount;
	for( uint32_t i = 0; i < desc->colorCount; i++ )
		pso.RTVFormats[i] = RIFormatToD3D12( desc->colorFormats[i] );

	if( !D3D12_WrapResult( dev->d3d12.device->device->CreateGraphicsPipelineState( &pso, IID_PPV_ARGS( &p->state ) ) ) ) {
		delete p;
		return RI_FAIL;
	}
	p->rootSignature = init->d3d12.rootSignature;
	p->rootSignature->AddRef();
	RI_D3D12_SetName( p->state, init->name );
	pipeline->d3d12.pipeline = p;
	return RI_SUCCESS;
}

void RI_D3D12_FreePipeline( struct RID3D12Pipeline_s *pipeline )
{
	if( !pipeline )
		return;
	RI_D3D12_Release( pipeline->state );
	RI_D3D12_Release( pipeline->rootSignature );
	delete pipeline;
}

// ------------------------------------------------------------------------------ shader visible descriptors

bool RI_D3D12_AllocDescriptors( struct RIDevice_s *dev, uint32_t num, uint64_t *allocation, uint32_t *offset )
{
	RID3D12Device_s *device = dev->d3d12.device;
	D3D12MA::VIRTUAL_ALLOCATION_DESC desc = {};
	desc.Size = num;
	D3D12MA::VirtualAllocation block = {};
	UINT64 start = 0;
	if( FAILED( device->resourceBlock->Allocate( &desc, &block, &start ) ) ) {
		if( !device->resourceHeapFull )
			Com_Printf( S_COLOR_RED "D3D12: all %u resource descriptors are in use\n", RI_D3D12_RESOURCE_HEAP_SIZE );
		device->resourceHeapFull = true;
		return false;
	}
	*allocation = block.AllocHandle;
	*offset = (uint32_t)start;
	return true;
}

void RI_D3D12_FreeDescriptors( struct RIDevice_s *dev, uint64_t allocation )
{
	if( allocation )
		dev->d3d12.device->resourceBlock->FreeAllocation( D3D12MA::VirtualAllocation{ allocation } );
}

void RI_D3D12_WriteResourceTable( struct RIDevice_s *dev, uint32_t offset, const struct RID3D12DescriptorWrite_s *writes, uint32_t num )
{
	RID3D12Device_s *device = dev->d3d12.device;
	D3D12_CPU_DESCRIPTOR_HANDLE dst = device->resourceHeap->GetCPUDescriptorHandleForHeapStart();
	dst.ptr += (SIZE_T)offset * device->resourceStride;
	for( uint32_t i = 0; i < num; i++, dst.ptr += device->resourceStride ) {
		const struct RIDescriptor_s *src = writes[i].descriptor;
		if( writes[i].kind == RI_D3D12_BIND_CONSTANT_BUFFER ) {
			D3D12_CONSTANT_BUFFER_VIEW_DESC desc = {};
			if( src ) {
				desc.BufferLocation = src->d3d12.gpuAddress;
				desc.SizeInBytes = (UINT)std::min<uint64_t>( ( src->d3d12.range + 255 ) & ~(uint64_t)255, D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16 );
			}
			device->device->CreateConstantBufferView( &desc, dst );
		} else if( src && src->d3d12.cpuHandle ) {
			device->device->CopyDescriptorsSimple( 1, dst, D3D12_CPU_DESCRIPTOR_HANDLE{ (SIZE_T)src->d3d12.cpuHandle }, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV );
		} else {
			D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
			desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			if( writes[i].kind == RI_D3D12_BIND_TEXTURE_CUBE ) {
				desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
				desc.TextureCube.MipLevels = 1;
			} else {
				desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
				desc.Texture2D.MipLevels = 1;
			}
			device->device->CreateShaderResourceView( nullptr, &desc, dst );
		}
	}
}

bool RI_D3D12_ResolveSamplerTable( struct RIDevice_s *dev, const struct RIDescriptor_s *const *samplers, uint32_t num, uint32_t *offset )
{
	RID3D12Device_s *device = dev->d3d12.device;
	std::vector<SIZE_T> key( num );
	for( uint32_t i = 0; i < num; i++ ) {
		key[i] = samplers[i] ? (SIZE_T)samplers[i]->d3d12.cpuHandle : 0;
		if( !key[i] )
			return false; // there are no null samplers
	}
	const auto it = device->samplerTables.find( key );
	if( it != device->samplerTables.end() ) {
		*offset = it->second;
		return true;
	}
	if( device->samplerHeapUsed + num > RI_D3D12_SAMPLER_HEAP_SIZE ) {
		if( !device->samplerHeapFull )
			Com_Printf( S_COLOR_RED "D3D12: all %u sampler descriptors are in use\n", RI_D3D12_SAMPLER_HEAP_SIZE );
		device->samplerHeapFull = true;
		return false;
	}
	D3D12_CPU_DESCRIPTOR_HANDLE dst = device->samplerHeap->GetCPUDescriptorHandleForHeapStart();
	dst.ptr += (SIZE_T)device->samplerHeapUsed * device->samplerStride;
	for( uint32_t i = 0; i < num; i++, dst.ptr += device->samplerStride )
		device->device->CopyDescriptorsSimple( 1, dst, D3D12_CPU_DESCRIPTOR_HANDLE{ key[i] }, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER );
	*offset = device->samplerHeapUsed;
	device->samplerHeapUsed += num;
	device->samplerTables.emplace( std::move( key ), *offset );
	return true;
}

#endif
