// D3D12 backend: adapters, the device and its queues, fences, and what is known about a lost device.
#include "ri_d3d12_local.h"

#if ( DEVICE_IMPL_D3D12 )

#include "ri_gpu_preset.h"

#include <dxgidebug.h>

static struct {
	IDXGIFactory6 *factory;
	bool debugLayer;
	bool dred;
	ID3D12Device *device; // for reporting a removal; not a reference
} d3d12;

IDXGIFactory6 *RI_D3D12_Factory( void )
{
	return d3d12.factory;
}

static const char *__RemovedReasonName( HRESULT hr )
{
	switch( hr ) {
		case DXGI_ERROR_DEVICE_HUNG: return "hung, a command took too long or was invalid";
		case DXGI_ERROR_DEVICE_REMOVED: return "removed, unplugged or its driver was updated";
		case DXGI_ERROR_DEVICE_RESET: return "reset, a command was invalid";
		case DXGI_ERROR_DRIVER_INTERNAL_ERROR: return "driver internal error";
		case DXGI_ERROR_INVALID_CALL: return "invalid call";
		case E_OUTOFMEMORY: return "out of memory";
		default: return "unknown reason";
	}
}

// Names the command lists the GPU hadn't finished and what was allocated around a faulting address.
static void __ReportRemoval( void )
{
	ID3D12DeviceRemovedExtendedData *data = nullptr;
	if( !d3d12.dred || FAILED( d3d12.device->QueryInterface( IID_PPV_ARGS( &data ) ) ) )
		return;
	D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT crumbs = {};
	if( SUCCEEDED( data->GetAutoBreadcrumbsOutput( &crumbs ) ) ) {
		for( const D3D12_AUTO_BREADCRUMB_NODE *node = crumbs.pHeadAutoBreadcrumbNode; node; node = node->pNext ) {
			const UINT done = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
			if( done == 0 || done >= node->BreadcrumbCount )
				continue; // never started, or finished
			Com_Printf( S_COLOR_YELLOW "D3D12: command list %s stopped after operation %u of %u (type %i)\n", node->pCommandListDebugNameA ? node->pCommandListDebugNameA : "<unnamed>", done,
						node->BreadcrumbCount, node->pCommandHistory ? (int)node->pCommandHistory[done] : -1 );
		}
	}
	D3D12_DRED_PAGE_FAULT_OUTPUT fault = {};
	if( SUCCEEDED( data->GetPageFaultAllocationOutput( &fault ) ) && fault.PageFaultVA ) {
		Com_Printf( S_COLOR_YELLOW "D3D12: page fault at 0x%llx\n", (unsigned long long)fault.PageFaultVA );
		for( const D3D12_DRED_ALLOCATION_NODE *node = fault.pHeadExistingAllocationNode; node; node = node->pNext )
			Com_Printf( S_COLOR_YELLOW "D3D12:   in %s\n", node->ObjectNameA ? node->ObjectNameA : "<unnamed>" );
		for( const D3D12_DRED_ALLOCATION_NODE *node = fault.pHeadRecentFreedAllocationNode; node; node = node->pNext )
			Com_Printf( S_COLOR_YELLOW "D3D12:   recently freed: %s\n", node->ObjectNameA ? node->ObjectNameA : "<unnamed>" );
	}
	data->Release();
}

bool RI_D3D12_CheckResult( HRESULT hr, const char *sourceFilename, const char *functionName, int sourceLine )
{
	if( SUCCEEDED( hr ) )
		return true;
	Com_Printf( S_COLOR_YELLOW "RI: D3D12 0x%08x, file %s:%i (%s)\n", (unsigned)hr, sourceFilename, sourceLine, functionName );

	const HRESULT reason = d3d12.device ? d3d12.device->GetDeviceRemovedReason() : S_OK;
	if( FAILED( reason ) ) {
		// Raised once: tearing the renderer down on a lost device makes more calls fail the same way.
		static bool reported = false;
		if( !reported ) {
			reported = true;
			__ReportRemoval();
			Sys_Error( "The GPU device was lost (%s) in %s, %s:%i", __RemovedReasonName( reason ), functionName, sourceFilename, sourceLine );
		}
	}
	return false;
}

void RI_D3D12_SetName( ID3D12Object *object, const char *name )
{
	wchar_t wide[128];
	if( !object || !name )
		return;
	if( MultiByteToWideChar( CP_UTF8, 0, name, -1, wide, (int)( sizeof( wide ) / sizeof( wide[0] ) ) ) > 0 )
		object->SetName( wide );
}

// ---------------------------------------------------------------------------------------------- renderer

int RI_D3D12_InitRenderer( const struct RIBackendInit_s *init )
{
	memset( &d3d12, 0, sizeof( d3d12 ) );
	if( init->d3d12.enableValidationLayer ) {
		ID3D12Debug *debug = nullptr;
		if( SUCCEEDED( D3D12GetDebugInterface( IID_PPV_ARGS( &debug ) ) ) ) {
			debug->EnableDebugLayer();
			debug->Release();
			d3d12.debugLayer = true;
		} else {
			Com_Printf( S_COLOR_YELLOW "D3D12: no debug layer, is the Graphics Tools feature installed?\n" );
		}
		// applies to devices created from here on
		ID3D12DeviceRemovedExtendedDataSettings *settings = nullptr;
		if( SUCCEEDED( D3D12GetDebugInterface( IID_PPV_ARGS( &settings ) ) ) ) {
			settings->SetAutoBreadcrumbsEnablement( D3D12_DRED_ENABLEMENT_FORCED_ON );
			settings->SetPageFaultEnablement( D3D12_DRED_ENABLEMENT_FORCED_ON );
			settings->Release();
			d3d12.dred = true;
		}
	}

	// DXGI's debug layer can be missing where the D3D12 one is there
	HRESULT hr = E_FAIL;
	if( d3d12.debugLayer )
		hr = CreateDXGIFactory2( DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS( &d3d12.factory ) );
	if( FAILED( hr ) )
		hr = CreateDXGIFactory2( 0, IID_PPV_ARGS( &d3d12.factory ) );
	return D3D12_WrapResult( hr ) ? RI_SUCCESS : RI_FAIL;
}

void RI_D3D12_ShutdownRenderer( void )
{
	RI_D3D12_Release( d3d12.factory );
	memset( &d3d12, 0, sizeof( d3d12 ) );
}

static uint8_t __VendorFromId( uint32_t id )
{
	switch( id ) {
		case 0x10DE: return RI_NVIDIA;
		case 0x1002: return RI_AMD;
		case 0x8086: return RI_INTEL;
		default: return RI_UNKNOWN;
	}
}

static bool __DescribeAdapter( IDXGIAdapter1 *src, struct RIPhysicalAdapter_s *dst )
{
	DXGI_ADAPTER_DESC1 desc = {};
	if( !D3D12_WrapResult( src->GetDesc1( &desc ) ) )
		return false;

	// a probe device is the only way to ask; failing just means this level isn't supported
	static const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
	ID3D12Device *device = nullptr;
	memset( dst, 0, sizeof( *dst ) );
	for( size_t i = 0; i < sizeof( levels ) / sizeof( levels[0] ) && !device; i++ ) {
		dst->d3d12.featureLevel = levels[i];
		if( FAILED( D3D12CreateDevice( src, levels[i], IID_PPV_ARGS( &device ) ) ) )
			device = nullptr;
	}
	if( !device )
		return false;

	const bool software = ( desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE ) != 0;
	WideCharToMultiByte( CP_UTF8, 0, desc.Description, -1, dst->name, sizeof( dst->name ) - 1, nullptr, nullptr );
	dst->luid = ( (uint64_t)(uint32_t)desc.AdapterLuid.HighPart << 32 ) | desc.AdapterLuid.LowPart;
	dst->videoMemorySize = desc.DedicatedVideoMemory;
	dst->systemMemorySize = desc.DedicatedSystemMemory + desc.SharedSystemMemory;
	dst->deviceId = desc.DeviceId;
	dst->vendor = __VendorFromId( desc.VendorId );
	dst->presetLevel = RI_GPU_PRESET_NONE;
	for( size_t i = 0; i < sizeof( gpuPCPresets ) / sizeof( gpuPCPresets[0] ); i++ ) {
		if( gpuPCPresets[i].vendorId == desc.VendorId && gpuPCPresets[i].modelId == desc.DeviceId ) {
			dst->presetLevel = (uint8_t)gpuPCPresets[i].preset;
			break;
		}
	}

	// an adapter that shares its memory with the CPU is an integrated one
	D3D12_FEATURE_DATA_ARCHITECTURE architecture = {};
	const bool uma = SUCCEEDED( device->CheckFeatureSupport( D3D12_FEATURE_ARCHITECTURE, &architecture, sizeof( architecture ) ) ) && architecture.UMA;
	dst->type = software ? RI_ADAPTER_TYPE_CPU : uma ? RI_ADAPTER_TYPE_INTEGRATED_GPU : RI_ADAPTER_TYPE_DISCRETE_GPU;

	D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
	if( SUCCEEDED( device->CheckFeatureSupport( D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof( options ) ) ) )
		dst->bindlessTier = options.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_3 ? 1 : 0;
	D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
	if( SUCCEEDED( device->CheckFeatureSupport( D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof( options5 ) ) ) )
		dst->d3d12.raytracingTier = (uint8_t)options5.RaytracingTier; // tiers are already major * 10 + minor

	dst->viewportMaxNum = D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
	dst->viewportBoundsRange[0] = D3D12_VIEWPORT_BOUNDS_MIN;
	dst->viewportBoundsRange[1] = D3D12_VIEWPORT_BOUNDS_MAX;
	dst->attachmentMaxDim = D3D12_REQ_RENDER_TO_BUFFER_WINDOW_WIDTH;
	dst->attachmentLayerMaxNum = D3D12_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION;
	dst->colorAttachmentMaxNum = D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT;
	dst->texture1DMaxDim = D3D12_REQ_TEXTURE1D_U_DIMENSION;
	dst->texture2DMaxDim = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
	dst->texture3DMaxDim = D3D12_REQ_TEXTURE3D_U_V_OR_W_DIMENSION;
	dst->textureArrayLayerMaxNum = D3D12_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION;
	dst->constantBufferMaxRange = D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16;
	dst->storageBufferMaxRange = UINT32_MAX;
	dst->samplerAnisotropyMax = D3D12_REQ_MAXANISOTROPY;
	dst->uploadBufferTextureRowAlignment = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
	dst->uploadBufferOffsetAlignment = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
	dst->bufferShaderResourceOffsetAlignment = D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT;
	dst->constantBufferOffsetAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
	dst->scratchBufferOffsetAlignment = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
	dst->bufferTextureGranularity = 1;
	dst->bufferMaxSize = UINT32_MAX;
	device->Release();
	return true;
}

int RI_D3D12_EnumerateAdapters( struct RIPhysicalAdapter_s *adapters, uint32_t *numAdapters )
{
	std::vector<RIPhysicalAdapter_s> found;
	RIPhysicalAdapter_s described;
	IDXGIAdapter1 *adapter = nullptr;
	for( UINT i = 0; SUCCEEDED( d3d12.factory->EnumAdapterByGpuPreference( i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS( &adapter ) ) ); i++ ) {
		DXGI_ADAPTER_DESC1 desc = {};
		adapter->GetDesc1( &desc );
		if( !( desc.Flags & ( DXGI_ADAPTER_FLAG_SOFTWARE | DXGI_ADAPTER_FLAG_REMOTE ) ) && __DescribeAdapter( adapter, &described ) )
			found.push_back( described );
		adapter->Release();
	}
	// the software rasterizer, so that there is something to run on without a usable GPU
	if( SUCCEEDED( d3d12.factory->EnumWarpAdapter( IID_PPV_ARGS( &adapter ) ) ) ) {
		if( __DescribeAdapter( adapter, &described ) ) {
			described.type = RI_ADAPTER_TYPE_CPU;
			found.push_back( described );
		}
		adapter->Release();
	}

	if( found.empty() ) {
		Com_Printf( S_COLOR_RED "D3D12: no adapter supports feature level 11_0\n" );
		*numAdapters = 0;
		return RI_FAIL;
	}
	if( adapters ) {
		*numAdapters = std::min( *numAdapters, (uint32_t)found.size() );
		memcpy( adapters, found.data(), sizeof( *adapters ) * *numAdapters );
	} else {
		*numAdapters = (uint32_t)found.size();
	}
	return RI_SUCCESS;
}

// ------------------------------------------------------------------------------------------------ device

// The log is the only place these can be seen without a debugger attached.
static void __DrainMessages( RID3D12Device_s *device )
{
	if( !device->infoQueue )
		return;
	std::vector<uint8_t> storage;
	const UINT64 num = device->infoQueue->GetNumStoredMessagesAllowedByRetrievalFilter();
	for( UINT64 i = 0; i < num; i++ ) {
		SIZE_T size = 0;
		if( FAILED( device->infoQueue->GetMessage( i, nullptr, &size ) ) || size == 0 )
			continue;
		storage.resize( size );
		D3D12_MESSAGE *message = (D3D12_MESSAGE *)storage.data();
		if( SUCCEEDED( device->infoQueue->GetMessage( i, message, &size ) ) )
			Com_Printf( S_COLOR_YELLOW "D3D12 debug layer: %s\n", message->pDescription );
	}
	device->infoQueue->ClearStoredMessages();
}

static bool __InitDescriptorHeaps( RID3D12Device_s *device )
{
	RI_D3D12_InitCpuHeap( &device->resourceViews, device->device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV );
	RI_D3D12_InitCpuHeap( &device->samplers, device->device, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER );
	RI_D3D12_InitCpuHeap( &device->renderTargets, device->device, D3D12_DESCRIPTOR_HEAP_TYPE_RTV );
	RI_D3D12_InitCpuHeap( &device->depthStencils, device->device, D3D12_DESCRIPTOR_HEAP_TYPE_DSV );
	device->resourceStride = device->resourceViews.stride;
	device->samplerStride = device->samplers.stride;

	D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
	heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	heapDesc.NumDescriptors = RI_D3D12_RESOURCE_HEAP_SIZE;
	if( !D3D12_WrapResult( device->device->CreateDescriptorHeap( &heapDesc, IID_PPV_ARGS( &device->resourceHeap ) ) ) )
		return false;
	heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
	heapDesc.NumDescriptors = RI_D3D12_SAMPLER_HEAP_SIZE;
	if( !D3D12_WrapResult( device->device->CreateDescriptorHeap( &heapDesc, IID_PPV_ARGS( &device->samplerHeap ) ) ) )
		return false;
	D3D12MA::VIRTUAL_BLOCK_DESC blockDesc = {};
	blockDesc.Size = RI_D3D12_RESOURCE_HEAP_SIZE;
	return D3D12_WrapResult( D3D12MA::CreateVirtualBlock( &blockDesc, &device->resourceBlock ) );
}

static bool __InitQueues( struct RIDevice_s *dev )
{
	static const D3D12_COMMAND_LIST_TYPE types[RI_QUEUE_LEN] = { D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_LIST_TYPE_COPY };
	static const char *const names[RI_QUEUE_LEN] = { "graphics", "compute", "copy" };
	RID3D12Device_s *device = dev->d3d12.device;
	for( uint32_t i = 0; i < RI_QUEUE_LEN; i++ ) {
		RID3D12Queue_s *queue = &device->queues[i];
		D3D12_COMMAND_QUEUE_DESC desc = {};
		desc.Type = queue->type = types[i];
		if( !D3D12_WrapResult( device->device->CreateCommandQueue( &desc, IID_PPV_ARGS( &queue->queue ) ) ) ||
			!D3D12_WrapResult( device->device->CreateFence( 0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS( &queue->idleFence ) ) ) )
			return false;
		RI_D3D12_SetName( queue->queue, names[i] );
		dev->queues[i].d3d12.queue = queue;
	}
	UINT64 frequency = 0;
	if( SUCCEEDED( device->queues[RI_QUEUE_GRAPHICS].queue->GetTimestampFrequency( &frequency ) ) )
		dev->physicalAdapter.timestampFrequencyHz = frequency;
	return true;
}

int RI_D3D12_InitDevice( const struct RIDeviceDesc_s *init, struct RIDevice_s *dev )
{
	RID3D12Device_s *device = new RID3D12Device_s();
	dev->d3d12.device = device;

	LUID luid;
	luid.HighPart = (LONG)( dev->physicalAdapter.luid >> 32 );
	luid.LowPart = (DWORD)dev->physicalAdapter.luid;
	if( !D3D12_WrapResult( d3d12.factory->EnumAdapterByLuid( luid, IID_PPV_ARGS( &device->adapter ) ) ) ||
		!D3D12_WrapResult( D3D12CreateDevice( device->adapter, (D3D_FEATURE_LEVEL)dev->physicalAdapter.d3d12.featureLevel, IID_PPV_ARGS( &device->device ) ) ) ) {
		RI_D3D12_FreeDevice( dev );
		return RI_FAIL;
	}
	d3d12.device = device->device;

	if( d3d12.debugLayer && SUCCEEDED( device->device->QueryInterface( IID_PPV_ARGS( &device->infoQueue ) ) ) ) {
		D3D12_MESSAGE_SEVERITY hidden[] = { D3D12_MESSAGE_SEVERITY_INFO, D3D12_MESSAGE_SEVERITY_MESSAGE };
		D3D12_MESSAGE_ID hiddenIds[] = {
			// clears take any colour, only the fast path needs the one the texture was created with
			D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE,
			D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE,
		};
		D3D12_INFO_QUEUE_FILTER filter = {};
		filter.DenyList.NumSeverities = sizeof( hidden ) / sizeof( hidden[0] );
		filter.DenyList.pSeverityList = hidden;
		filter.DenyList.NumIDs = sizeof( hiddenIds ) / sizeof( hiddenIds[0] );
		filter.DenyList.pIDList = hiddenIds;
		device->infoQueue->PushStorageFilter( &filter );
	}

	D3D12MA::ALLOCATOR_DESC allocatorDesc = {};
	allocatorDesc.pDevice = device->device;
	allocatorDesc.pAdapter = device->adapter;
	if( !D3D12_WrapResult( D3D12MA::CreateAllocator( &allocatorDesc, &device->allocator ) ) || !__InitDescriptorHeaps( device ) || !__InitQueues( dev ) ) {
		RI_D3D12_FreeDevice( dev );
		return RI_FAIL;
	}

	if( init->enableAccelStructures && dev->physicalAdapter.d3d12.raytracingTier >= D3D12_RAYTRACING_TIER_1_0 &&
		SUCCEEDED( device->device->QueryInterface( IID_PPV_ARGS( &device->device5 ) ) ) ) {
		dev->accelStructures = true;
		// tier 1.1 has ray queries, but they need shader model 6.5 and shaders are compiled for 5.1
		dev->rayQuery = false;
	}
	return RI_SUCCESS;
}

void RI_D3D12_FreeDevice( struct RIDevice_s *dev )
{
	RID3D12Device_s *device = dev->d3d12.device;
	if( !device )
		return;
	for( uint32_t i = 0; i < RI_QUEUE_LEN; i++ ) {
		if( device->queues[i].queue && device->queues[i].idleFence )
			RI_D3D12_WaitQueueIdle( dev, &dev->queues[i] );
	}
	RI_D3D12_ShutdownMips( dev );
	for( uint32_t i = 0; i < RI_QUEUE_LEN; i++ ) {
		RI_D3D12_Release( device->queues[i].idleFence );
		RI_D3D12_Release( device->queues[i].queue );
	}
	if( device->resourceBlock )
		device->resourceBlock->Clear();
	RI_D3D12_Release( device->resourceBlock );
	RI_D3D12_Release( device->resourceHeap );
	RI_D3D12_Release( device->samplerHeap );
	RI_D3D12_ShutdownCpuHeap( &device->resourceViews );
	RI_D3D12_ShutdownCpuHeap( &device->samplers );
	RI_D3D12_ShutdownCpuHeap( &device->renderTargets );
	RI_D3D12_ShutdownCpuHeap( &device->depthStencils );
	RI_D3D12_Release( device->allocator );
	RI_D3D12_Release( device->device5 );
	__DrainMessages( device );
	RI_D3D12_Release( device->infoQueue );
	d3d12.device = nullptr;
	RI_D3D12_Release( device->device );
	RI_D3D12_Release( device->adapter );
	delete device;
	dev->d3d12.device = nullptr;
}

bool RI_D3D12_QueryMemoryStats( struct RIDevice_s *dev, struct RIMemoryStats_s *stats )
{
	D3D12MA::Budget local = {}, nonLocal = {};
	dev->d3d12.device->allocator->GetBudget( &local, &nonLocal );
	stats->localUsage = local.UsageBytes;
	stats->localBudget = local.BudgetBytes;
	stats->nonLocalUsage = nonLocal.UsageBytes;
	stats->nonLocalBudget = nonLocal.BudgetBytes;
	stats->allocatorBlockBytes = local.Stats.BlockBytes + nonLocal.Stats.BlockBytes;
	stats->allocatorAllocationBytes = local.Stats.AllocationBytes + nonLocal.Stats.AllocationBytes;
	return true;
}

// ------------------------------------------------------------------------------------ queues and fences

static void __WaitFence( ID3D12Fence *fence, uint64_t value )
{
	// a removed device signals every fence with UINT64_MAX, so this always returns
	if( fence->GetCompletedValue() < value )
		D3D12_WrapResult( fence->SetEventOnCompletion( value, nullptr ) ); // blocks when there is no event
	if( fence->GetCompletedValue() == UINT64_MAX )
		D3D12_WrapResult( DXGI_ERROR_DEVICE_REMOVED );
}

void RI_D3D12_WaitQueueIdle( struct RIDevice_s *dev, struct RIQueue_s *queue )
{
	(void)dev;
	RID3D12Queue_s *q = queue->d3d12.queue;
	if( D3D12_WrapResult( q->queue->Signal( q->idleFence, ++q->idleValue ) ) )
		__WaitFence( q->idleFence, q->idleValue );
}

void RI_D3D12_Submit( struct RIDevice_s *dev, struct RIQueue_s *queue, struct RICmd_s *cmd, struct RITimeline_s *timeline, uint64_t value )
{
	ID3D12CommandQueue *q = queue->d3d12.queue->queue;
	ID3D12CommandList *lists[] = { cmd->d3d12.cmd->list };
	q->ExecuteCommandLists( 1, lists );
	if( timeline )
		D3D12_WrapResult( q->Signal( timeline->d3d12.fence, value ) );
	__DrainMessages( dev->d3d12.device );
}

int RI_D3D12_InitTimeline( struct RIDevice_s *dev, struct RITimeline_s *timeline )
{
	return D3D12_WrapResult( dev->d3d12.device->device->CreateFence( 0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS( &timeline->d3d12.fence ) ) ) ? RI_SUCCESS : RI_FAIL;
}

void RI_D3D12_FreeTimeline( struct RITimeline_s *timeline )
{
	RI_D3D12_Release( timeline->d3d12.fence );
}

uint64_t RI_D3D12_TimelineCompleted( struct RIDevice_s *dev, struct RITimeline_s *timeline )
{
	(void)dev;
	return timeline->d3d12.fence ? timeline->d3d12.fence->GetCompletedValue() : timeline->signalValue;
}

void RI_D3D12_TimelineWait( struct RIDevice_s *dev, struct RITimeline_s *timeline, uint64_t value )
{
	(void)dev;
	if( timeline->d3d12.fence )
		__WaitFence( timeline->d3d12.fence, value );
}

#endif
