project(ref_nri)

file(GLOB REF_NRI_HEADERS
	"*.h"
	"../gameshared/q_*.h"
	"../gameshared/anorms.h"
	"../gameshared/config.h"
	"../qcommon/bsp.h"
	"../qcommon/patch.h"
	"../qcommon/iqm.h"
	"../qcommon/qfiles.h"
	"../qalgo/*.h"
	"../ref_base/*.h"
	)

file(GLOB REF_NRI_COMMON_SOURCES
	"*.c"
	"*.cpp"
	"../ref_base/*.c"
	"../ref_base/*.cpp"
	"../gameshared/q_*.c"
	"../qalgo/*.c"
	"../qcommon/bsp.c"
	"../qcommon/patch.c"
	)

file(GLOB STB_HEADERS
    "${STB_INCLUDE_DIR}/stb_image.h"
    "${STB_INCLUDE_DIR}/stb_image_write.h"
)

add_library(ref_nri SHARED ${REF_NRI_HEADERS} ${REF_NRI_COMMON_SOURCES} ${REF_NRI_PLATFORM_SOURCES})
# Backend selection (DEVICE_SUPPORT_*) comes from the top-level RI_BACKEND cache variable.
target_compile_definitions(ref_nri PRIVATE DEVICE_SUPPORT_${RI_BACKEND})
# "." last so shared ref_base/*.c sources can resolve this renderer's own r_local.h
target_include_directories(ref_nri PRIVATE ${STB_INCLUDE_DIR} "../ref_base" ".")
target_link_libraries(ref_nri PRIVATE ref_generated)
target_include_directories(ref_nri PRIVATE ${MINIZ_INCLUDE_DIR})
# glslang is the GLSL->SPIR-V front on every platform (SPIR-V is cross-compiled to MSL on macOS).
target_link_libraries(ref_nri PRIVATE glslang::glslang glslang::glslang-default-resource-limits glslang::SPIRV glslang::SPVRemapper qcore Tracy::TracyClient)

if (RI_BACKEND STREQUAL "MTL")
  # Native Metal backend (DEVICE_SUPPORT_MTL, the macOS default of RI_BACKEND). The vendored metal-c
  # bindings compile straight into ref_nri and pull in the Apple frameworks they wrap. No volk/VMA/MoltenVK.
  set(METAL_C_SOURCES
    metal-c/src/internal.c
    metal-c/src/foundation.c
    metal-c/src/metal.c
    metal-c/src/metal_counters.c
    metal-c/src/metal_ext.c
    metal-c/src/quartzcore.c)
  target_sources(ref_nri PRIVATE ${METAL_C_SOURCES})
  target_include_directories(ref_nri PRIVATE "metal-c/include" "metal-c/src")
  # metal-c's selector cache is a GNU statement expression; those TUs need GNU C extensions.
  set_source_files_properties(${METAL_C_SOURCES} PROPERTIES COMPILE_OPTIONS "-std=gnu11")
  target_link_libraries(ref_nri PRIVATE "-framework Metal" "-framework QuartzCore" "-framework Foundation" objc)
  # SPIR-V -> MSL. r_program.c uses the C API (spirv_cross_c.h); spirv-cross-c pulls in core/glsl/msl.
  target_link_libraries(ref_nri PRIVATE spirv-cross-c)
  target_include_directories(ref_nri PRIVATE "../extern/SPIRV-Cross")
elseif (RI_BACKEND STREQUAL "D3D12")
  # Native D3D12 backend, in ri_d3d12*.cpp. Shaders go SPIR-V -> HLSL (SPIRV-Cross) -> D3DCompile, whose
  # d3dcompiler_47.dll is part of Windows.
  target_link_libraries(ref_nri PRIVATE D3D12MemoryAllocator spirv-cross-c d3d12 dxgi dxguid ole32)
  if (MSVC)
    target_link_libraries(ref_nri PRIVATE d3dcompiler)
  else ()
    target_link_libraries(ref_nri PRIVATE d3dcompiler_47) # MinGW names it after the DLL
  endif ()
  target_include_directories(ref_nri PRIVATE "../extern/SPIRV-Cross")
else ()
  target_include_directories(ref_nri PRIVATE "${NRI_DIR}/External/vulkan/include")
  target_link_libraries(ref_nri PRIVATE volk VulkanMemoryAllocator)
endif ()

if (${CMAKE_SYSTEM_NAME} MATCHES "Windows" AND RI_BACKEND STREQUAL "VULKAN")
  target_compile_definitions (ref_nri PRIVATE VK_USE_PLATFORM_WIN32_KHR)
endif ()
qf_set_output_dir(ref_nri libs)


function(add_ref_nri_test)
	cmake_parse_arguments(P_ARGS "" "NAME" "SRCS" ${ARGN})
	add_executable(${P_ARGS_NAME} ${P_ARGS_SRCS})
	# the RI sources and headers under test are compiled exactly as ref_nri compiles them
	target_compile_definitions(${P_ARGS_NAME} PRIVATE DEVICE_SUPPORT_${RI_BACKEND})
	target_include_directories(${P_ARGS_NAME} PRIVATE ${UTEST_INCLUDE_DIR} ${STB_INCLUDE_DIR} "../ref_base" ".")
	target_link_libraries(${P_ARGS_NAME} PRIVATE qcore volk VulkanMemoryAllocator)
	qf_set_output_dir(${P_ARGS_NAME} test)
endfunction()

# Device-free: these only call pure functions, no GPU is needed to run them.
if (BUILD_UNIT_TEST AND RI_BACKEND STREQUAL "VULKAN")
	add_ref_nri_test(NAME ri_barrier_test SRCS "./test/ri_barrier_test.c")
	add_ref_nri_test(NAME ri_gpu_profiler_test SRCS "./test/ri_gpu_profiler_test.c")
	add_ref_nri_test(NAME ri_pipeline_desc_test SRCS "./test/ri_pipeline_desc_test.c" "./ri_pipeline_desc.c")
endif()
