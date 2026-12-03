add_executable(sandbox src/main.cpp)

target_link_libraries(sandbox PRIVATE
    stringra_core
    stringra_platform
    stringra_render
    stringra_render_d3d11
)

stringra_apply_warnings(sandbox)
stringra_apply_platform_definitions(sandbox)
