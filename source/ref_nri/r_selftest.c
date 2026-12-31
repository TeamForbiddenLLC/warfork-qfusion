// "ri_selftest": exercises the parts of the RI layer that the renderer itself doesn't use, against results
// that are known in advance. A developer command; run it with a validation layer on.
//
// Everything is counted with occlusion queries on a 64x64 target, so a wrong result shows up as a wrong
// number of pixels.

#include "r_local.h"

#include "ri_accel.h"
#include "ri_format.h"
#include "ri_mtl.h"
#include "ri_d3d12.h"
#include "ri_query.h"
#include "ri_renderer.h"
#include "ri_vk.h"

#if ( DEVICE_IMPL_VULKAN )
#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>
#endif

#define SELFTEST_SIZE 64

struct selftest_s {
	struct RIPool_s pool;
	struct RICmd_s cmd;
	struct RITexture_s target;
	struct RITextureView_s targetView;
	uint32_t failures;
};

static void __Selftest_Check( struct selftest_s *test, const char *name, uint64_t expected, uint64_t actual )
{
	const bool pass = expected == actual;
	Com_Printf( "%s%s^7: %s, expected %llu, got %llu\n", pass ? S_COLOR_GREEN : S_COLOR_RED, pass ? "PASS" : "FAIL", name, (unsigned long long)expected, (unsigned long long)actual );
	if( !pass )
		test->failures++;
}

static void __Selftest_Fail( struct selftest_s *test, const char *what )
{
	Com_Printf( S_COLOR_RED "FAIL^7: %s\n", what );
	test->failures++;
}

static void __Selftest_Begin( struct selftest_s *test )
{
	ResetRIPool( &rsh.device, &test->pool );
	BeginRICmd( &rsh.device, &test->cmd );
}

// Submits what was recorded and waits for it.
static void __Selftest_Submit( struct selftest_s *test )
{
	struct RIQueue_s *queue = &rsh.device.queues[RI_QUEUE_GRAPHICS];
	EndRICmd( &rsh.device, &test->cmd );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		const VkCommandBufferSubmitInfo cmdInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, NULL, test->cmd.vk.cmd };
		VkSubmitInfo2 submitInfo = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
		submitInfo.commandBufferInfoCount = 1;
		submitInfo.pCommandBufferInfos = &cmdInfo;
		VK_WrapResult( vkQueueSubmit2( queue->vk.queue, 1, &submitInfo, VK_NULL_HANDLE ) );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		mtlc_command_buffer_commit( test->cmd.mtl.cmd );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		RI_D3D12_Submit( &rsh.device, queue, &test->cmd, NULL, 0 );
	}
#endif
	WaitRIQueueIdle( &rsh.device, queue );
}

static void __Selftest_BeginPass( struct selftest_s *test )
{
	const struct RIImageBarrier_s barrier = {
		.texture = &test->target, .before = RI_RESOURCE_STATE_UNDEFINED, .after = RI_RESOURCE_STATE_RENDER_TARGET, .aspect = RI_BARRIER_ASPECT_COLOR };
	RICmdImageBarrier( &rsh.device, &test->cmd, &barrier );
	const struct RIRenderingDesc_s pass = { .width = SELFTEST_SIZE, .height = SELFTEST_SIZE, .colorNum = 1, .colors = { { .view = test->targetView, .clear = true } } };
	RICmdBeginRendering( &rsh.device, &test->cmd, &pass );
	const struct RIViewport_s viewport = { .width = SELFTEST_SIZE, .height = SELFTEST_SIZE, .depthMax = 1.0f };
	const struct RIRect_s scissor = { .width = SELFTEST_SIZE, .height = SELFTEST_SIZE };
	RICmdSetViewport( &rsh.device, &test->cmd, &viewport );
	RICmdSetScissor( &rsh.device, &test->cmd, &scissor );
}

#if ( DEVICE_IMPL_VULKAN )
// One triangle covering the target; uv is 0..1 across it.
static const char *const selftestVertexGLSL =
	"#version 460\n"
	"layout(location = 0) out vec2 uv;\n"
	"void main() {\n"
	"	uv = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);\n"
	"	gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);\n"
	"}\n";

static const char *const selftestFillGLSL =
	"#version 460\n"
	"layout(location = 0) out vec4 color;\n"
	"void main() { color = vec4(1.0); }\n";

// Keeps the pixels whose ray hits instance 7.
static const char *const selftestTraceGLSL =
	"#version 460\n"
	"#extension GL_EXT_ray_query : require\n"
	"layout(set = 0, binding = 0) uniform accelerationStructureEXT scene;\n"
	"layout(location = 0) in vec2 uv;\n"
	"layout(location = 0) out vec4 color;\n"
	"void main() {\n"
	"	rayQueryEXT query;\n"
	"	rayQueryInitializeEXT(query, scene, gl_RayFlagsOpaqueEXT, 0xFF, vec3(uv, -1.0), 0.0, vec3(0.0, 0.0, 1.0), 10.0);\n"
	"	while (rayQueryProceedEXT(query)) {}\n"
	"	if (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionTriangleEXT) discard;\n"
	"	if (rayQueryGetIntersectionInstanceCustomIndexEXT(query, true) != 7) discard;\n"
	"	color = vec4(1.0);\n"
	"}\n";

// Returns R_Malloc'ed SPIR-V, or NULL.
static void *__Selftest_CompileGLSL( const char *source, glslang_stage_t stage, size_t *size )
{
	const glslang_input_t input = { .language = GLSLANG_SOURCE_GLSL,
									.stage = stage,
									.client = GLSLANG_CLIENT_VULKAN,
									.client_version = GLSLANG_TARGET_VULKAN_1_2,
									.target_language = GLSLANG_TARGET_SPV,
									.target_language_version = GLSLANG_TARGET_SPV_1_5,
									.code = source,
									.default_version = 460,
									.default_profile = GLSLANG_CORE_PROFILE,
									.messages = GLSLANG_MSG_DEFAULT_BIT,
									.resource = glslang_default_resource() };
	void *spirv = NULL;
	glslang_shader_t *shader = glslang_shader_create( &input );
	glslang_program_t *program = glslang_program_create();
	if( !glslang_shader_preprocess( shader, &input ) || !glslang_shader_parse( shader, &input ) ) {
		Com_Printf( S_COLOR_YELLOW "%s\n", glslang_shader_get_info_log( shader ) );
	} else {
		glslang_program_add_shader( program, shader );
		if( !glslang_program_link( program, GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT ) ) {
			Com_Printf( S_COLOR_YELLOW "%s\n", glslang_program_get_info_log( program ) );
		} else {
			glslang_program_SPIRV_generate( program, stage );
			*size = glslang_program_SPIRV_get_size( program ) * sizeof( uint32_t );
			spirv = R_Malloc( *size );
			glslang_program_SPIRV_get( program, spirv );
		}
	}
	glslang_program_delete( program );
	glslang_shader_delete( shader );
	return spirv;
}

static bool __Selftest_InitVkPipeline( const char *fragment, VkPipelineLayout layout, const struct RIGraphicsPipelineDesc_s *desc, struct RIPipeline_s *pipeline )
{
	struct RIGraphicsPipelineInit_s init = { .desc = desc, .name = "ri_selftest" };
	void *vs = __Selftest_CompileGLSL( selftestVertexGLSL, GLSLANG_STAGE_VERTEX, &init.vk.vertexSpirvSize );
	void *fs = __Selftest_CompileGLSL( fragment, GLSLANG_STAGE_FRAGMENT, &init.vk.fragmentSpirvSize );
	bool result = false;
	if( vs && fs ) {
		init.vk.layout = layout;
		init.vk.vertexSpirv = vs;
		init.vk.fragmentSpirv = fs;
		result = InitRIGraphicsPipeline( &rsh.device, &init, pipeline ) == RI_SUCCESS;
	}
	if( vs )
		R_Free( vs );
	if( fs )
		R_Free( fs );
	return result;
}
#endif

#if ( DEVICE_IMPL_MTL )
static const char *const selftestMSL =
	"#include <metal_stdlib>\n"
	"using namespace metal;\n"
	"vertex float4 vs(uint id [[vertex_id]]) { return float4(float2((id << 1) & 2, id & 2) * 2.0 - 1.0, 0.0, 1.0); }\n"
	"fragment float4 fs() { return float4(1.0); }\n";
#endif

#if ( DEVICE_IMPL_D3D12 )
static const char *const selftestVertexHLSL =
	"float4 main( uint id : SV_VertexID ) : SV_Position { return float4( float2( ( id << 1 ) & 2, id & 2 ) * 2.0 - 1.0, 0.0, 1.0 ); }\n";
static const char *const selftestFillHLSL = "float4 main() : SV_Target { return 1.0; }\n";
#endif

static const struct RIGraphicsPipelineDesc_s selftestPipelineDesc = {
	.topology = RI_TOPOLOGY_TRIANGLE_LIST,
	.colorWriteMask = RI_COLOR_WRITE_RGBA,
	.colorCount = 1,
	.colorFormats = { RI_FORMAT_RGBA8_UNORM },
};

static void __Selftest_Queries( struct selftest_s *test )
{
	struct RIQueryPool_s queries = { 0 };
	struct RIPipeline_s pipeline = { 0 };
#if ( DEVICE_IMPL_D3D12 )
	struct ID3D12RootSignature *rootSignature = NULL;
#endif
	bool ready = InitRIQueryPool( &rsh.device, RI_QUERY_TYPE_OCCLUSION, 3, &queries ) == RI_SUCCESS;
#if ( DEVICE_IMPL_VULKAN )
	VkPipelineLayout layout = VK_NULL_HANDLE;
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) ) {
		const VkPipelineLayoutCreateInfo layoutInfo = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
		ready = ready && VK_WrapResult( vkCreatePipelineLayout( rsh.device.vk.device, &layoutInfo, NULL, &layout ) );
		ready = ready && __Selftest_InitVkPipeline( selftestFillGLSL, layout, &selftestPipelineDesc, &pipeline );
	}
#endif
#if ( DEVICE_IMPL_MTL )
	if( RIIsTargetSelected( RI_DEVICE_API_MTL ) ) {
		struct ns_error err = ns_error_from_id( NULL );
		struct mtlc_library library = mtlc_device_new_library_with_source( rsh.device.mtl.device, ns_string_from_utf8( selftestMSL ), mtlc_compile_options_from_id( NULL ), &err );
		ready = ready && MTL_WrapError( err ) && !mtlc_library_is_nil( library );
		if( ready ) {
			struct RIGraphicsPipelineInit_s init = { .desc = &selftestPipelineDesc, .name = "ri_selftest" };
			init.mtl.vertexFn = mtlc_library_new_function( library, ns_string_from_utf8( "vs" ) );
			init.mtl.fragmentFn = mtlc_library_new_function( library, ns_string_from_utf8( "fs" ) );
			ready = InitRIGraphicsPipeline( &rsh.device, &init, &pipeline ) == RI_SUCCESS;
			mtlc_function_release( init.mtl.vertexFn );
			mtlc_function_release( init.mtl.fragmentFn );
		}
		if( !mtlc_library_is_nil( library ) )
			mtlc_library_release( library );
	}
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) ) {
		const struct RID3D12RootSignatureDesc_s rootDesc = { .name = "ri_selftest" };
		struct RID3D12RootLayout_s rootLayout;
		struct RIGraphicsPipelineInit_s init = { .desc = &selftestPipelineDesc, .name = "ri_selftest" };
		void *vs = NULL, *ps = NULL;
		rootSignature = RI_D3D12_CreateRootSignature( &rsh.device, &rootDesc, &rootLayout );
		ready = ready && rootSignature && RI_D3D12_CompileHLSL( selftestVertexHLSL, "ri_selftest", "vs_5_1", &vs, &init.d3d12.vertexCodeSize ) &&
				RI_D3D12_CompileHLSL( selftestFillHLSL, "ri_selftest", "ps_5_1", &ps, &init.d3d12.fragmentCodeSize );
		if( ready ) {
			init.d3d12.rootSignature = rootSignature;
			init.d3d12.vertexCode = vs;
			init.d3d12.fragmentCode = ps;
			ready = InitRIGraphicsPipeline( &rsh.device, &init, &pipeline ) == RI_SUCCESS;
		}
		free( vs );
		free( ps );
	}
#endif

	if( !ready ) {
		__Selftest_Fail( test, "could not set up the occlusion query test" );
	} else {
		const struct RIRect_s small = { .x = 5, .y = 9, .width = 10, .height = 10 };
		__Selftest_Begin( test );
		RICmdResetQueryPool( &rsh.device, &test->cmd, &queries, 0, 3 );
		__Selftest_BeginPass( test );
		RICmdBindPipeline( &rsh.device, &test->cmd, &pipeline );
		RICmdBeginQuery( &rsh.device, &test->cmd, &queries, 0 );
		RICmdDraw( &rsh.device, &test->cmd, 3, 1, 0, 0 );
		RICmdEndQuery( &rsh.device, &test->cmd, &queries, 0 );
		RICmdSetScissor( &rsh.device, &test->cmd, &small );
		RICmdBeginQuery( &rsh.device, &test->cmd, &queries, 1 );
		RICmdDraw( &rsh.device, &test->cmd, 3, 1, 0, 0 );
		RICmdEndQuery( &rsh.device, &test->cmd, &queries, 1 );
		RICmdBeginQuery( &rsh.device, &test->cmd, &queries, 2 );
		RICmdEndQuery( &rsh.device, &test->cmd, &queries, 2 );
		RICmdEndRendering( &rsh.device, &test->cmd );
		RICmdResolveQueryPool( &rsh.device, &test->cmd, &queries, 0, 3 );
		__Selftest_Submit( test );

		uint64_t samples[3] = { 0 };
		if( !RIGetQueryResults( &rsh.device, &queries, 0, 3, samples ) ) {
			__Selftest_Fail( test, "occlusion results are missing after the GPU finished" );
		} else if( queries.type == RI_QUERY_TYPE_OCCLUSION ) {
			__Selftest_Check( test, "samples, full target", SELFTEST_SIZE * SELFTEST_SIZE, samples[0] );
			__Selftest_Check( test, "samples, 10x10 scissor", 100, samples[1] );
			__Selftest_Check( test, "samples, nothing drawn", 0, samples[2] );
		} else {
			__Selftest_Check( test, "any sample, full target", 1, samples[0] != 0 );
			__Selftest_Check( test, "any sample, nothing drawn", 0, samples[2] != 0 );
		}
	}

	FreeRIPipeline( &rsh.device, &pipeline );
	FreeRIQueryPool( &rsh.device, &queries );
#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) )
		vkDestroyPipelineLayout( rsh.device.vk.device, layout, NULL );
#endif
#if ( DEVICE_IMPL_D3D12 )
	if( RIIsTargetSelected( RI_DEVICE_API_D3D12 ) )
		RI_D3D12_FreeRootSignature( rootSignature );
#endif
}

#if ( DEVICE_IMPL_VULKAN )
// Traces one ray per pixel straight into the target and counts the hits.
static void __Selftest_VkTrace( struct selftest_s *test, const struct RIAccelStructure_s *tlas, uint64_t expected )
{
	VkDevice device = rsh.device.vk.device;
	struct RIQueryPool_s queries = { 0 };
	struct RIPipeline_s pipeline = { 0 };
	VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
	VkPipelineLayout layout = VK_NULL_HANDLE;
	VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
	VkDescriptorSet set = VK_NULL_HANDLE;

	const VkDescriptorSetLayoutBinding binding = { 0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_FRAGMENT_BIT };
	const VkDescriptorSetLayoutCreateInfo setLayoutInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &binding };
	const VkDescriptorPoolSize poolSize = { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1 };
	const VkDescriptorPoolCreateInfo poolInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &poolSize };
	bool ready = InitRIQueryPool( &rsh.device, RI_QUERY_TYPE_OCCLUSION, 1, &queries ) == RI_SUCCESS;
	ready = ready && VK_WrapResult( vkCreateDescriptorSetLayout( device, &setLayoutInfo, NULL, &setLayout ) );
	ready = ready && VK_WrapResult( vkCreateDescriptorPool( device, &poolInfo, NULL, &descriptorPool ) );
	if( ready ) {
		const VkPipelineLayoutCreateInfo layoutInfo = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &setLayout };
		const VkDescriptorSetAllocateInfo setInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, descriptorPool, 1, &setLayout };
		ready = VK_WrapResult( vkCreatePipelineLayout( device, &layoutInfo, NULL, &layout ) ) && VK_WrapResult( vkAllocateDescriptorSets( device, &setInfo, &set ) );
	}
	ready = ready && __Selftest_InitVkPipeline( selftestTraceGLSL, layout, &selftestPipelineDesc, &pipeline );

	if( !ready ) {
		__Selftest_Fail( test, "could not set up the ray query test" );
	} else {
		VkWriteDescriptorSetAccelerationStructureKHR accelWrite = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, NULL, 1, &tlas->vk.handle };
		VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &accelWrite, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR };
		vkUpdateDescriptorSets( device, 1, &write, 0, NULL );

		__Selftest_Begin( test );
		RICmdResetQueryPool( &rsh.device, &test->cmd, &queries, 0, 1 );
		__Selftest_BeginPass( test );
		RICmdBindPipeline( &rsh.device, &test->cmd, &pipeline );
		vkCmdBindDescriptorSets( test->cmd.vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, NULL );
		RICmdBeginQuery( &rsh.device, &test->cmd, &queries, 0 );
		RICmdDraw( &rsh.device, &test->cmd, 3, 1, 0, 0 );
		RICmdEndQuery( &rsh.device, &test->cmd, &queries, 0 );
		RICmdEndRendering( &rsh.device, &test->cmd );
		RICmdResolveQueryPool( &rsh.device, &test->cmd, &queries, 0, 1 );
		__Selftest_Submit( test );

		uint64_t hits = 0;
		if( !RIGetQueryResults( &rsh.device, &queries, 0, 1, &hits ) )
			__Selftest_Fail( test, "ray query results are missing after the GPU finished" );
		else if( queries.type == RI_QUERY_TYPE_OCCLUSION )
			__Selftest_Check( test, "rays hitting the instance", expected, hits );
		else
			__Selftest_Check( test, "any ray hitting the instance", 1, hits != 0 );
	}

	FreeRIPipeline( &rsh.device, &pipeline );
	FreeRIQueryPool( &rsh.device, &queries );
	vkDestroyPipelineLayout( device, layout, NULL );
	vkDestroyDescriptorPool( device, descriptorPool, NULL );
	vkDestroyDescriptorSetLayout( device, setLayout, NULL );
}
#endif

static void __Selftest_AccelStructures( struct selftest_s *test )
{
	// a 0.5 x 0.5 quad, 16 bit indices behind the vertices
	static const float positions[4][3] = { { 0.0f, 0.0f, 0.0f }, { 0.5f, 0.0f, 0.0f }, { 0.5f, 0.5f, 0.0f }, { 0.0f, 0.5f, 0.0f } };
	static const uint16_t indices[6] = { 0, 1, 2, 0, 2, 3 };
	const uint32_t scratchAlign = rsh.device.physicalAdapter.scratchBufferOffsetAlignment;

	struct RIBuffer_s geometryBuffer = { 0 }, instanceBuffer = { 0 }, scratchBuffer = { 0 };
	struct RIAccelStructure_s blas = { 0 }, compacted = { 0 }, tlas = { 0 };
	struct RIAccelSizes_s blasSizes, tlasSizes;
	struct RIQueryPool_s sizeQuery = { 0 };

	struct RIAccelGeometryDesc_s geometry = {
		.opaque = true,
		.vertexBuffer = &geometryBuffer,
		.vertexNum = Q_ARRAY_COUNT( positions ),
		.vertexStride = sizeof( positions[0] ),
		.vertexFormat = RI_FORMAT_RGB32_SFLOAT,
		.indexBuffer = &geometryBuffer,
		.indexOffset = sizeof( positions ),
		.indexNum = Q_ARRAY_COUNT( indices ),
		.indexType = RI_INDEX_TYPE_16,
	};
	const uint32_t blasFlags = RI_ACCEL_BUILD_ALLOW_COMPACTION | RI_ACCEL_BUILD_PREFER_FAST_TRACE;
	const struct RIAccelStructureDesc_s blasDesc = { .type = RI_ACCEL_STRUCTURE_TYPE_BOTTOM_LEVEL, .flags = blasFlags, .geometries = &geometry, .geometryNum = 1 };
	const struct RIAccelStructureDesc_s tlasDesc = { .type = RI_ACCEL_STRUCTURE_TYPE_TOP_LEVEL, .flags = RI_ACCEL_BUILD_PREFER_FAST_TRACE, .instanceNum = 1 };
	const struct RIBufferDesc_s geometryDesc = {
		.size = sizeof( positions ) + sizeof( indices ), .usage = RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPT, .memoryLocation = RI_MEMORY_HOST_UPLOAD };
	const struct RIBufferDesc_s instanceDesc = {
		.size = RIAccelInstanceRecordSize(), .usage = RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPT, .memoryLocation = RI_MEMORY_HOST_UPLOAD };

	bool ready = RIGetAccelStructureSizes( &rsh.device, &blasDesc, &blasSizes ) && RIGetAccelStructureSizes( &rsh.device, &tlasDesc, &tlasSizes );
	if( ready ) {
		const struct RIBufferDesc_s scratchDesc = { .size = Q_ALIGN_TO( Q_MAX( blasSizes.buildScratch, tlasSizes.buildScratch ), scratchAlign ), .usage = RI_BUFFER_USAGE_SCRATCH, .memoryLocation = RI_MEMORY_DEVICE };
		ready = InitRIBuffer( &rsh.device, &geometryDesc, &geometryBuffer ) == RI_SUCCESS &&
				InitRIBuffer( &rsh.device, &instanceDesc, &instanceBuffer ) == RI_SUCCESS &&
				InitRIBuffer( &rsh.device, &scratchDesc, &scratchBuffer ) == RI_SUCCESS &&
				InitRIAccelStructure( &rsh.device, blasDesc.type, blasDesc.flags, blasSizes.storage, &blas ) == RI_SUCCESS &&
				InitRIAccelStructure( &rsh.device, tlasDesc.type, tlasDesc.flags, tlasSizes.storage, &tlas ) == RI_SUCCESS;
	}
	if( !ready ) {
		__Selftest_Fail( test, "could not create the acceleration structures" );
		goto done;
	}

	uint8_t *mapped = RIBufferMappedData( &rsh.device, &geometryBuffer );
	memcpy( mapped, positions, sizeof( positions ) );
	memcpy( mapped + sizeof( positions ), indices, sizeof( indices ) );
	RIBufferFlush( &rsh.device, &geometryBuffer, 0, geometryDesc.size );

	const struct RIMemoryBarrier_s built = {
		.before = RI_RESOURCE_STATE_ACCEL_WRITE, .after = RI_RESOURCE_STATE_ACCEL_READ | RI_RESOURCE_STATE_ACCEL_WRITE };
	const struct RIBarrierGroupDesc_s builtGroup = { .memoryBarriers = &built, .numMemoryBarriers = 1 };
	// a pool for compacted sizes only exists where compaction does
	const bool compact = InitRIQueryPool( &rsh.device, RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE, 1, &sizeQuery ) == RI_SUCCESS;

	__Selftest_Begin( test );
	if( compact )
		RICmdResetQueryPool( &rsh.device, &test->cmd, &sizeQuery, 0, 1 );
	const struct RIAccelBuildDesc_s blasBuild = { .dst = &blas, .geometries = &geometry, .geometryNum = 1, .scratchBuffer = &scratchBuffer };
	RICmdBuildAccelStructure( &rsh.device, &test->cmd, &blasBuild );
	RICmdBarrier( &rsh.device, &test->cmd, &builtGroup );
	if( compact ) {
		RICmdWriteAccelCompactedSize( &rsh.device, &test->cmd, &sizeQuery, 0, &blas );
		RICmdResolveQueryPool( &rsh.device, &test->cmd, &sizeQuery, 0, 1 );
	}
	__Selftest_Submit( test );

	const struct RIAccelStructure_s *instanced = &blas;
	if( compact ) {
		uint64_t compactedSize = 0;
		if( !RIGetQueryResults( &rsh.device, &sizeQuery, 0, 1, &compactedSize ) || compactedSize == 0 || compactedSize > blasSizes.storage ||
			InitRIAccelStructure( &rsh.device, blasDesc.type, blasDesc.flags, compactedSize, &compacted ) != RI_SUCCESS ) {
			__Selftest_Fail( test, "could not compact the bottom level" );
			goto done;
		}
		Com_Printf( "bottom level: %llu bytes, %llu compacted\n", (unsigned long long)blasSizes.storage, (unsigned long long)compactedSize );
		instanced = &compacted;
	}

	// moved right by 0.75, so half of the quad's width stays on the target, and in front of the ray origins
	const struct RIAccelInstance_s instance = {
		.transform = { { 1.0f, 0.0f, 0.0f, 0.75f }, { 0.0f, 1.0f, 0.0f, 0.25f }, { 0.0f, 0.0f, 1.0f, 2.0f } },
		.customIndex = 7,
		.mask = 0xFF,
		.flags = RI_ACCEL_INSTANCE_TRIANGLE_CULL_DISABLE,
		.blas = instanced,
	};
	RIWriteAccelInstances( RIBufferMappedData( &rsh.device, &instanceBuffer ), &instance, 1 );
	RIBufferFlush( &rsh.device, &instanceBuffer, 0, instanceDesc.size );

	__Selftest_Begin( test );
	if( compact ) {
		RICmdCompactAccelStructure( &rsh.device, &test->cmd, &compacted, &blas );
		RICmdBarrier( &rsh.device, &test->cmd, &builtGroup );
	}
	const struct RIAccelBuildDesc_s tlasBuild = { .dst = &tlas, .instanceBuffer = &instanceBuffer, .instanceNum = 1, .scratchBuffer = &scratchBuffer };
	RICmdBuildAccelStructure( &rsh.device, &test->cmd, &tlasBuild );
	if( rsh.device.rayQuery ) {
		const struct RIMemoryBarrier_s traced = {
			.before = RI_RESOURCE_STATE_ACCEL_WRITE, .after = RI_RESOURCE_STATE_ACCEL_READ, .afterStages = RI_BARRIER_STAGE_FRAGMENT };
		RICmdBarrier( &rsh.device, &test->cmd, &( struct RIBarrierGroupDesc_s ){ .memoryBarriers = &traced, .numMemoryBarriers = 1 } );
	}
	__Selftest_Submit( test );
	Com_Printf( S_COLOR_GREEN "PASS^7: built a bottom and a top level acceleration structure\n" );

#if ( DEVICE_IMPL_VULKAN )
	if( RIIsTargetSelected( RI_DEVICE_API_VK ) && rsh.device.rayQuery )
		__Selftest_VkTrace( test, &tlas, ( SELFTEST_SIZE / 4 ) * ( SELFTEST_SIZE / 2 ) );
#endif

done:
	FreeRIQueryPool( &rsh.device, &sizeQuery );
	FreeRIAccelStructure( &rsh.device, &tlas );
	FreeRIAccelStructure( &rsh.device, &compacted );
	FreeRIAccelStructure( &rsh.device, &blas );
	FreeRIBuffer( &rsh.device, &scratchBuffer );
	FreeRIBuffer( &rsh.device, &instanceBuffer );
	FreeRIBuffer( &rsh.device, &geometryBuffer );
}

void R_Selftest_f( void )
{
	struct selftest_s test = { 0 };
	const struct RITextureDesc_s targetDesc = { .width = SELFTEST_SIZE, .height = SELFTEST_SIZE, .format = RI_FORMAT_RGBA8_UNORM, .usage = RI_USAGE_COLOR_ATTACHMENT };

	InitRIPool( &rsh.device, &test.pool, &rsh.device.queues[RI_QUEUE_GRAPHICS] );
	InitRICmd( &rsh.device, &test.pool, &test.cmd );
	if( InitRITexture( &rsh.device, &targetDesc, &test.target ) != RI_SUCCESS || InitRITextureView( &rsh.device, &targetDesc, &test.target, &test.targetView ) != RI_SUCCESS ) {
		__Selftest_Fail( &test, "could not create the render target" );
	} else {
		__Selftest_Queries( &test );
		if( rsh.device.accelStructures )
			__Selftest_AccelStructures( &test );
		else
			Com_Printf( "SKIP: acceleration structures are off (r_accelStructures) or unsupported\n" );
	}

	FreeRITextureView( &rsh.device, &test.targetView );
	FreeRITexture( &rsh.device, &test.target );
	FreeRICmd( &rsh.device, &test.cmd, &test.pool );
	FreeRIPool( &rsh.device, &test.pool );
	Com_Printf( "%sri_selftest: %u failure(s)\n", test.failures ? S_COLOR_RED : S_COLOR_GREEN, test.failures );
}
