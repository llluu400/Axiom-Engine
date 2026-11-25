add_library(ax_scene STATIC
    src/World.cpp
    src/Entity.cpp
    src/Serialization.cpp
)

target_include_directories(ax_scene PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# 第三方头文件标记为 SYSTEM，让编译器忽略其内部告警（-Werror 不扫第三方）。
# entt/nlohmann_json 通过 FetchContent_MakeAvailable 暴露的源码目录。
target_include_directories(ax_scene SYSTEM PUBLIC
    $<TARGET_PROPERTY:EnTT::EnTT,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:nlohmann_json::nlohmann_json,INTERFACE_INCLUDE_DIRECTORIES>
)

# 允许 ax_scene 公共头暴露 entt（架构 §2 明确许可）。
# ax_scene 外部的其他模块（render/platform/assets）禁止 include entt。
target_link_libraries(ax_scene
    PUBLIC
        ax_core
        ax_math
        EnTT::EnTT
        nlohmann_json::nlohmann_json
)

ax_apply_warnings(ax_scene)
ax_apply_platform_definitions(ax_scene)
