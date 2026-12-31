#ifndef RI_PIPELINE_DESC_H
#define RI_PIPELINE_DESC_H

// Backend-neutral description of a graphics pipeline, plus its hash. Flat and copyable: fixed-capacity
// arrays, no pointers and no backend types, so it can be stored, compared and hashed on its own. Only
// state the renderer uses is modelled; viewport and scissor are absent because they are always dynamic.

#include "ri_pipeline.h"

#define RI_MAX_COLOR_ATTACHMENTS 8
#define RI_MAX_VERTEX_ATTRIBUTES 32
#define RI_MAX_VERTEX_BINDINGS 16

struct RIVertexBindingDesc_s {
	uint16_t binding;
	uint16_t stride; // 0 => every vertex reads the same constant
};

struct RIVertexAttributeDesc_s {
	uint16_t location;
	uint16_t binding;
	uint32_t format; // RI_Format_e
	uint32_t offset;
};

struct RIGraphicsPipelineDesc_s {
	uint32_t bindingCount;
	struct RIVertexBindingDesc_s bindings[RI_MAX_VERTEX_BINDINGS];
	uint32_t attributeCount;
	struct RIVertexAttributeDesc_s attributes[RI_MAX_VERTEX_ATTRIBUTES];

	uint8_t topology; // RITopology_e

	uint8_t cullMode; // RICullMode_e
	bool frontFaceCW;
	bool depthBiasEnable;
	float depthBiasConstant;
	float depthBiasClamp;
	float depthBiasSlope;

	uint8_t depthCompare; // RICompareFunc_e; RI_COMPARE_NONE disables the test
	bool depthWrite;

	// one blend state, shared by every color attachment
	bool blendEnable;
	uint8_t srcColor, dstColor; // RIBlendFactor_e
	uint8_t srcAlpha, dstAlpha; // RIBlendFactor_e
	uint8_t colorWriteMask;     // RIColorWriteMask_e; applies with blending off too

	uint32_t colorCount;
	uint32_t colorFormats[RI_MAX_COLOR_ATTACHMENTS]; // RI_Format_e
	uint32_t depthFormat;                            // RI_Format_e, RI_FORMAT_UNKNOWN => no depth
};

// Clears state the hardware ignores (blend factors with blending off, bias values with bias off), so that
// descriptions which build the same pipeline also hash the same.
void RINormalizeGraphicsPipelineDesc( struct RIGraphicsPipelineDesc_s *desc );

// Hashes fields, not bytes: padding and the unused tail of each array don't take part.
hash_t RIHashGraphicsPipelineDesc( hash_t seed, const struct RIGraphicsPipelineDesc_s *desc );

#endif
