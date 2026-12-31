// D3D12 backend: presenting through a DXGI flip model swapchain.
#include "ri_d3d12_local.h"

#if ( DEVICE_IMPL_D3D12 )

static void __ReleaseImages( RID3D12Swapchain_s *s )
{
	for( uint32_t i = 0; i < s->imageNum; i++ ) {
		RI_D3D12_FreeTextureView( s->views[i].d3d12.view );
		RI_D3D12_FreeTexture( s->textures[i].d3d12.texture );
		s->views[i].d3d12.view = nullptr;
		s->textures[i].d3d12.texture = nullptr;
	}
}

static bool __WrapImages( struct RIDevice_s *dev, struct RISwapchain_s *swapchain )
{
	RID3D12Swapchain_s *s = swapchain->d3d12.swapchain;
	for( uint32_t i = 0; i < s->imageNum; i++ ) {
		RID3D12Texture_s *t = new RID3D12Texture_s();
		s->textures[i].d3d12.texture = t;
		if( !D3D12_WrapResult( s->swapchain->GetBuffer( i, IID_PPV_ARGS( &t->resource ) ) ) )
			return false;
		t->device = dev->d3d12.device;
		t->format = RIFormatToD3D12( swapchain->format );
		t->riFormat = swapchain->format;
		t->usage = RI_USAGE_COLOR_ATTACHMENT;
		t->width = swapchain->width;
		t->height = swapchain->height;
		t->mipNum = t->layerNum = 1;
		t->planeNum = 1;
		t->states.assign( 1, D3D12_RESOURCE_STATE_PRESENT );
		RI_D3D12_SetName( t->resource, "backbuffer" );
		if( RI_D3D12_InitTextureView( dev, &s->textures[i], -1, &s->views[i] ) != RI_SUCCESS )
			return false;
	}
	return true;
}

int RI_D3D12_InitSwapchain( struct RIDevice_s *dev, const struct RISwapchainDesc_s *init, struct RISwapchain_s *swapchain )
{
	IDXGIFactory6 *factory = RI_D3D12_Factory();
	HWND window = (HWND)init->windowHandle->windows.hwnd;
	RID3D12Swapchain_s *s = new RID3D12Swapchain_s();
	DXGI_COLOR_SPACE_TYPE colorSpace;
	swapchain->d3d12.swapchain = s;
	switch( init->format ) {
		case RI_SWAPCHAIN_BT709_G10_16BIT:
			swapchain->format = RI_FORMAT_RGBA16_SFLOAT;
			colorSpace = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
			break;
		case RI_SWAPCHAIN_BT709_G22_10BIT:
			swapchain->format = RI_FORMAT_R10_G10_B10_A2_UNORM;
			colorSpace = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
			break;
		case RI_SWAPCHAIN_BT2020_G2084_10BIT:
			swapchain->format = RI_FORMAT_R10_G10_B10_A2_UNORM;
			colorSpace = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
			break;
		default:
			swapchain->format = RI_FORMAT_RGBA8_UNORM;
			colorSpace = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
			break;
	}

	BOOL tearing = FALSE;
	if( FAILED( factory->CheckFeatureSupport( DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof( tearing ) ) ) )
		tearing = FALSE;
	s->tearing = tearing != FALSE;
	s->flags = s->tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
	s->imageNum = std::min<uint32_t>( std::max<uint32_t>( init->requestImageCount, 2 ), RI_MAX_SWAPCHAIN_IMAGES );

	DXGI_SWAP_CHAIN_DESC1 desc = {};
	desc.Width = init->width;
	desc.Height = init->height;
	desc.Format = RIFormatToD3D12( swapchain->format );
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = s->imageNum;
	desc.Scaling = DXGI_SCALING_STRETCH;
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	desc.Flags = s->flags;
	IDXGISwapChain1 *base = nullptr;
	bool ok = D3D12_WrapResult( factory->CreateSwapChainForHwnd( init->queue->d3d12.queue->queue, window, &desc, nullptr, nullptr, &base ) );
	ok = ok && D3D12_WrapResult( base->QueryInterface( IID_PPV_ARGS( &s->swapchain ) ) );
	RI_D3D12_Release( base );
	if( ok ) {
		// fullscreen is the window's business; DXGI would otherwise switch modes on alt+enter by itself
		factory->MakeWindowAssociation( window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES );
		UINT support = 0;
		if( SUCCEEDED( s->swapchain->CheckColorSpaceSupport( colorSpace, &support ) ) && ( support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT ) )
			D3D12_WrapResult( s->swapchain->SetColorSpace1( colorSpace ) );
		ok = __WrapImages( dev, swapchain );
	}
	if( !ok ) {
		RI_D3D12_FreeSwapchain( swapchain );
		return RI_FAIL;
	}
	return RI_SUCCESS;
}

void RI_D3D12_FreeSwapchain( struct RISwapchain_s *swapchain )
{
	RID3D12Swapchain_s *s = swapchain->d3d12.swapchain;
	if( !s )
		return;
	__ReleaseImages( s );
	RI_D3D12_Release( s->swapchain );
	delete s;
	swapchain->d3d12.swapchain = nullptr;
}

uint32_t RI_D3D12_SwapchainAcquire( struct RISwapchain_s *swapchain )
{
	return swapchain->d3d12.swapchain->swapchain->GetCurrentBackBufferIndex();
}

void RI_D3D12_SwapchainPresent( struct RIDevice_s *dev, struct RISwapchain_s *swapchain )
{
	(void)dev;
	RID3D12Swapchain_s *s = swapchain->d3d12.swapchain;
	const UINT flags = ( !swapchain->vsync && s->tearing ) ? DXGI_PRESENT_ALLOW_TEARING : 0;
	// succeeds with DXGI_STATUS_OCCLUDED when nothing of the window can be seen, which needs no handling
	D3D12_WrapResult( s->swapchain->Present( swapchain->vsync ? 1 : 0, flags ) );
}

int RI_D3D12_SwapchainResize( struct RIDevice_s *dev, struct RISwapchain_s *swapchain, uint16_t width, uint16_t height )
{
	RID3D12Swapchain_s *s = swapchain->d3d12.swapchain;
	if( width == 0 || height == 0 )
		return 0; // minimized; zero would make DXGI pick a size
	__ReleaseImages( s ); // ResizeBuffers fails while anything refers to them
	if( !D3D12_WrapResult( s->swapchain->ResizeBuffers( s->imageNum, width, height, DXGI_FORMAT_UNKNOWN, s->flags ) ) ) {
		__WrapImages( dev, swapchain ); // the old ones are still there
		return RI_FAIL;
	}
	swapchain->width = width;
	swapchain->height = height;
	return __WrapImages( dev, swapchain ) ? 1 : RI_FAIL;
}

struct RITexture_s RI_D3D12_SwapchainTexture( struct RISwapchain_s *swapchain, uint32_t index )
{
	return swapchain->d3d12.swapchain->textures[index];
}

struct RITextureView_s RI_D3D12_SwapchainView( struct RISwapchain_s *swapchain, uint32_t index )
{
	return swapchain->d3d12.swapchain->views[index];
}

uint32_t RI_D3D12_SwapchainImageCount( const struct RISwapchain_s *swapchain )
{
	return swapchain->d3d12.swapchain ? swapchain->d3d12.swapchain->imageNum : 0;
}

#endif
