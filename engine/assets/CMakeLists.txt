# 资源管理模块。
# 数据库/元数据/CPU 侧资源类型与纹理/材质/音频导入器总是构建；
# Assimp 网格导入器仅在 STRINGRA_ENABLE_ASSETS=ON 且依赖可用时构建。

add_library(stringra_assets STATIC
    src/ResourceManager.cpp
    src/AssetMeta.cpp
    src/AssetTypes.cpp
    src/AssetDatabase.cpp
    src/ImporterTexture.cpp
    src/ImporterWav.cpp
    src/ImporterMaterial.cpp
    src/ImporterMesh.cpp
)

target_include_directories(stringra_assets PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_include_directories(stringra_assets SYSTEM PRIVATE
    $<TARGET_PROPERTY:nlohmann_json::nlohmann_json,INTERFACE_INCLUDE_DIRECTORIES>
)

target_link_libraries(stringra_assets
    PUBLIC
        stringra_core
    PRIVATE
        nlohmann_json::nlohmann_json
        stringra_stb
)

# Assimp 是编译型依赖，仅开启时链接。
if(STRINGRA_ENABLE_ASSETS AND TARGET assimp::assimp)
    target_sources(stringra_assets PRIVATE
        src/ImporterAssimp.cpp
    )
    target_compile_definitions(stringra_assets PRIVATE STRINGRA_HAS_ASSIMP=1)
    target_link_libraries(stringra_assets PRIVATE assimp::assimp)
endif()

stringra_apply_warnings(stringra_assets)
stringra_apply_platform_definitions(stringra_assets)
