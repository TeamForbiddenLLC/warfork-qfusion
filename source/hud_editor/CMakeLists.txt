project(hud_editor)

set(HUD_EDITOR_HEADERS
    hud_editor_controls.h
    hud_editor.h
    hud_legacy_import.h
)

set(HUD_EDITOR_SOURCES
    hud_editor_controls.cpp
    hud_editor.cpp
    hud_legacy_import.cpp
)

add_library(hud_editor STATIC ${HUD_EDITOR_SOURCES} ${HUD_EDITOR_HEADERS})
target_include_directories(hud_editor PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hud_editor PUBLIC hud_core)
set_property(TARGET hud_editor PROPERTY CXX_STANDARD 11)

if (BUILD_UNIT_TEST AND TARGET hud_unit_tests)
    if (POLICY CMP0079)
        cmake_policy(SET CMP0079 NEW)
    endif()
    target_link_libraries(hud_unit_tests PRIVATE hud_editor)
    target_compile_definitions(hud_unit_tests PRIVATE HUD_TEST_WITH_EDITOR=1)
endif()
