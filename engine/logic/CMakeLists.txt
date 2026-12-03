add_library(stringra_logic STATIC
    src/ModuleHost.cpp
    src/LogicSystem.cpp
)

target_include_directories(stringra_logic PUBLIC include)
target_link_libraries(stringra_logic PUBLIC stringra_core stringra_math stringra_scene stringra_platform)
target_compile_definitions(stringra_logic PUBLIC STRINGRA_LOGIC_AVAILABLE=1)
