add_library(ax_logic STATIC
    src/ModuleHost.cpp
    src/LogicSystem.cpp
)

target_include_directories(ax_logic PUBLIC include)
target_link_libraries(ax_logic PUBLIC ax_core ax_math ax_scene ax_platform)
target_compile_definitions(ax_logic PUBLIC AX_LOGIC_AVAILABLE=1)
