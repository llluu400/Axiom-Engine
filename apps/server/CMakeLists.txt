# StringraServer：专用无窗口服务端（M9）。
# 加载场景并以权威服务器方式复制 Transform；不依赖渲染/平台/编辑器。

add_executable(stringra_server
    src/main.cpp
)

if(WIN32)
    target_sources(stringra_server PRIVATE "${CMAKE_SOURCE_DIR}/assets/icon/stringra.rc")
endif()

target_link_libraries(stringra_server
    PRIVATE
        stringra_core
        stringra_scene
        stringra_net
)

stringra_apply_warnings(stringra_server)
stringra_apply_platform_definitions(stringra_server)
