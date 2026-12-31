// D3D12 backend: formats, CPU descriptors, buffers, textures, their views, and samplers.
#include "ri_d3d12_local.h"

#if ( DEVICE_IMPL_D3D12 )

// Follows RIFormatToVK, so that shaders see the same channels: A8 is a red texture there too. DXGI has no
// 24 bit formats; r_image.c expands those before they get here.
DXGI_FORMAT RIFormatToD3D12( uint32_t format )
{
	switch( format ) {
		case RI_FORMAT_UNKNOWN: return DXGI_FORMAT_UNKNOWN;
		case RI_FORMAT_L8_A8_UNORM: return DXGI_FORMAT_R8G8_UNORM;
		case RI_FORMAT_L8_UNORM: return DXGI_FORMAT_R8_UNORM;
		case RI_FORMAT_A8_UNORM: return DXGI_FORMAT_R8_UNORM;
		case RI_FORMAT_R8_UNORM: return DXGI_FORMAT_R8_UNORM;
		case RI_FORMAT_R8_SNORM: return DXGI_FORMAT_R8_SNORM;
		case RI_FORMAT_R8_UINT: return DXGI_FORMAT_R8_UINT;
		case RI_FORMAT_R8_SINT: return DXGI_FORMAT_R8_SINT;
		case RI_FORMAT_RG8_UNORM: return DXGI_FORMAT_R8G8_UNORM;
		case RI_FORMAT_RG8_SNORM: return DXGI_FORMAT_R8G8_SNORM;
		case RI_FORMAT_RG8_UINT: return DXGI_FORMAT_R8G8_UINT;
		case RI_FORMAT_RG8_SINT: return DXGI_FORMAT_R8G8_SINT;
		case RI_FORMAT_BGRA8_UNORM: return DXGI_FORMAT_B8G8R8A8_UNORM;
		case RI_FORMAT_BGRA8_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
		case RI_FORMAT_RGBA8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM;
		case RI_FORMAT_RGBA8_SNORM: return DXGI_FORMAT_R8G8B8A8_SNORM;
		case RI_FORMAT_RGBA8_UINT: return DXGI_FORMAT_R8G8B8A8_UINT;
		case RI_FORMAT_RGBA8_SINT: return DXGI_FORMAT_R8G8B8A8_SINT;
		case RI_FORMAT_RGBA8_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		case RI_FORMAT_R16_UNORM: return DXGI_FORMAT_R16_UNORM;
		case RI_FORMAT_R16_SNORM: return DXGI_FORMAT_R16_SNORM;
		case RI_FORMAT_R16_UINT: return DXGI_FORMAT_R16_UINT;
		case RI_FORMAT_R16_SINT: return DXGI_FORMAT_R16_SINT;
		case RI_FORMAT_R16_SFLOAT: return DXGI_FORMAT_R16_FLOAT;
		case RI_FORMAT_RG16_UNORM: return DXGI_FORMAT_R16G16_UNORM;
		case RI_FORMAT_RG16_SNORM: return DXGI_FORMAT_R16G16_SNORM;
		case RI_FORMAT_RG16_UINT: return DXGI_FORMAT_R16G16_UINT;
		case RI_FORMAT_RG16_SINT: return DXGI_FORMAT_R16G16_SINT;
		case RI_FORMAT_RG16_SFLOAT: return DXGI_FORMAT_R16G16_FLOAT;
		case RI_FORMAT_RGBA16_UNORM: return DXGI_FORMAT_R16G16B16A16_UNORM;
		case RI_FORMAT_RGBA16_SNORM: return DXGI_FORMAT_R16G16B16A16_SNORM;
		case RI_FORMAT_RGBA16_UINT: return DXGI_FORMAT_R16G16B16A16_UINT;
		case RI_FORMAT_RGBA16_SINT: return DXGI_FORMAT_R16G16B16A16_SINT;
		case RI_FORMAT_RGBA16_SFLOAT: return DXGI_FORMAT_R16G16B16A16_FLOAT;
		case RI_FORMAT_R32_UINT: return DXGI_FORMAT_R32_UINT;
		case RI_FORMAT_R32_SINT: return DXGI_FORMAT_R32_SINT;
		case RI_FORMAT_R32_SFLOAT: return DXGI_FORMAT_R32_FLOAT;
		case RI_FORMAT_RG32_UINT: return DXGI_FORMAT_R32G32_UINT;
		case RI_FORMAT_RG32_SINT: return DXGI_FORMAT_R32G32_SINT;
		case RI_FORMAT_RG32_SFLOAT: return DXGI_FORMAT_R32G32_FLOAT;
		case RI_FORMAT_RGB32_UINT: return DXGI_FORMAT_R32G32B32_UINT;
		case RI_FORMAT_RGB32_SINT: return DXGI_FORMAT_R32G32B32_SINT;
		case RI_FORMAT_RGB32_SFLOAT: return DXGI_FORMAT_R32G32B32_FLOAT;
		case RI_FORMAT_RGBA32_UINT: return DXGI_FORMAT_R32G32B32A32_UINT;
		case RI_FORMAT_RGBA32_SINT: return DXGI_FORMAT_R32G32B32A32_SINT;
		case RI_FORMAT_RGBA32_SFLOAT: return DXGI_FORMAT_R32G32B32A32_FLOAT;
		case RI_FORMAT_R10_G10_B10_A2_UNORM: return DXGI_FORMAT_R10G10B10A2_UNORM;
		case RI_FORMAT_R10_G10_B10_A2_UINT: return DXGI_FORMAT_R10G10B10A2_UINT;
		case RI_FORMAT_R11_G11_B10_UFLOAT: return DXGI_FORMAT_R11G11B10_FLOAT;
		case RI_FORMAT_R9_G9_B9_E5_UNORM: return DXGI_FORMAT_R9G9B9E5_SHAREDEXP;
		case RI_FORMAT_R5_G6_B5_UNORM: return DXGI_FORMAT_B5G6R5_UNORM; // named from the low bits up
		case RI_FORMAT_R5_G5_B5_A1_UNORM: return DXGI_FORMAT_B5G5R5A1_UNORM;
		case RI_FORMAT_BC1_RGBA_UNORM: return DXGI_FORMAT_BC1_UNORM;
		case RI_FORMAT_BC1_RGBA_SRGB: return DXGI_FORMAT_BC1_UNORM_SRGB;
		case RI_FORMAT_BC2_RGBA_UNORM: return DXGI_FORMAT_BC2_UNORM;
		case RI_FORMAT_BC2_RGBA_SRGB: return DXGI_FORMAT_BC2_UNORM_SRGB;
		case RI_FORMAT_BC3_RGBA_UNORM: return DXGI_FORMAT_BC3_UNORM;
		case RI_FORMAT_BC3_RGBA_SRGB: return DXGI_FORMAT_BC3_UNORM_SRGB;
		case RI_FORMAT_BC4_R_UNORM: return DXGI_FORMAT_BC4_UNORM;
		case RI_FORMAT_BC4_R_SNORM: return DXGI_FORMAT_BC4_SNORM;
		case RI_FORMAT_BC5_RG_UNORM: return DXGI_FORMAT_BC5_UNORM;
		case RI_FORMAT_BC5_RG_SNORM: return DXGI_FORMAT_BC5_SNORM;
		case RI_FORMAT_BC6H_RGB_UFLOAT: return DXGI_FORMAT_BC6H_UF16;
		case RI_FORMAT_BC6H_RGB_SFLOAT: return DXGI_FORMAT_BC6H_SF16;
		case RI_FORMAT_BC7_RGBA_UNORM: return DXGI_FORMAT_BC7_UNORM;
		case RI_FORMAT_BC7_RGBA_SRGB: return DXGI_FORMAT_BC7_UNORM_SRGB;
		case RI_FORMAT_D16_UNORM: return DXGI_FORMAT_D16_UNORM;
		case RI_FORMAT_D24_UNORM_S8_UINT: return DXGI_FORMAT_D24_UNORM_S8_UINT;
		case RI_FORMAT_D32_SFLOAT: return DXGI_FORMAT_D32_FLOAT;
		case RI_FORMAT_D32_SFLOAT_S8_UINT: return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
		case RI_FORMAT_D32_SFLOAT_S8_UINT_X24: return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
		default:
			Com_Printf( S_COLOR_YELLOW "D3D12: no equivalent of RI format %u\n", format );
			return DXGI_FORMAT_UNKNOWN;
	}
}

// Depth that is also sampled has to be a typeless resource, viewed as one format for each use.
static DXGI_FORMAT __DepthTypelessFormat( DXGI_FORMAT format )
{
	switch( format ) {
		case DXGI_FORMAT_D16_UNORM: return DXGI_FORMAT_R16_TYPELESS;
		case DXGI_FORMAT_D24_UNORM_S8_UINT: return DXGI_FORMAT_R24G8_TYPELESS;
		case DXGI_FORMAT_D32_FLOAT: return DXGI_FORMAT_R32_TYPELESS;
		case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return DXGI_FORMAT_R32G8X24_TYPELESS;
		default: return format;
	}
}

static DXGI_FORMAT __DepthSampledFormat( DXGI_FORMAT format )
{
	switch( format ) {
		case DXGI_FORMAT_D16_UNORM: return DXGI_FORMAT_R16_UNORM;
		case DXGI_FORMAT_D24_UNORM_S8_UINT: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		case DXGI_FORMAT_D32_FLOAT: return DXGI_FORMAT_R32_FLOAT;
		case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
		default: return format;
	}
}

static uint8_t __PlaneNum( DXGI_FORMAT format )
{
	return ( format == DXGI_FORMAT_D24_UNORM_S8_UINT || format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT ) ? 2 : 1;
}

// -------------------------------------------------------------------------------------- CPU descriptors

void RI_D3D12_InitCpuHeap( RID3D12CpuHeap_s *heap, ID3D12Device *device, D3D12_DESCRIPTOR_HEAP_TYPE type )
{
	heap->device = device;
	heap->type = type;
	heap->stride = device->GetDescriptorHandleIncrementSize( type );
}

void RI_D3D12_ShutdownCpuHeap( RID3D12CpuHeap_s *heap )
{
	for( ID3D12DescriptorHeap *h : heap->heaps )
		h->Release();
	heap->heaps.clear();
	heap->freeHandles.clear();
}

SIZE_T RI_D3D12_AllocCpuDescriptor( RID3D12CpuHeap_s *heap )
{
	if( heap->freeHandles.empty() ) {
		D3D12_DESCRIPTOR_HEAP_DESC desc = {};
		desc.Type = heap->type;
		desc.NumDescriptors = 256;
		ID3D12DescriptorHeap *page = nullptr;
		if( !D3D12_WrapResult( heap->device->CreateDescriptorHeap( &desc, IID_PPV_ARGS( &page ) ) ) )
			return 0;
		heap->heaps.push_back( page );
		const SIZE_T start = page->GetCPUDescriptorHandleForHeapStart().ptr;
		for( uint32_t i = desc.NumDescriptors; i > 0; i-- )
			heap->freeHandles.push_back( start + (SIZE_T)( i - 1 ) * heap->stride );
	}
	const SIZE_T handle = heap->freeHandles.back();
	heap->freeHandles.pop_back();
	return handle;
}

void RI_D3D12_FreeCpuDescriptor( RID3D12CpuHeap_s *heap, SIZE_T handle )
{
	if( handle )
		heap->freeHandles.push_back( handle );
}

// ---------------------------------------------------------------------------------------------- buffers

int RI_D3D12_InitBuffer( struct RIDevice_s *dev, const struct RIBufferDesc_s *desc, struct RIBuffer_s *buffer )
{
	RID3D12Device_s *device = dev->d3d12.device;
	const bool accelStorage = ( desc->usage & RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE ) != 0;

	D3D12_RESOURCE_DESC resourceDesc = {};
	resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	// constant buffer views come in units of 256 bytes, and may not reach past the end
	resourceDesc.Width = ( std::max<uint64_t>( desc->size, 1 ) + 255 ) & ~(uint64_t)255;
	resourceDesc.Height = 1;
	resourceDesc.DepthOrArraySize = 1;
	resourceDesc.MipLevels = 1;
	resourceDesc.SampleDesc.Count = 1;
	resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	if( desc->memoryLocation == RI_MEMORY_DEVICE &&
		( desc->usage & ( RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE | RI_BUFFER_USAGE_SCRATCH | RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE ) ) )
		resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

	D3D12MA::ALLOCATION_DESC allocationDesc = {};
	D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
	allocationDesc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
	if( desc->memoryLocation == RI_MEMORY_HOST_UPLOAD ) {
		allocationDesc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
		state = D3D12_RESOURCE_STATE_GENERIC_READ;
	} else if( desc->memoryLocation == RI_MEMORY_HOST_READBACK ) {
		allocationDesc.HeapType = D3D12_HEAP_TYPE_READBACK;
		state = D3D12_RESOURCE_STATE_COPY_DEST;
	} else if( accelStorage ) {
		state = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
	}

	RID3D12Buffer_s *b = new RID3D12Buffer_s();
	if( !D3D12_WrapResult( device->allocator->CreateResource( &allocationDesc, &resourceDesc, state, nullptr, &b->allocation, IID_PPV_ARGS( &b->resource ) ) ) ) {
		delete b;
		return RI_FAIL;
	}
	b->memoryLocation = desc->memoryLocation;
	b->accelStorage = accelStorage;
	b->state = state;

	void *mapped = nullptr;
	if( desc->memoryLocation != RI_MEMORY_DEVICE ) {
		const D3D12_RANGE none = { 0, 0 };
		// stays mapped until it is released, which D3D12 allows
		if( !D3D12_WrapResult( b->resource->Map( 0, desc->memoryLocation == RI_MEMORY_HOST_READBACK ? nullptr : &none, &mapped ) ) ) {
			RI_D3D12_FreeBuffer( b );
			return RI_FAIL;
		}
	}
	buffer->d3d12.buffer = b;
	buffer->d3d12.gpuAddress = b->resource->GetGPUVirtualAddress();
	buffer->d3d12.mapped = mapped;
	buffer->d3d12.size = resourceDesc.Width;
	return RI_SUCCESS;
}

void RI_D3D12_FreeBuffer( struct RID3D12Buffer_s *buffer )
{
	if( !buffer )
		return;
	RI_D3D12_Release( buffer->resource );
	RI_D3D12_Release( buffer->allocation );
	delete buffer;
}

// --------------------------------------------------------------------------------------------- textures

int RI_D3D12_InitTexture( struct RIDevice_s *dev, const struct RID3D12TextureDesc_s *desc, struct RITexture_s *tex )
{
	RID3D12Device_s *device = dev->d3d12.device;
	const bool depth = ( desc->usage & RI_USAGE_DEPTH_STENCIL_ATTACHMENT ) != 0;
	const bool attachment = depth || ( desc->usage & RI_USAGE_COLOR_ATTACHMENT );
	const DXGI_FORMAT format = RIFormatToD3D12( desc->format );
	assert( !desc->cube || desc->layerNum == 6 );
	if( format == DXGI_FORMAT_UNKNOWN )
		return RI_FAIL;

	D3D12_RESOURCE_DESC resourceDesc = {};
	resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	resourceDesc.Width = desc->width;
	resourceDesc.Height = desc->height;
	resourceDesc.DepthOrArraySize = desc->layerNum;
	resourceDesc.MipLevels = desc->mipNum;
	resourceDesc.Format = ( depth && ( desc->usage & RI_USAGE_SHADER_RESOURCE ) ) ? __DepthTypelessFormat( format ) : format;
	resourceDesc.SampleDesc.Count = 1;
	if( desc->usage & RI_USAGE_COLOR_ATTACHMENT )
		resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	if( desc->usage & RI_USAGE_SHADER_RESOURCE_STORAGE )
		resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	if( depth ) {
		resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
		if( !( desc->usage & RI_USAGE_SHADER_RESOURCE ) )
			resourceDesc.Flags |= D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
	}

	D3D12_CLEAR_VALUE clear = {};
	clear.Format = format;
	if( depth )
		clear.DepthStencil.Depth = 1.0f;

	D3D12MA::ALLOCATION_DESC allocationDesc = {};
	allocationDesc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
	// a target placed in shared memory would have to be cleared or discarded before anything else touches it
	if( attachment )
		allocationDesc.Flags = D3D12MA::ALLOCATION_FLAG_COMMITTED;

	RID3D12Texture_s *t = new RID3D12Texture_s();
	if( !D3D12_WrapResult( device->allocator->CreateResource( &allocationDesc, &resourceDesc, D3D12_RESOURCE_STATE_COMMON, attachment ? &clear : nullptr, &t->allocation, IID_PPV_ARGS( &t->resource ) ) ) ) {
		delete t;
		return RI_FAIL;
	}
	t->device = device;
	t->format = format;
	t->riFormat = desc->format;
	t->usage = desc->usage;
	t->width = desc->width;
	t->height = desc->height;
	t->mipNum = desc->mipNum;
	t->layerNum = desc->layerNum;
	t->planeNum = __PlaneNum( format );
	t->cube = desc->cube;
	t->states.assign( (size_t)t->mipNum * t->layerNum * t->planeNum, D3D12_RESOURCE_STATE_COMMON );
	RI_D3D12_SetName( t->resource, desc->name );
	tex->d3d12.texture = t;
	return RI_SUCCESS;
}

void RI_D3D12_FreeTexture( struct RID3D12Texture_s *texture )
{
	if( !texture )
		return;
	RI_D3D12_Release( texture->resource );
	RI_D3D12_Release( texture->allocation );
	delete texture;
}

int RI_D3D12_InitTextureView( struct RIDevice_s *dev, const struct RITexture_s *tex, int face, struct RITextureView_s *view )
{
	RID3D12Device_s *device = dev->d3d12.device;
	const RID3D12Texture_s *t = tex->d3d12.texture;
	RID3D12View_s *v = new RID3D12View_s();
	bool failed = false;
	v->device = device;

	if( ( t->usage & RI_USAGE_SHADER_RESOURCE ) && face < 0 ) {
		D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
		desc.Format = __DepthSampledFormat( t->format );
		desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		if( t->cube ) {
			desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
			desc.TextureCube.MipLevels = t->mipNum;
		} else if( t->layerNum > 1 ) {
			desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
			desc.Texture2DArray.MipLevels = t->mipNum;
			desc.Texture2DArray.ArraySize = t->layerNum;
		} else {
			desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			desc.Texture2D.MipLevels = t->mipNum;
		}
		v->sampled = RI_D3D12_AllocCpuDescriptor( &device->resourceViews );
		if( v->sampled )
			device->device->CreateShaderResourceView( t->resource, &desc, D3D12_CPU_DESCRIPTOR_HANDLE{ v->sampled } );
		else
			failed = true;
	}
	if( ( t->usage & RI_USAGE_SHADER_RESOURCE_STORAGE ) && face < 0 ) {
		D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {};
		desc.Format = t->format;
		if( t->layerNum > 1 ) {
			desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
			desc.Texture2DArray.ArraySize = t->layerNum;
		} else {
			desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
		}
		v->storage = RI_D3D12_AllocCpuDescriptor( &device->resourceViews );
		if( v->storage )
			device->device->CreateUnorderedAccessView( t->resource, nullptr, &desc, D3D12_CPU_DESCRIPTOR_HANDLE{ v->storage } );
		else
			failed = true;
	}
	if( t->usage & RI_USAGE_COLOR_ATTACHMENT ) {
		D3D12_RENDER_TARGET_VIEW_DESC desc = {};
		desc.Format = t->format;
		if( t->layerNum > 1 ) {
			desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
			desc.Texture2DArray.FirstArraySlice = face >= 0 ? (UINT)face : 0;
			desc.Texture2DArray.ArraySize = 1;
		} else {
			desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
		}
		v->renderTarget = RI_D3D12_AllocCpuDescriptor( &device->renderTargets );
		if( v->renderTarget )
			device->device->CreateRenderTargetView( t->resource, &desc, D3D12_CPU_DESCRIPTOR_HANDLE{ v->renderTarget } );
		else
			failed = true;
	}
	if( t->usage & RI_USAGE_DEPTH_STENCIL_ATTACHMENT ) {
		D3D12_DEPTH_STENCIL_VIEW_DESC desc = {};
		desc.Format = t->format;
		desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		v->depthStencil = RI_D3D12_AllocCpuDescriptor( &device->depthStencils );
		if( v->depthStencil )
			device->device->CreateDepthStencilView( t->resource, &desc, D3D12_CPU_DESCRIPTOR_HANDLE{ v->depthStencil } );
		else
			failed = true;
	}
	if( failed ) {
		RI_D3D12_FreeTextureView( v );
		return RI_FAIL;
	}
	view->d3d12.view = v;
	return RI_SUCCESS;
}

void RI_D3D12_FreeTextureView( struct RID3D12View_s *view )
{
	if( !view )
		return;
	RI_D3D12_FreeCpuDescriptor( &view->device->resourceViews, view->sampled );
	RI_D3D12_FreeCpuDescriptor( &view->device->resourceViews, view->storage );
	RI_D3D12_FreeCpuDescriptor( &view->device->renderTargets, view->renderTarget );
	RI_D3D12_FreeCpuDescriptor( &view->device->depthStencils, view->depthStencil );
	delete view;
}

uint64_t RI_D3D12_ViewDescriptor( const struct RITextureView_s *view, bool storage )
{
	if( !view->d3d12.view )
		return 0;
	return storage ? view->d3d12.view->storage : view->d3d12.view->sampled;
}

// --------------------------------------------------------------------------------------------- samplers

int RI_D3D12_InitSampler( struct RIDevice_s *dev, const struct RID3D12SamplerDesc_s *desc, struct RISampler_s *sampler )
{
	RID3D12Device_s *device = dev->d3d12.device;
	const bool nearest = desc->nearestMin || desc->nearestMag || desc->nearestMip;
	D3D12_SAMPLER_DESC samplerDesc = {};
	// anisotropic filtering is linear in every direction, so a request for nearest wins over it
	if( desc->maxAnisotropy > 1.0f && !nearest )
		samplerDesc.Filter = D3D12_ENCODE_ANISOTROPIC_FILTER( desc->compareLessEqual ? D3D12_FILTER_REDUCTION_TYPE_COMPARISON : D3D12_FILTER_REDUCTION_TYPE_STANDARD );
	else
		samplerDesc.Filter = D3D12_ENCODE_BASIC_FILTER( desc->nearestMin ? D3D12_FILTER_TYPE_POINT : D3D12_FILTER_TYPE_LINEAR, desc->nearestMag ? D3D12_FILTER_TYPE_POINT : D3D12_FILTER_TYPE_LINEAR,
														desc->nearestMip ? D3D12_FILTER_TYPE_POINT : D3D12_FILTER_TYPE_LINEAR,
														desc->compareLessEqual ? D3D12_FILTER_REDUCTION_TYPE_COMPARISON : D3D12_FILTER_REDUCTION_TYPE_STANDARD );
	samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = desc->clamp ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	samplerDesc.MaxAnisotropy = (UINT)std::min( std::max( desc->maxAnisotropy, 1.0f ), (float)D3D12_REQ_MAXANISOTROPY );
	samplerDesc.ComparisonFunc = desc->compareLessEqual ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_NEVER;
	samplerDesc.MaxLOD = desc->maxLod;
	const SIZE_T handle = RI_D3D12_AllocCpuDescriptor( &device->samplers );
	if( !handle )
		return RI_FAIL;
	device->device->CreateSampler( &samplerDesc, D3D12_CPU_DESCRIPTOR_HANDLE{ handle } );
	sampler->d3d12.cpuHandle = handle;
	return RI_SUCCESS;
}

void RI_D3D12_FreeSampler( struct RIDevice_s *dev, struct RISampler_s *sampler )
{
	RID3D12Device_s *device = dev->d3d12.device;
	const SIZE_T handle = (SIZE_T)sampler->d3d12.cpuHandle;
	// The handle will be given out again, so no table may be found by it. The tables' space isn't reused.
	for( auto it = device->samplerTables.begin(); it != device->samplerTables.end(); )
		it = std::find( it->first.begin(), it->first.end(), handle ) != it->first.end() ? device->samplerTables.erase( it ) : std::next( it );
	RI_D3D12_FreeCpuDescriptor( &device->samplers, handle );
	sampler->d3d12.cpuHandle = 0;
}

#endif
