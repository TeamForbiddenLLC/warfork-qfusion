#include "ri_pipeline_desc.h"
#include "ri_format.h"

void RINormalizeGraphicsPipelineDesc( struct RIGraphicsPipelineDesc_s *desc )
{
	if( !desc->blendEnable ) {
		desc->srcColor = desc->srcAlpha = RI_BLEND_ZERO;
		desc->dstColor = desc->dstAlpha = RI_BLEND_ZERO;
	}
	if( !desc->depthBiasEnable ) {
		desc->depthBiasConstant = 0.0f;
		desc->depthBiasClamp = 0.0f;
		desc->depthBiasSlope = 0.0f;
	}
	if( desc->depthFormat == (uint32_t)RI_FORMAT_UNKNOWN ) {
		desc->depthCompare = RI_COMPARE_NONE;
		desc->depthWrite = false;
	}
}

// Runs once per draw, so small fields are packed together rather than hashed one at a time. Every shift
// below leaves the full width of the field under it.
hash_t RIHashGraphicsPipelineDesc( hash_t seed, const struct RIGraphicsPipelineDesc_s *desc )
{
	hash_t hash = seed;

	hash = hash_u32( hash, desc->bindingCount );
	for( uint32_t i = 0; i < desc->bindingCount; i++ )
		hash = hash_u32( hash, (uint32_t)desc->bindings[i].binding << 16 | desc->bindings[i].stride );

	hash = hash_u32( hash, desc->attributeCount );
	for( uint32_t i = 0; i < desc->attributeCount; i++ ) {
		const struct RIVertexAttributeDesc_s *a = &desc->attributes[i];
		hash = hash_u32( hash, (uint32_t)a->location << 16 | a->binding );
		hash = hash_u32( hash, a->format );
		hash = hash_u32( hash, a->offset );
	}

	hash = hash_u32( hash, (uint32_t)desc->topology << 24 | (uint32_t)desc->cullMode << 16 | (uint32_t)desc->depthCompare << 8 | desc->colorWriteMask );
	hash = hash_u32( hash, (uint32_t)desc->frontFaceCW << 3 | (uint32_t)desc->depthBiasEnable << 2 | (uint32_t)desc->depthWrite << 1 | (uint32_t)desc->blendEnable );
	hash = hash_f32( hash, desc->depthBiasConstant );
	hash = hash_f32( hash, desc->depthBiasClamp );
	hash = hash_f32( hash, desc->depthBiasSlope );
	hash = hash_u32( hash, (uint32_t)desc->srcColor << 24 | (uint32_t)desc->dstColor << 16 | (uint32_t)desc->srcAlpha << 8 | desc->dstAlpha );

	hash = hash_u32( hash, desc->colorCount );
	for( uint32_t i = 0; i < desc->colorCount; i++ )
		hash = hash_u32( hash, desc->colorFormats[i] );
	hash = hash_u32( hash, desc->depthFormat );

	// hash_u32 only carries bits upwards, so fields packed high would never reach the low bits a table is
	// indexed by. Fold them back down.
	hash ^= hash >> 32;
	hash *= 0x9E3779B97F4A7C15ull;
	hash ^= hash >> 29;
	return hash;
}
