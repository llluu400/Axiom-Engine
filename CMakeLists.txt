cmake_minimum_required(VERSION 3.28)

project(Stringra
    VERSION 0.1.0
    DESCRIPTION "Stringra game engine (M1 skeleton)"
    LANGUAGES CXX
)

# ---------------------------------------------------------------------------
# 全局基础设置
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# ---------------------------------------------------------------------------
# 选项
# ---------------------------------------------------------------------------
if(WIN32)
    set(_stringra_platform_default ON)
    set(_stringra_render_default   ON)
    set(_stringra_assets_default   ON)
    set(_stringra_editor_default   ON)
else()
    set(_stringra_platform_default OFF)
    set(_stringra_render_default   OFF)
    set(_stringra_assets_default   OFF)
    set(_stringra_editor_default   OFF)
endif()

option(STRINGRA_ENABLE_PLATFORM "Build SDL3 window/input platform layer" ${_stringra_platform_default})
option(STRINGRA_ENABLE_RENDER   "Build D3D11 render backend"             ${_stringra_render_default})
option(STRINGRA_ENABLE_ASSETS   "Build asset importer (Assimp)"          ${_stringra_assets_default})
option(STRINGRA_ENABLE_EDITOR   "Build ImGui editor (stringra_editor.exe)"  ${_stringra_editor_default})
option(STRINGRA_ENABLE_PHYSICS  "Build Jolt physics system (M7)"         ON)
option(STRINGRA_ENABLE_AUDIO    "Build miniaudio audio system (M7)"      ON)
option(STRINGRA_ENABLE_LOGIC    "Build logic module host (M7)"           ON)
option(STRINGRA_ENABLE_NET      "Build networking layer (M9, ENet)"      ON)
option(STRINGRA_SDL3_FETCHCONTENT "Fetch SDL3 via FetchContent instead of vcpkg" OFF)

# M10：Release 静态链接 MSVC CRT（/MT），与 vcpkg x64-windows-static 匹配；
# Debug 默认保持 /MDd + x64-windows-static-md，避免调试 CRT 不匹配。
if(MSVC)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        set(_stringra_static_crt_default ON)
    else()
        set(_stringra_static_crt_default OFF)
    endif()
    option(STRINGRA_STATIC_CRT "Link MSVC CRT statically (/MT)" ${_stringra_static_crt_default})
    if(STRINGRA_STATIC_CRT)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        message(STATUS "Stringra: static CRT (/MT) enabled")
    endif()
endif()
if(WIN32)
    set(_stringra_jolt_fetch_default OFF)
else()
    set(_stringra_jolt_fetch_default ON)
endif()
option(STRINGRA_JOLT_FETCHCONTENT "Fetch Jolt via FetchContent instead of vcpkg" ${_stringra_jolt_fetch_default})
option(STRINGRA_BUILD_TESTS "Build unit/integration tests" ON)
option(STRINGRA_WARNINGS_AS_ERRORS "Treat warnings as errors for Stringra targets" ON)

# 运行期着色器编译（D3DCompile）：Debug 默认开启便于迭代，其他配置默认关闭，
# 发布构建只使用 fxc 预编译的 DXBC。
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_stringra_runtime_shader_default ON)
else()
    set(_stringra_runtime_shader_default OFF)
endif()
option(STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE
       "Compile HLSL at runtime via D3DCompile (Debug default ON)"
       ${_stringra_runtime_shader_default})

# 逻辑模块宿主依赖平台层的动态库加载；无平台构建时关闭并提示。
if(STRINGRA_ENABLE_LOGIC AND NOT STRINGRA_ENABLE_PLATFORM)
    message(STATUS "STRINGRA_ENABLE_LOGIC 需要平台层，已在此配置关闭")
    set(STRINGRA_ENABLE_LOGIC OFF CACHE BOOL "" FORCE)
endif()

# 编辑器依赖 PLATFORM 与 RENDER；缺一即关闭并提示。
if(STRINGRA_ENABLE_EDITOR AND NOT (STRINGRA_ENABLE_PLATFORM AND STRINGRA_ENABLE_RENDER))
    message(WARNING "STRINGRA_ENABLE_EDITOR 依赖 PLATFORM+RENDER，已自动关闭编辑器")
    set(STRINGRA_ENABLE_EDITOR OFF CACHE BOOL "" FORCE)
endif()

# ---------------------------------------------------------------------------
# 工具链与依赖
# ---------------------------------------------------------------------------
include(cmake/CompilerOptions.cmake)
include(cmake/PlatformWindows.cmake)
include(cmake/Dependencies.cmake)

# ---------------------------------------------------------------------------
# 目标（基础层总是构建，上层按开关）
# ---------------------------------------------------------------------------
add_subdirectory(engine/core)
add_subdirectory(engine/math)
add_subdirectory(engine/render)
add_subdirectory(engine/scene)

# M9：网络传输/协议/复制（ENet）。与平台层无关，可在无窗口环境构建与测试。
if(STRINGRA_ENABLE_NET)
    add_subdirectory(engine/net)
endif()

# 资源数据库/句柄总是构建；Assimp 导入器由 STRINGRA_ENABLE_ASSETS 控制。
# 必须在 editor_core 之前：GpuResourceCache（M8 起与 Player 共用）链接 stringra_assets。
add_subdirectory(engine/assets)

if(STRINGRA_ENABLE_PHYSICS)
    add_subdirectory(engine/physics)
endif()
if(STRINGRA_ENABLE_AUDIO)
    add_subdirectory(engine/audio)
endif()
if(STRINGRA_ENABLE_LOGIC)
    add_subdirectory(engine/logic)
endif()

add_subdirectory(engine/editor_core)

if(STRINGRA_ENABLE_PLATFORM)
    add_subdirectory(engine/platform)
endif()

if(STRINGRA_ENABLE_RENDER)
    add_subdirectory(engine/render_d3d11)
endif()

if(STRINGRA_ENABLE_PLATFORM AND STRINGRA_ENABLE_RENDER)
    add_subdirectory(apps/sandbox)
    # M8：独立 Player（AC-01）。与编辑器共用 editor_core 的运行时与资源缓存。
    add_subdirectory(apps/player)
endif()

if(STRINGRA_ENABLE_EDITOR)
    add_subdirectory(apps/editor)
endif()

# M9：StringraServer 专用服务端（无窗口/无渲染，可跨平台构建）。
if(STRINGRA_ENABLE_NET)
    add_subdirectory(apps/server)
endif()

if(WIN32 AND STRINGRA_ENABLE_EDITOR)
    include(cmake/Packaging.cmake)
endif()

if(STRINGRA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "Stringra: platform=${STRINGRA_ENABLE_PLATFORM} render=${STRINGRA_ENABLE_RENDER} "
               "assets=${STRINGRA_ENABLE_ASSETS} editor=${STRINGRA_ENABLE_EDITOR} "
               "physics=${STRINGRA_ENABLE_PHYSICS} audio=${STRINGRA_ENABLE_AUDIO} logic=${STRINGRA_ENABLE_LOGIC} "
               "net=${STRINGRA_ENABLE_NET} "
               "tests=${STRINGRA_BUILD_TESTS} "
               "warnings_as_errors=${STRINGRA_WARNINGS_AS_ERRORS} "
               "runtime_shader_compile=${STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE} "
               "build=${CMAKE_BUILD_TYPE}")
