# 第三方依赖获取（M1 只引入 SDL3 / glm / spdlog / Catch2）
# 版本集中在此文件维护，禁止散落。详见 docs/03-dependencies.md。

include(FetchContent)

# ---------------------------------------------------------------------------
# SDL3：编译型依赖，默认走 vcpkg（由 CMakePresets 注入 toolchain）。
# STRINGRA_SDL3_FETCHCONTENT=ON 为离线/无 vcpkg 环境的兜底。
# ---------------------------------------------------------------------------
if(STRINGRA_ENABLE_PLATFORM)
    if(STRINGRA_SDL3_FETCHCONTENT)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        set(SDL_TESTS OFF CACHE BOOL "" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            SDL3
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG        release-3.2.0
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(SDL3)
    else()
        find_package(SDL3 CONFIG REQUIRED)
    endif()
endif()

# ---------------------------------------------------------------------------
# glm（header-only，MIT）
# ---------------------------------------------------------------------------
FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        1.0.1
    GIT_SHALLOW    TRUE
)
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glm)

# ---------------------------------------------------------------------------
# spdlog（MIT，内置 fmt）。日志公共头使用 spdlog/fmt/fmt.h 做 {} 格式化。
# ---------------------------------------------------------------------------
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG        v1.15.3
    GIT_SHALLOW    TRUE
)
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_EXAMPLE_HO OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS_HO OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_BENCH OFF CACHE BOOL "" FORCE)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(spdlog)

# ---------------------------------------------------------------------------
# entt v3.15.0（MIT，header-only）。文档 03-dependencies.md D-02 建议 3.15+。
# 仅 stringra_scene 公共头暴露；渲染/平台/资源模块禁止 include entt 头。
# ---------------------------------------------------------------------------
FetchContent_Declare(entt
    GIT_REPOSITORY https://github.com/skypjack/entt.git
    GIT_TAG        v3.15.0
    GIT_SHALLOW    TRUE
)
set(ENTT_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(ENTT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(entt)

# ---------------------------------------------------------------------------
# nlohmann/json v3.12.0（MIT，header-only）
# 场景/材质/项目序列化；头通过公共 include 暴露到 stringra/scene/Serialization.h。
# ---------------------------------------------------------------------------
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.12.0
    GIT_SHALLOW    TRUE
)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(nlohmann_json)

# ---------------------------------------------------------------------------
# stb_image 2.30（Public Domain / MIT，单头）。纹理导入（PNG/JPG/TGA）。
# 头文件库无 CMakeLists；FetchContent_MakeAvailable 只下载源码，再建 INTERFACE 目标。
# ---------------------------------------------------------------------------
FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    # 锁定 commit（2026-11-19，stb_image_write 更新）；禁止使用 master 分支漂移。
    GIT_TAG        6b5799bae8a1fe3792691ef4b72ae26434c3e799
)
FetchContent_MakeAvailable(stb)
if(NOT TARGET stringra_stb)
    add_library(stringra_stb INTERFACE)
    target_include_directories(stringra_stb SYSTEM INTERFACE ${stb_SOURCE_DIR})
endif()

# ---------------------------------------------------------------------------
# Assimp v5.4.3（BSD-3-Clause，编译型）
# 仅 STRINGRA_ENABLE_ASSETS=ON 时构建；禁掉所有无关功能减体积。
# ---------------------------------------------------------------------------
if(STRINGRA_ENABLE_ASSETS)
    FetchContent_Declare(assimp
        GIT_REPOSITORY https://github.com/assimp/assimp.git
        GIT_TAG        v5.4.3
        GIT_SHALLOW    TRUE
    )
    set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
    set(ASSIMP_NO_EXPORT ON CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_ZLIB OFF CACHE BOOL "" FORCE)
    set(ASSIMP_BUILD_MINIZIP OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(assimp)
endif()

# ---------------------------------------------------------------------------
# Dear ImGui docking 分支（MIT）。锁 tag，避免 API 漂移。
# 仅 STRINGRA_ENABLE_EDITOR 时构建；SDL3 与 DX11 后端都在此聚合为 stringra_imgui 别名 imgui。
# ---------------------------------------------------------------------------
if(STRINGRA_ENABLE_EDITOR)
    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG        v1.92.9-docking
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(imgui)

    add_library(imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/imgui_demo.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    )

    target_include_directories(imgui PUBLIC
        ${imgui_SOURCE_DIR}
        ${imgui_SOURCE_DIR}/backends
    )
    target_link_libraries(imgui PUBLIC
        d3d11
        dxgi
        SDL3::SDL3
    )
    # 第三方代码不强加 -Werror
    if(MSVC)
        target_compile_options(imgui PRIVATE /W0)
    endif()
endif()

# ---------------------------------------------------------------------------
# Jolt Physics 5.2.0（MIT，编译型）。Windows 默认走 vcpkg；
# STRINGRA_JOLT_FETCHCONTENT=ON（非 Windows 默认）用于无 vcpkg 的 Linux 校验。
# ---------------------------------------------------------------------------
if(STRINGRA_ENABLE_PHYSICS)
    if(STRINGRA_JOLT_FETCHCONTENT)
        set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
        set(JPH_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(JPH_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
        set(JPH_BUILD_VIEWER OFF CACHE BOOL "" FORCE)
        set(JPH_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            jolt
            GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
            GIT_TAG        v5.2.0
            GIT_SHALLOW    TRUE
            SOURCE_SUBDIR  Build
        )
        FetchContent_MakeAvailable(jolt)
    else()
        find_package(Jolt CONFIG REQUIRED)
    endif()
endif()

# ---------------------------------------------------------------------------
# miniaudio 0.11.26（MIT-0 / Public Domain，单头）。音频播放/空间化/解码。
# ---------------------------------------------------------------------------
if(STRINGRA_ENABLE_AUDIO)
    FetchContent_Declare(
        miniaudio
        GIT_REPOSITORY https://github.com/mackron/miniaudio.git
        GIT_TAG        0.11.26
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(miniaudio)
    if(NOT TARGET stringra_miniaudio)
        add_library(stringra_miniaudio INTERFACE)
        target_include_directories(stringra_miniaudio SYSTEM INTERFACE ${miniaudio_SOURCE_DIR})
    endif()
endif()

# ---------------------------------------------------------------------------
# ENet v1.3.18（MIT，编译型，C）。M9 网络传输层 MVP 实现。
# 以 FetchContent 静态编译，避免依赖 vcpkg 端口命名差异；
# 后续可替换为 GameNetworkingSockets（仅需实现 INetTransport）。
# ---------------------------------------------------------------------------
if(STRINGRA_ENABLE_NET)
    FetchContent_Declare(
        enet
        GIT_REPOSITORY https://github.com/lsalzman/enet.git
        GIT_TAG        v1.3.18
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(enet)
endif()

# ---------------------------------------------------------------------------
# Catch2（测试，BSL-1.0）
# ---------------------------------------------------------------------------
if(STRINGRA_BUILD_TESTS)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.7.1
        GIT_SHALLOW    TRUE
    )
    set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
    set(CATCH_INSTALL_EXTRAS ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(Catch2)
    # catch_discover_tests()
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
endif()
