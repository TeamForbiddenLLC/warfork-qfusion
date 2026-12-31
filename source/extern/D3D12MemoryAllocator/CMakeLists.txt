# D3D12 Memory Allocator 3.2.0, trimmed to the library itself: upstream's sample, tests and docs are not
# vendored. Only used by ref_nri's D3D12 backend.
add_library(D3D12MemoryAllocator STATIC include/D3D12MemAlloc.h src/D3D12MemAlloc.cpp)
target_include_directories(D3D12MemoryAllocator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(D3D12MemoryAllocator PUBLIC d3d12 dxgi dxguid)
if (MINGW)
    # mingw's d3d12.h only declares the methods that return structs with the ABI Windows uses when this is set
    target_compile_definitions(D3D12MemoryAllocator PUBLIC WIDL_EXPLICIT_AGGREGATE_RETURNS)
endif ()
set_target_properties(D3D12MemoryAllocator PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_STANDARD 14)
