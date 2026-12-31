#include "ri_accel.h"

#include "../qcommon/qcommon.h"
#include "stb_ds.h"

#include "ri_conversion.h"
#include "ri_format.h"
#include "ri_mtl.h"
#include "ri_renderer.h"
#include "ri_vk.h"
#include "ri_d3d12.h"

static uint32_t __RI_AccelTriangleNum( const struct RIAccelGeometryDesc_s *geometry )
{
	return ( geometry->indexBuffer ? geometry->indexNum : geometry->vertexNum ) / 3;
}

#if ( DEVICE_IMPL_VULKAN )
static VkBuildAccelerationStructureFlagsKHR __VK_AccelBuildFlags( uint32_t flags )
{
	VkBuildAccelerationStructureFlagsKHR vkFlags = 0;
	if( flags & RI_ACCEL_BUILD_ALLOW_UPDATE )
		vkFlags |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
	if( flags & RI_ACCEL_BUILD_ALLOW_COMPACTION )
		vkFlags |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
	if( flags & RI_ACCEL_BUILD_PREFER_FAST_TRACE )
		vkFlags |= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	if( flags & RI_ACCEL_BUILD_PREFER_FAST_BUILD )
		vkFlags |= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
	if( flags & RI_ACCEL_BUILD_MINIMIZE_MEMORY )
		vkFlags |= VK_BUILD_ACCELERATION_STRUCTURE_LOW_MEMORY_BIT_KHR;
	return vkFlags;
}

static VkAccelerationStructureTypeKHR __VK_AccelType( uint8_t type )
{
	return type == RI_ACCEL_STRUCTURE_TYPE_TOP_LEVEL ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
}

static VkDeviceAddress __VK_BufferAddress( struct RIDevice_s *dev, const struct RIBuffer_s *buffer )
{
	const VkBufferDeviceAddressInfo info = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, buffer->vk.buffer };
	return vkGetBufferDeviceAddress( dev->vk.device, &info );
}

// Without addresses it is enough for a size query, which must not look at the buffers.
static VkAccelerationStructureGeometryKHR __VK_AccelTriangles( struct RIDevice_s *dev, const struct RIAccelGeometryDesc_s *src, bool addresses )
{
	VkAccelerationStructureGeometryKHR geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
	geometry.flags = src->opaque ? VK_GEOMETRY_OPAQUE_BIT_KHR : 0;

	VkAccelerationStructureGeometryTrianglesDataKHR *triangles = &geometry.geometry.triangles;
	triangles->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
	triangles->vertexFormat = RIFormatToVK( src->vertexFormat );
	triangles->vertexStride = src->vertexStride;
	triangles->maxVertex = src->vertexNum ? src->vertexNum - 1 : 0;
	triangles->indexType = !src->indexBuffer ? VK_INDEX_TYPE_NONE_KHR : src->indexType == RI_INDEX_TYPE_16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
	if( addresses ) {
		triangles->vertexData.deviceAddress = __VK_BufferAddress( dev, src->vertexBuffer ) + src->vertexOffset;
		if( src->indexBuffer )
			triangles->indexData.deviceAddress = __VK_BufferAddress( dev, src->indexBuffer ) + src->indexOffset;
	}
	return geometry;
}

static VkAccelerationStructureGeometryKHR __VK_AccelInstances( VkDeviceAddress address )
{
	VkAccelerationStructureGeometryKHR geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
	geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
	geometry.geometry.instances.data.deviceAddress = address;
	return geometry;
}
#endif

#if ( DEVICE_IMPL_MTL )
#define MTL_ACCEL_USAGE_REFIT 0x1             // MTLAccelerationStructureUsageRefit
#define MTL_ACCEL_USAGE_PREFER_FAST_BUILD 0x2 // MTLAccelerationStructureUsagePreferFastBuild
#define MTL_ATTRIBUTE_FORMAT_FLOAT3 30        // MTLAttributeFormatFloat3
#define MTL_INSTANCE_DESCRIPTOR_INDIRECT 3    // MTLAccelerationStructureInstanceDescriptorTypeIndirect, macOS 14

static mtlc_uinteger __MTL_AccelUsage( uint32_t flags )
{
	mtlc_uinteger usage = 0;
	if( flags & RI_ACCEL_BUILD_ALLOW_UPDATE )
		usage |= MTL_ACCEL_USAGE_REFIT;
	if( flags & RI_ACCEL_BUILD_PREFER_FAST_BUILD )
		usage |= MTL_ACCEL_USAGE_PREFER_FAST_BUILD;
	return usage;
}

// The caller releases the descriptor, and wraps the call in an autorelease pool.
static struct mtlc_primitive_acceleration_structure_descriptor __MTL_BlasDescriptor( const struct RIAccelGeometryDesc_s *geometries, uint32_t geometryNum, uint32_t flags, bool buffers )
{
	void **objects = NULL;
	arrsetlen( objects, geometryNum );
	for( uint32_t i = 0; i < geometryNum; i++ ) {
		const struct RIAccelGeometryDesc_s *src = &geometries[i];
		assert( src->vertexFormat == RI_FORMAT_RGB32_SFLOAT );
		struct mtlc_acceleration_structure_triangle_geometry_descriptor geometry = mtlc_acceleration_structure_triangle_geometry_descriptor_init();
		mtlc_acceleration_structure_triangle_geometry_descriptor_set_vertex_stride( geometry, src->vertexStride );
		mtlc_acceleration_structure_triangle_geometry_descriptor_set_vertex_format( geometry, MTL_ATTRIBUTE_FORMAT_FLOAT3 );
		if( src->indexBuffer )
			mtlc_acceleration_structure_triangle_geometry_descriptor_set_index_type( geometry, src->indexType == RI_INDEX_TYPE_16 ? MTLC_INDEX_TYPE_UINT16 : MTLC_INDEX_TYPE_UINT32 );
		if( buffers ) {
			mtlc_acceleration_structure_triangle_geometry_descriptor_set_vertex_buffer( geometry, src->vertexBuffer->mtl.buffer );
			mtlc_acceleration_structure_triangle_geometry_descriptor_set_vertex_buffer_offset( geometry, src->vertexOffset );
			if( src->indexBuffer ) {
				mtlc_acceleration_structure_triangle_geometry_descriptor_set_index_buffer( geometry, src->indexBuffer->mtl.buffer );
				mtlc_acceleration_structure_triangle_geometry_descriptor_set_index_buffer_offset( geometry, src->indexOffset );
			}
		}
		mtlc_acceleration_structure_triangle_geometry_descriptor_set_triangle_count( geometry, __RI_AccelTriangleNum( src ) );
		mtlc_acceleration_structure_triangle_geometry_descriptor_set_opaque( geometry, src->opaque );
		objects[i] = geometry.obj;
	}

	struct mtlc_primitive_acceleration_structure_descriptor desc = mtlc_primitive_acceleration_structure_descriptor_init();
	mtlc_primitive_acceleration_structure_descriptor_set_geometry_descriptors( desc, ns_array_with_objects( (const void *)objects, geometryNum ) );
	mtlc_primitive_acceleration_structure_descriptor_set_usage( desc, __MTL_AccelUsage( flags ) );
	for( uint32_t i = 0; i < geometryNum; i++ ) // the array holds its own references
		mtlc_acceleration_structure_triangle_geometry_descriptor_release( mtlc_acceleration_structure_triangle_geometry_descriptor_from_id( objects[i] ) );
	arrfree( objects );
	return desc;
}

static struct mtlc_instance_acceleration_structure_descriptor __MTL_TlasDescriptor( const struct RIBuffer_s *buffer, uint64_t offset, uint32_t instanceNum, uint32_t flags )
{
	struct mtlc_instance_acceleration_structure_descriptor desc = mtlc_instance_acceleration_structure_descriptor_init();
	mtlc_instance_acceleration_structure_descriptor_set_instance_descriptor_type( desc, MTL_INSTANCE_DESCRIPTOR_INDIRECT );
	mtlc_instance_acceleration_structure_descriptor_set_instance_descriptor_stride( desc, RIAccelInstanceRecordSize() );
	if( buffer ) {
		mtlc_instance_acceleration_structure_descriptor_set_instance_descriptor_buffer( desc, buffer->mtl.buffer );
		mtlc_instance_acceleration_structure_descriptor_set_instance_descriptor_buffer_offset( desc, offset );
	}
	mtlc_instance_acceleration_structure_descriptor_set_instance_count( desc, instanceNum );
	mtlc_instance_acceleration_structure_descriptor_set_usage( desc, __MTL_AccelUsage( flags ) );
	return desc;
}
#endif

bool RIGetAccelStructureSizes( struct RIDevice_s *dev, const struct RIAccelStructureDesc_s *desc, struct RIAccelSizes_s *sizes )
{
	memset( sizes, 0, sizeof( *sizes ) );
	if( !dev->accelStructures )
		return false;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VkAccelerationStructureGeometryKHR *geometries = NULL;
		uint32_t *primitiveNums = NULL;
		if( desc->type == RI_ACCEL_STRUCTURE_TYPE_TOP_LEVEL ) {
			arrput( geometries, __VK_AccelInstances( 0 ) );
			arrput( primitiveNums, desc->instanceNum );
		} else {
			for( uint32_t i = 0; i < desc->geometryNum; i++ ) {
				arrput( geometries, __VK_AccelTriangles( dev, &desc->geometries[i], false ) );
				arrput( primitiveNums, __RI_AccelTriangleNum( &desc->geometries[i] ) );
			}
		}
		VkAccelerationStructureBuildGeometryInfoKHR buildInfo = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		buildInfo.type = __VK_AccelType( desc->type );
		buildInfo.flags = __VK_AccelBuildFlags( desc->flags );
		buildInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		buildInfo.geometryCount = (uint32_t)arrlen( geometries );
		buildInfo.pGeometries = geometries;
		VkAccelerationStructureBuildSizesInfoKHR vkSizes = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
		vkGetAccelerationStructureBuildSizesKHR( dev->vk.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &buildInfo, primitiveNums, &vkSizes );
		sizes->storage = vkSizes.accelerationStructureSize;
		sizes->buildScratch = vkSizes.buildScratchSize;
		sizes->updateScratch = vkSizes.updateScratchSize;
		arrfree( geometries );
		arrfree( primitiveNums );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		void *pool = objc_autoreleasePoolPush();
		struct mtlc_acceleration_structure_sizes mtlSizes;
		if( desc->type == RI_ACCEL_STRUCTURE_TYPE_TOP_LEVEL ) {
			struct mtlc_instance_acceleration_structure_descriptor mtlDesc = __MTL_TlasDescriptor( NULL, 0, desc->instanceNum, desc->flags );
			mtlSizes = mtlc_device_acceleration_structure_sizes_with_descriptor( dev->mtl.device, mtlDesc.obj );
			mtlc_instance_acceleration_structure_descriptor_release( mtlDesc );
		} else {
			struct mtlc_primitive_acceleration_structure_descriptor mtlDesc = __MTL_BlasDescriptor( desc->geometries, desc->geometryNum, desc->flags, false );
			mtlSizes = mtlc_device_acceleration_structure_sizes_with_descriptor( dev->mtl.device, mtlDesc.obj );
			mtlc_primitive_acceleration_structure_descriptor_release( mtlDesc );
		}
		sizes->storage = mtlSizes.acceleration_structure_size;
		sizes->buildScratch = mtlSizes.build_scratch_buffer_size;
		sizes->updateScratch = mtlSizes.refit_scratch_buffer_size;
		objc_autoreleasePoolPop( pool );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_GetAccelStructureSizes( dev, desc, sizes );
	}
#endif
	return sizes->storage > 0;
}

int InitRIAccelStructure( struct RIDevice_s *dev, uint8_t type, uint32_t flags, uint64_t storageSize, struct RIAccelStructure_s *as )
{
	memset( as, 0, sizeof( *as ) );
	if( !dev->accelStructures || storageSize == 0 )
		return RI_FAIL;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		const struct RIBufferDesc_s storageDesc = { .size = storageSize, .usage = RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE, .memoryLocation = RI_MEMORY_DEVICE };
		if( InitRIBuffer( dev, &storageDesc, &as->vk.storage ) != RI_SUCCESS )
			return RI_FAIL;
		VkAccelerationStructureCreateInfoKHR createInfo = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
		createInfo.buffer = as->vk.storage.vk.buffer;
		createInfo.size = storageSize;
		createInfo.type = __VK_AccelType( type );
		if( !VK_WrapResult( vkCreateAccelerationStructureKHR( dev->vk.device, &createInfo, NULL, &as->vk.handle ) ) ) {
			FreeRIBuffer( dev, &as->vk.storage );
			memset( as, 0, sizeof( *as ) );
			return RI_FAIL;
		}
		const VkAccelerationStructureDeviceAddressInfoKHR addressInfo = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, NULL, as->vk.handle };
		as->vk.deviceAddress = vkGetAccelerationStructureDeviceAddressKHR( dev->vk.device, &addressInfo );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		as->mtl.structure = mtlc_device_new_acceleration_structure_with_size( dev->mtl.device, storageSize );
		if( mtlc_acceleration_structure_is_nil( as->mtl.structure ) )
			return RI_FAIL;
		as->mtl.resourceId = mtlc_acceleration_structure_gpu_resource_id( as->mtl.structure ).impl;
		arrput( dev->mtl.accelStructures, as->mtl.structure.obj );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		const struct RIBufferDesc_s storageDesc = { .size = storageSize, .usage = RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE, .memoryLocation = RI_MEMORY_DEVICE };
		if( InitRIBuffer( dev, &storageDesc, &as->d3d12.storage ) != RI_SUCCESS )
			return RI_FAIL;
	}
#endif
	as->cookie = hash_random();
	as->type = type;
	as->flags = flags;
	return RI_SUCCESS;
}

void FreeRIAccelStructure( struct RIDevice_s *dev, struct RIAccelStructure_s *as )
{
	if( as->cookie == 0 )
		return;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		vkDestroyAccelerationStructureKHR( dev->vk.device, as->vk.handle, NULL );
		FreeRIBuffer( dev, &as->vk.storage );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		for( ptrdiff_t i = 0; i < arrlen( dev->mtl.accelStructures ); i++ ) {
			if( dev->mtl.accelStructures[i] == as->mtl.structure.obj ) {
				arrdelswap( dev->mtl.accelStructures, i );
				break;
			}
		}
		mtlc_acceleration_structure_release( as->mtl.structure );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		FreeRIBuffer( dev, &as->d3d12.storage );
	}
#endif
	memset( as, 0, sizeof( *as ) );
}

uint32_t RIAccelInstanceRecordSize( void )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) )
		return sizeof( VkAccelerationStructureInstanceKHR );
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) )
		return sizeof( struct mtlc_indirect_instance_descriptor );
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		return RI_D3D12_AccelInstanceRecordSize();
	}
#endif
	return 0;
}

void RIWriteAccelInstances( void *dst, const struct RIAccelInstance_s *instances, uint32_t instanceNum )
{
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VkAccelerationStructureInstanceKHR *records = dst;
		for( uint32_t i = 0; i < instanceNum; i++ ) {
			const struct RIAccelInstance_s *src = &instances[i];
			// built on the stack: the destination is usually write-combined and bitfields read back
			VkAccelerationStructureInstanceKHR record = { 0 };
			memcpy( record.transform.matrix, src->transform, sizeof( src->transform ) );
			record.instanceCustomIndex = src->customIndex & 0xFFFFFF;
			record.mask = src->mask;
			record.flags = src->flags;
			record.accelerationStructureReference = src->blas->vk.deviceAddress;
			memcpy( &records[i], &record, sizeof( record ) );
		}
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		struct mtlc_indirect_instance_descriptor *records = dst;
		for( uint32_t i = 0; i < instanceNum; i++ ) {
			const struct RIAccelInstance_s *src = &instances[i];
			struct mtlc_indirect_instance_descriptor record = { 0 };
			for( int column = 0; column < 4; column++ ) {
				for( int row = 0; row < 3; row++ )
					record.transformation_matrix[column][row] = src->transform[row][column];
			}
			record.options = src->flags; // same bits as MTLAccelerationStructureInstanceOptions
			record.mask = src->mask;
			record.user_id = src->customIndex & 0xFFFFFF;
			record.acceleration_structure_id.impl = src->blas->mtl.resourceId;
			memcpy( &records[i], &record, sizeof( record ) );
		}
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_WriteAccelInstances( dst, instances, instanceNum );
	}
#endif
}

void RICmdBuildAccelStructure( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIAccelBuildDesc_s *desc )
{
	assert( !desc->updateSrc || ( desc->updateSrc->flags & RI_ACCEL_BUILD_ALLOW_UPDATE ) );
	const bool topLevel = desc->dst->type == RI_ACCEL_STRUCTURE_TYPE_TOP_LEVEL;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VkAccelerationStructureGeometryKHR *geometries = NULL;
		VkAccelerationStructureBuildRangeInfoKHR *ranges = NULL;
		if( topLevel ) {
			arrput( geometries, __VK_AccelInstances( __VK_BufferAddress( dev, desc->instanceBuffer ) + desc->instanceOffset ) );
			arrput( ranges, ( (VkAccelerationStructureBuildRangeInfoKHR){ .primitiveCount = desc->instanceNum } ) );
		} else {
			for( uint32_t i = 0; i < desc->geometryNum; i++ ) {
				arrput( geometries, __VK_AccelTriangles( dev, &desc->geometries[i], true ) );
				arrput( ranges, ( (VkAccelerationStructureBuildRangeInfoKHR){ .primitiveCount = __RI_AccelTriangleNum( &desc->geometries[i] ) } ) );
			}
		}
		VkAccelerationStructureBuildGeometryInfoKHR buildInfo = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		buildInfo.type = __VK_AccelType( desc->dst->type );
		buildInfo.flags = __VK_AccelBuildFlags( desc->dst->flags );
		buildInfo.mode = desc->updateSrc ? VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR : VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		buildInfo.srcAccelerationStructure = desc->updateSrc ? desc->updateSrc->vk.handle : VK_NULL_HANDLE;
		buildInfo.dstAccelerationStructure = desc->dst->vk.handle;
		buildInfo.geometryCount = (uint32_t)arrlen( geometries );
		buildInfo.pGeometries = geometries;
		buildInfo.scratchData.deviceAddress = __VK_BufferAddress( dev, desc->scratchBuffer ) + desc->scratchOffset;
		assert( buildInfo.scratchData.deviceAddress % dev->physicalAdapter.scratchBufferOffsetAlignment == 0 );
		const VkAccelerationStructureBuildRangeInfoKHR *pRanges = ranges;
		vkCmdBuildAccelerationStructuresKHR( cmd->vk.cmd, 1, &buildInfo, &pRanges );
		arrfree( geometries );
		arrfree( ranges );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		void *pool = objc_autoreleasePoolPush();
		struct mtlc_acceleration_structure_command_encoder encoder = mtlc_command_buffer_acceleration_structure_command_encoder( cmd->mtl.cmd );
		struct mtlc_primitive_acceleration_structure_descriptor blasDesc = mtlc_primitive_acceleration_structure_descriptor_from_id( NULL );
		struct mtlc_instance_acceleration_structure_descriptor tlasDesc = mtlc_instance_acceleration_structure_descriptor_from_id( NULL );
		if( topLevel ) {
			// instances name their bottom levels by id, which Metal neither tracks nor makes resident by itself
			if( arrlen( dev->mtl.accelStructures ) > 0 )
				mtlc_acceleration_structure_command_encoder_use_resources( encoder, (const void *)dev->mtl.accelStructures, arrlen( dev->mtl.accelStructures ), MTLC_RESOURCE_USAGE_READ );
			tlasDesc = __MTL_TlasDescriptor( desc->instanceBuffer, desc->instanceOffset, desc->instanceNum, desc->dst->flags );
		} else {
			blasDesc = __MTL_BlasDescriptor( desc->geometries, desc->geometryNum, desc->dst->flags, true );
		}
		void *mtlDesc = topLevel ? tlasDesc.obj : blasDesc.obj;
		if( desc->updateSrc )
			mtlc_acceleration_structure_command_encoder_refit( encoder, desc->updateSrc->mtl.structure, mtlDesc, desc->dst->mtl.structure, desc->scratchBuffer->mtl.buffer, desc->scratchOffset );
		else
			mtlc_acceleration_structure_command_encoder_build( encoder, desc->dst->mtl.structure, mtlDesc, desc->scratchBuffer->mtl.buffer, desc->scratchOffset );
		mtlc_acceleration_structure_command_encoder_end_encoding( encoder );
		if( topLevel )
			mtlc_instance_acceleration_structure_descriptor_release( tlasDesc );
		else
			mtlc_primitive_acceleration_structure_descriptor_release( blasDesc );
		objc_autoreleasePoolPop( pool );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdBuildAccelStructure( cmd, desc );
	}
#endif
}

void RICmdCompactAccelStructure( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIAccelStructure_s *dst, const struct RIAccelStructure_s *src )
{
	(void)dev;
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		VkCopyAccelerationStructureInfoKHR info = { VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR };
		info.src = src->vk.handle;
		info.dst = dst->vk.handle;
		info.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
		vkCmdCopyAccelerationStructureKHR( cmd->vk.cmd, &info );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_CmdCompactAccelStructure( cmd, dst, src );
	}
#endif
}
