#include "../../qcommon/qcommon.h"
#include "../ri_pipeline_desc.h"
#include "utest.h"

#define ARRAY_LEN( a ) ( sizeof( a ) / sizeof( ( a )[0] ) )

// Every section populated, so the mutations below start from something that isn't all defaults.
static struct RIGraphicsPipelineDesc_s Populated( void )
{
	struct RIGraphicsPipelineDesc_s d = { 0 };
	d.bindingCount = 1;
	d.bindings[0].stride = 32;
	d.attributeCount = 2;
	d.attributes[0] = (struct RIVertexAttributeDesc_s){ .location = 0, .format = 5, .offset = 0 };
	d.attributes[1] = (struct RIVertexAttributeDesc_s){ .location = 1, .format = 6, .offset = 12 };
	d.topology = RI_TOPOLOGY_TRIANGLE_LIST;
	d.cullMode = RI_CULL_MODE_BACK;
	d.depthBiasEnable = true;
	d.depthBiasConstant = 1.0f;
	d.depthCompare = RI_COMPARE_LESS_EQUAL;
	d.depthWrite = true;
	d.blendEnable = true;
	d.srcColor = d.srcAlpha = RI_BLEND_SRC_ALPHA;
	d.dstColor = d.dstAlpha = RI_BLEND_ONE_MINUS_SRC_ALPHA;
	d.colorWriteMask = RI_COLOR_WRITE_RGBA;
	d.colorCount = 1;
	d.colorFormats[0] = 10;
	d.depthFormat = 20;
	return d;
}

static hash_t Hash( struct RIGraphicsPipelineDesc_s d )
{
	RINormalizeGraphicsPipelineDesc( &d );
	return RIHashGraphicsPipelineDesc( HASH_INITIAL_VALUE, &d );
}

UTEST( ri_pipeline_desc, equal_descs_hash_equal )
{
	EXPECT_TRUE( Hash( Populated() ) == Hash( Populated() ) );
}

// A field the hash skips is a pair of different pipelines sharing one cache slot, which renders with the
// wrong state and no error, so each field gets its own mutation. All results must differ from each other.
UTEST( ri_pipeline_desc, every_field_changes_the_hash )
{
	hash_t hashes[32];
	size_t num = 0;
	struct RIGraphicsPipelineDesc_s d;
	hashes[num++] = Hash( Populated() );
#define MUTATE( expr ) d = Populated(); d.expr; hashes[num++] = Hash( d )
	MUTATE( bindings[0].stride = 24 );
	MUTATE( bindings[0].binding = 3 );
	MUTATE( bindingCount = 0 );
	MUTATE( attributes[1].offset = 16 );
	MUTATE( attributes[1].format = 7 );
	MUTATE( attributes[1].location = 2 );
	MUTATE( attributes[1].binding = 1 );
	MUTATE( attributeCount = 1 );
	MUTATE( topology = RI_TOPOLOGY_LINE_LIST );
	MUTATE( cullMode = RI_CULL_MODE_FRONT );
	MUTATE( frontFaceCW = true );
	MUTATE( depthBiasEnable = false );
	MUTATE( depthBiasConstant = 2.0f );
	MUTATE( depthBiasClamp = 2.0f );
	MUTATE( depthBiasSlope = 2.0f );
	MUTATE( depthCompare = RI_COMPARE_GREATER );
	MUTATE( depthWrite = false );
	MUTATE( blendEnable = false );
	MUTATE( srcColor = RI_BLEND_ONE );
	MUTATE( dstColor = RI_BLEND_ONE );
	MUTATE( srcAlpha = RI_BLEND_ONE );
	MUTATE( dstAlpha = RI_BLEND_ONE );
	MUTATE( colorWriteMask = RI_COLOR_WRITE_RGB );
	MUTATE( colorCount = 0 );
	MUTATE( colorFormats[0] = 11 );
	MUTATE( depthFormat = 21 );
#undef MUTATE
	ASSERT_TRUE( num <= ARRAY_LEN( hashes ) );
	for( size_t i = 0; i < num; i++ ) {
		for( size_t j = i + 1; j < num; j++ )
			EXPECT_TRUE( hashes[i] != hashes[j] );
	}
}

UTEST( ri_pipeline_desc, write_mask_counts_without_blending )
{
	struct RIGraphicsPipelineDesc_s a = Populated(), b;
	a.blendEnable = false;
	b = a;
	b.colorWriteMask = RI_COLOR_WRITE_NONE;
	EXPECT_TRUE( Hash( a ) != Hash( b ) );
}

UTEST( ri_pipeline_desc, ignored_state_does_not_split_the_cache )
{
	struct RIGraphicsPipelineDesc_s a = Populated(), b;
	a.blendEnable = false;
	a.depthBiasEnable = false;
	b = a;
	b.srcColor = b.srcAlpha = RI_BLEND_ZERO;
	b.dstColor = b.dstAlpha = RI_BLEND_ONE;
	b.depthBiasClamp = 9.0f;
	EXPECT_TRUE( Hash( a ) == Hash( b ) );
}

UTEST( ri_pipeline_desc, unused_array_tail_is_ignored )
{
	struct RIGraphicsPipelineDesc_s d = Populated();
	d.colorFormats[1] = 99;
	d.bindings[4].stride = 999;
	d.attributes[7].offset = 64;
	EXPECT_TRUE( Hash( Populated() ) == Hash( d ) );
}

// Program slots are picked with the low bits; topology and cull mode are packed high in their word.
UTEST( ri_pipeline_desc, high_packed_fields_reach_the_low_bits )
{
	struct RIGraphicsPipelineDesc_s a = Populated(), b = Populated(), c = Populated();
	b.topology = RI_TOPOLOGY_LINE_LIST;
	c.cullMode = RI_CULL_MODE_FRONT;
	EXPECT_TRUE( ( Hash( a ) & 0xfff ) != ( Hash( b ) & 0xfff ) );
	EXPECT_TRUE( ( Hash( a ) & 0xfff ) != ( Hash( c ) & 0xfff ) );
}

UTEST_MAIN();
