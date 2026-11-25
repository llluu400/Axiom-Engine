# AxiomServer：专用无窗口服务端（M9）。
# 加载场景并以权威服务器方式复制 Transform；不依赖渲染/平台/编辑器。

add_executable(axiom_server
    src/main.cpp
)

if(WIN32)
    target_sources(axiom_server PRIVATE "${CMAKE_SOURCE_DIR}/assets/icon/axiom.rc")
endif()

target_link_libraries(axiom_server
    PRIVATE
        ax_core
        ax_scene
        ax_net
)

ax_apply_warnings(axiom_server)
ax_apply_platform_definitions(axiom_server)
