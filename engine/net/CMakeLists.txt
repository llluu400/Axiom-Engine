# M9 网络层：传输抽象（INetTransport）、ENet 实现、协议/序列化、权威复制。
# 不依赖平台层或渲染层，可在 Linux 无窗口环境构建与单元测试。

add_library(ax_net STATIC
    src/ENetTransport.cpp
    src/NetworkRuntime.cpp
)

target_include_directories(ax_net PUBLIC include)

# ENet 由 FetchContent 提供；其头文件属第三方，按 SYSTEM 引入避免 -Werror。
target_include_directories(ax_net SYSTEM PRIVATE
    ${enet_SOURCE_DIR}/include
)

target_link_libraries(ax_net
    PUBLIC
        ax_core
        ax_scene
        enet
)

if(WIN32)
    # ENet win32 后端使用 Winsock / 计时器 API。
    target_link_libraries(ax_net PUBLIC ws2_32 winmm)
endif()

target_compile_definitions(ax_net PUBLIC AX_NET_AVAILABLE=1)

ax_apply_warnings(ax_net)
ax_apply_platform_definitions(ax_net)
