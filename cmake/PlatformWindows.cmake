# Windows 平台相关辅助（M1 无额外系统库依赖，SDL3 自带运行时依赖处理）。

function(stringra_link_sdl3 target)
    if(TARGET SDL3::SDL3)
        target_link_libraries(${target} PRIVATE SDL3::SDL3)
    elseif(TARGET SDL3::SDL3-static)
        target_link_libraries(${target} PRIVATE SDL3::SDL3-static)
    else()
        message(FATAL_ERROR "SDL3 target not found (expected SDL3::SDL3 or SDL3::SDL3-static). "
                            "Check vcpkg installation / VCPKG_ROOT.")
    endif()
endfunction()
