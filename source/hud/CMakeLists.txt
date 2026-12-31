project(hud)

set(HUD_HEADERS
    hud_coord.h
    hud_host.h
    hud_draw2d.h
    hud_profile.h
    hud_format.h
    hud_telemetry.h
    hud_widgets.h
)

set(HUD_SOURCES
    hud_coord.cpp
    hud_draw2d.cpp
    hud_profile.cpp
    hud_format.cpp
    hud_telemetry.cpp
    hud_widgets_core.cpp
    hud_widgets_info.cpp
)

add_library(hud_core STATIC ${HUD_SOURCES} ${HUD_HEADERS})
target_include_directories(hud_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_property(TARGET hud_core PROPERTY CXX_STANDARD 11)

if (BUILD_UNIT_TEST)
    add_executable(hud_unit_tests "./test/hud_unit_tests.cpp")
    target_include_directories(hud_unit_tests PRIVATE ${UTEST_INCLUDE_DIR} "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(hud_unit_tests PRIVATE hud_core)
    set_property(TARGET hud_unit_tests PROPERTY CXX_STANDARD 11)
    set_target_properties(hud_unit_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/test"
    )
    if (WIN32)
        set_target_properties(hud_unit_tests PROPERTIES SUFFIX ".exe")
    endif()
    foreach (OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES})
        string(TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIGUPPERCASE)
        set_target_properties(hud_unit_tests PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIGUPPERCASE} "${CMAKE_BINARY_DIR}/test"
        )
    endforeach()
endif()
