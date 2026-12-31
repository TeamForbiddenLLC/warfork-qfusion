// D3D12 backend: acceleration structures. There is no object for one, it is a range of a buffer.
#include "ri_d3d12_local.h"

#if ( DEVICE_IMPL_D3D12 )

static D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS __BuildFlags( uint32_t flags )
{
	D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS out = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_NONE;
	if( flags & RI_ACCEL_BUILD_ALLOW_UPDATE )
		out |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
	if( flags & RI_ACCEL_BUILD_ALLOW_COMPACTION )
		out |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
	if( flags & RI_ACCEL_BUILD_PREFER_FAST_TRACE )
		out |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
	if( flags & RI_ACCEL_BUILD_PREFER_FAST_BUILD )
		out |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
	if( flags & RI_ACCEL_BUILD_MINIMIZE_MEMORY )
		out |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_MINIMIZE_MEMORY;
	return out;
}

static std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> __Geometries( const struct RIAccelGeometryDesc_s *geometries, uint32_t num )
{
	std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> out( num );
	for( uint32_t i = 0; i < num; i++ ) {
		const struct RIAccelGeometryDesc_s *src = &geometries[i];
		out[i].Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
		out[i].Flags = src->opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
		D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC *triangles = &out[i].Triangles;
		triangles->VertexFormat = RIFormatToD3D12( src->vertexFormat );
		triangles->VertexCount = src->vertexNum;
		triangles->VertexBuffer.StrideInBytes = src->vertexStride;
		triangles->IndexFormat = DXGI_FORMAT_UNKNOWN;
		if( src->vertexBuffer )
			triangles->VertexBuffer.StartAddress = src->vertexBuffer->d3d12.gpuAddress + src->vertexOffset;
		if( src->indexBuffer ) {
			triangles->IndexFormat = src->indexType == RI_INDEX_TYPE_32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
			triangles->IndexCount = src->indexNum;
			triangles->IndexBuffer = src->indexBuffer->d3d12.gpuAddress + src->indexOffset;
		}
	}
	return out;
}

bool RI_D3D12_GetAccelStructureSizes( struct RIDevice_s *dev, const struct RIAccelStructureDesc_s *desc, struct RIAccelSizes_s *sizes )
{
	std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries;
	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
	inputs.Flags = __BuildFlags( desc->flags );
	inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	if( desc->type == RI_ACCEL_STRUCTURE_TYPE_TOP_LEVEL ) {
		inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
		inputs.NumDescs = std::max( desc->instanceNum, 1u ); // an empty one still takes up space
	} else {
		geometries = __Geometries( desc->geometries, desc->geometryNum );
		inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
		inputs.NumDescs = (UINT)geometries.size();
		inputs.pGeometryDescs = geometries.data();
	}
	D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
	dev->d3d12.device->device5->GetRaytracingAccelerationStructurePrebuildInfo( &inputs, &info );
	sizes->storage = info.ResultDataMaxSizeInBytes;
	sizes->buildScratch = info.ScratchDataSizeInBytes;
	sizes->updateScratch = info.UpdateScratchDataSizeInBytes;
	return sizes->storage > 0;
}

uint32_t RI_D3D12_AccelInstanceRecordSize( void )
{
	return sizeof( D3D12_RAYTRACING_INSTANCE_DESC );
}

void RI_D3D12_WriteAccelInstances( void *dst, const struct RIAccelInstance_s *instances, uint32_t instanceNum )
{
	D3D12_RAYTRACING_INSTANCE_DESC *records = (D3D12_RAYTRACING_INSTANCE_DESC *)dst;
	for( uint32_t i = 0; i < instanceNum; i++ ) {
		const struct RIAccelInstance_s *src = &instances[i];
		// built on the stack: the destination is write-combined and bitfields read back
		D3D12_RAYTRACING_INSTANCE_DESC record = {};
		static_assert( sizeof( record.Transform ) == sizeof( src->transform ), "both are row major 3x4" );
		memcpy( record.Transform, src->transform, sizeof( record.Transform ) );
		record.InstanceID = src->customIndex & 0xFFFFFF;
		record.InstanceMask = src->mask;
		record.Flags = src->flags; // same bits
		record.AccelerationStructure = src->blas->d3d12.storage.d3d12.gpuAddress;
		memcpy( &records[i], &record, sizeof( record ) );
	}
}

void RI_D3D12_CmdBuildAccelStructure( struct RICmd_s *cmd, const struct RIAccelBuildDesc_s *desc )
{
	std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries;
	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
	build.Inputs.Flags = __BuildFlags( desc->dst->flags );
	build.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	if( desc->dst->type == RI_ACCEL_STRUCTURE_TYPE_TOP_LEVEL ) {
		build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
		build.Inputs.NumDescs = desc->instanceNum;
		build.Inputs.InstanceDescs = desc->instanceBuffer->d3d12.gpuAddress + desc->instanceOffset;
	} else {
		geometries = __Geometries( desc->geometries, desc->geometryNum );
		build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
		build.Inputs.NumDescs = (UINT)geometries.size();
		build.Inputs.pGeometryDescs = geometries.data();
	}
	if( desc->updateSrc ) {
		build.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
		build.SourceAccelerationStructureData = desc->updateSrc->d3d12.storage.d3d12.gpuAddress;
	}
	build.DestAccelerationStructureData = desc->dst->d3d12.storage.d3d12.gpuAddress;
	build.ScratchAccelerationStructureData = desc->scratchBuffer->d3d12.gpuAddress + desc->scratchOffset;
	assert( build.ScratchAccelerationStructureData % D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT == 0 );
	cmd->d3d12.cmd->list4->BuildRaytracingAccelerationStructure( &build, 0, nullptr );
}

void RI_D3D12_CmdCompactAccelStructure( struct RICmd_s *cmd, const struct RIAccelStructure_s *dst, const struct RIAccelStructure_s *src )
{
	cmd->d3d12.cmd->list4->CopyRaytracingAccelerationStructure( dst->d3d12.storage.d3d12.gpuAddress, src->d3d12.storage.d3d12.gpuAddress, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT );
}

#endif
