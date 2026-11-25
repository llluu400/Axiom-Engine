# 资源管理模块。
# 数据库/元数据/CPU 侧资源类型与纹理/材质/音频导入器总是构建；
# Assimp 网格导入器仅在 AX_ENABLE_ASSETS=ON 且依赖可用时构建。

add_library(ax_assets STATIC
    src/ResourceManager.cpp
    src/AssetMeta.cpp
    src/AssetTypes.cpp
    src/AssetDatabase.cpp
    src/ImporterTexture.cpp
    src/ImporterWav.cpp
    src/ImporterMaterial.cpp
    src/ImporterMesh.cpp
)

target_include_directories(ax_assets PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_include_directories(ax_assets SYSTEM PRIVATE
    $<TARGET_PROPERTY:nlohmann_json::nlohmann_json,INTERFACE_INCLUDE_DIRECTORIES>
)

target_link_libraries(ax_assets
    PUBLIC
        ax_core
    PRIVATE
        nlohmann_json::nlohmann_json
        ax_stb
)

# Assimp 是编译型依赖，仅开启时链接。
if(AX_ENABLE_ASSETS AND TARGET assimp::assimp)
    target_sources(ax_assets PRIVATE
        src/ImporterAssimp.cpp
    )
    target_compile_definitions(ax_assets PRIVATE AX_HAS_ASSIMP=1)
    target_link_libraries(ax_assets PRIVATE assimp::assimp)
endif()

ax_apply_warnings(ax_assets)
ax_apply_platform_definitions(ax_assets)
