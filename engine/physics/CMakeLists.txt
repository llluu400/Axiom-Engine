add_library(stringra_physics STATIC
    src/PhysicsSystem.cpp
)

target_include_directories(stringra_physics PUBLIC include)
target_link_libraries(stringra_physics PUBLIC stringra_core stringra_math stringra_scene)
target_compile_definitions(stringra_physics PUBLIC STRINGRA_PHYSICS_AVAILABLE=1)

if(TARGET Jolt::Jolt)
    target_link_libraries(stringra_physics PRIVATE Jolt::Jolt)
elseif(TARGET Jolt)
    target_link_libraries(stringra_physics PRIVATE Jolt)
else()
    message(FATAL_ERROR "STRINGRA_ENABLE_PHYSICS=ON 但未找到 Jolt 目标（检查 vcpkg 或 STRINGRA_JOLT_FETCHCONTENT）")
endif()
