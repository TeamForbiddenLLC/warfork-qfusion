#ifndef RI_ACCEL_H
#define RI_ACCEL_H

// Acceleration structures for ray queries. Only available when RIDevice_s.accelStructures is set, which takes
// both RIDeviceDesc_s.enableAccelStructures and hardware support.
//
// Every structure owns its memory. Buffers read by a build need RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPT
// and scratch buffers RI_BUFFER_USAGE_SCRATCH. Builds recorded without a barrier between them may overlap, so
// they must not share scratch memory.

#include "ri_types.h"

enum RIAccelBuildBits_e {
	RI_ACCEL_BUILD_NONE = 0,
	RI_ACCEL_BUILD_ALLOW_UPDATE = 0x1,
	RI_ACCEL_BUILD_ALLOW_COMPACTION = 0x2,
	RI_ACCEL_BUILD_PREFER_FAST_TRACE = 0x4,
	RI_ACCEL_BUILD_PREFER_FAST_BUILD = 0x8,
	RI_ACCEL_BUILD_MINIMIZE_MEMORY = 0x10,
};

enum RIAccelInstanceBits_e {
	RI_ACCEL_INSTANCE_NONE = 0,
	RI_ACCEL_INSTANCE_TRIANGLE_CULL_DISABLE = 0x1,
	RI_ACCEL_INSTANCE_TRIANGLE_FLIP_FACING = 0x2,
	RI_ACCEL_INSTANCE_FORCE_OPAQUE = 0x4,
	RI_ACCEL_INSTANCE_FORCE_NON_OPAQUE = 0x8,
};

// Triangle list. Metal takes RI_FORMAT_RGB32_SFLOAT positions only.
struct RIAccelGeometryDesc_s {
	bool opaque;

	const struct RIBuffer_s *vertexBuffer;
	uint64_t vertexOffset;
	uint32_t vertexNum;
	uint32_t vertexStride;
	uint32_t vertexFormat; // RI_Format_e

	const struct RIBuffer_s *indexBuffer; // NULL => not indexed
	uint64_t indexOffset;
	uint32_t indexNum;
	uint8_t indexType; // RIIndexType_e
};

struct RIAccelStructureDesc_s {
	uint8_t type; // RIAccelStructureType_e
	uint32_t flags; // RIAccelBuildBits_e
	// Bottom level only. The buffers aren't read until the build, but the formats and counts size the structure.
	const struct RIAccelGeometryDesc_s *geometries;
	uint32_t geometryNum;
	uint32_t instanceNum; // top level only: the most instances it will be built with
};

struct RIAccelSizes_s {
	uint64_t storage;
	uint64_t buildScratch;
	uint64_t updateScratch;
};

struct RIAccelInstance_s {
	float transform[3][4]; // row major
	uint32_t customIndex; // 24 bits
	uint8_t mask;
	uint8_t flags; // RIAccelInstanceBits_e
	const struct RIAccelStructure_s *blas;
};

struct RIAccelBuildDesc_s {
	struct RIAccelStructure_s *dst;
	// Set to refit instead of building from scratch; may equal dst. Needs RI_ACCEL_BUILD_ALLOW_UPDATE.
	const struct RIAccelStructure_s *updateSrc;

	const struct RIAccelGeometryDesc_s *geometries; // bottom level
	uint32_t geometryNum;

	const struct RIBuffer_s *instanceBuffer; // top level; filled by RIWriteAccelInstances
	uint64_t instanceOffset;
	uint32_t instanceNum;

	const struct RIBuffer_s *scratchBuffer;
	uint64_t scratchOffset; // multiple of RIPhysicalAdapter_s.scratchBufferOffsetAlignment
};

bool RIGetAccelStructureSizes( struct RIDevice_s *dev, const struct RIAccelStructureDesc_s *desc, struct RIAccelSizes_s *sizes );
// storageSize comes from RIGetAccelStructureSizes, or from a compacted size query for a compaction target.
int InitRIAccelStructure( struct RIDevice_s *dev, uint8_t type, uint32_t flags, uint64_t storageSize, struct RIAccelStructure_s *as );
// Immediate; the GPU must be done with it.
void FreeRIAccelStructure( struct RIDevice_s *dev, struct RIAccelStructure_s *as );

// The instance record is backend-defined: size the instance buffer with RIAccelInstanceRecordSize.
uint32_t RIAccelInstanceRecordSize( void );
void RIWriteAccelInstances( void *dst, const struct RIAccelInstance_s *instances, uint32_t instanceNum );

// Outside a render pass. Whether it builds a bottom or a top level follows from dst.
void RICmdBuildAccelStructure( struct RIDevice_s *dev, struct RICmd_s *cmd, const struct RIAccelBuildDesc_s *desc );
// Not on Metal, where pools for the compacted size can't be created.
void RICmdCompactAccelStructure( struct RIDevice_s *dev, struct RICmd_s *cmd, struct RIAccelStructure_s *dst, const struct RIAccelStructure_s *src );

#endif
