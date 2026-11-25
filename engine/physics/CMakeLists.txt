add_library(ax_physics STATIC
    src/PhysicsSystem.cpp
)

target_include_directories(ax_physics PUBLIC include)
target_link_libraries(ax_physics PUBLIC ax_core ax_math ax_scene)
target_compile_definitions(ax_physics PUBLIC AX_PHYSICS_AVAILABLE=1)

if(TARGET Jolt::Jolt)
    target_link_libraries(ax_physics PRIVATE Jolt::Jolt)
elseif(TARGET Jolt)
    target_link_libraries(ax_physics PRIVATE Jolt)
else()
    message(FATAL_ERROR "AX_ENABLE_PHYSICS=ON 但未找到 Jolt 目标（检查 vcpkg 或 AX_JOLT_FETCHCONTENT）")
endif()
