project (cgame)

file(GLOB CGAME_HEADERS
    "*.h"
    "hud/*.h"
	"../gameshared/*.h"

)

file(GLOB CGAME_SOURCES
    "*.cpp"
    "hud/*.cpp"
    "../gameshared/*.c"
   	"../qalgo/rng.cpp"

)

add_library(cgame SHARED ${CGAME_SOURCES} ${CGAME_HEADERS})
target_link_libraries(cgame PRIVATE hud_core)
set_property(TARGET cgame PROPERTY CXX_STANDARD 11)
qf_set_output_dir(cgame ${QFUSION_GAME_DIR})