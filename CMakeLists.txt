cmake_minimum_required(VERSION 3.28)

project(AxiomEngine
    VERSION 0.1.0
    DESCRIPTION "Axiom game engine (M1 skeleton)"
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
    set(_ax_platform_default ON)
    set(_ax_render_default   ON)
    set(_ax_assets_default   ON)
    set(_ax_editor_default   ON)
else()
    set(_ax_platform_default OFF)
    set(_ax_render_default   OFF)
    set(_ax_assets_default   OFF)
    set(_ax_editor_default   OFF)
endif()

option(AX_ENABLE_PLATFORM "Build SDL3 window/input platform layer" ${_ax_platform_default})
option(AX_ENABLE_RENDER   "Build D3D11 render backend"             ${_ax_render_default})
option(AX_ENABLE_ASSETS   "Build asset importer (Assimp)"          ${_ax_assets_default})
option(AX_ENABLE_EDITOR   "Build ImGui editor (axiom_editor.exe)"  ${_ax_editor_default})
option(AX_ENABLE_PHYSICS  "Build Jolt physics system (M7)"         ON)
option(AX_ENABLE_AUDIO    "Build miniaudio audio system (M7)"      ON)
option(AX_ENABLE_LOGIC    "Build logic module host (M7)"           ON)
option(AX_ENABLE_NET      "Build networking layer (M9, ENet)"      ON)
option(AX_SDL3_FETCHCONTENT "Fetch SDL3 via FetchContent instead of vcpkg" OFF)

# M10：Release 静态链接 MSVC CRT（/MT），与 vcpkg x64-windows-static 匹配；
# Debug 默认保持 /MDd + x64-windows-static-md，避免调试 CRT 不匹配。
if(MSVC)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        set(_ax_static_crt_default ON)
    else()
        set(_ax_static_crt_default OFF)
    endif()
    option(AX_STATIC_CRT "Link MSVC CRT statically (/MT)" ${_ax_static_crt_default})
    if(AX_STATIC_CRT)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        message(STATUS "Axiom: static CRT (/MT) enabled")
    endif()
endif()
if(WIN32)
    set(_ax_jolt_fetch_default OFF)
else()
    set(_ax_jolt_fetch_default ON)
endif()
option(AX_JOLT_FETCHCONTENT "Fetch Jolt via FetchContent instead of vcpkg" ${_ax_jolt_fetch_default})

# A1：是否允许运行时用 D3DCompile 编译 HLSL。
# 默认 Debug 开启（便于定位着色器编译错误），Release 关闭（发布包只带预编译 DXBC，
# 不依赖 d3dcompiler_47.dll）。关闭后 ax_render_d3d11 不链接 d3dcompiler。
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_ax_runtime_shader_default ON)
else()
    set(_ax_runtime_shader_default OFF)
endif()
option(AX_ENABLE_RUNTIME_SHADER_COMPILE
       "Allow runtime HLSL compilation via D3DCompile (requires d3dcompiler_47.dll)"
       ${_ax_runtime_shader_default})

option(AX_BUILD_TESTS "Build unit/integration tests" ON)
option(AX_WARNINGS_AS_ERRORS "Treat warnings as errors for Axiom targets" ON)

# 逻辑模块宿主依赖平台层的动态库加载；无平台构建时关闭并提示。
if(AX_ENABLE_LOGIC AND NOT AX_ENABLE_PLATFORM)
    message(STATUS "AX_ENABLE_LOGIC 需要平台层，已在此配置关闭")
    set(AX_ENABLE_LOGIC OFF CACHE BOOL "" FORCE)
endif()

# 编辑器依赖 PLATFORM 与 RENDER；缺一即关闭并提示。
if(AX_ENABLE_EDITOR AND NOT (AX_ENABLE_PLATFORM AND AX_ENABLE_RENDER))
    message(WARNING "AX_ENABLE_EDITOR 依赖 PLATFORM+RENDER，已自动关闭编辑器")
    set(AX_ENABLE_EDITOR OFF CACHE BOOL "" FORCE)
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
if(AX_ENABLE_NET)
    add_subdirectory(engine/net)
endif()

# 资源数据库/句柄总是构建；Assimp 导入器由 AX_ENABLE_ASSETS 控制。
# 必须在 editor_core 之前：GpuResourceCache（M8 起与 Player 共用）链接 ax_assets。
add_subdirectory(engine/assets)

if(AX_ENABLE_PHYSICS)
    add_subdirectory(engine/physics)
endif()
if(AX_ENABLE_AUDIO)
    add_subdirectory(engine/audio)
endif()
if(AX_ENABLE_LOGIC)
    add_subdirectory(engine/logic)
endif()

add_subdirectory(engine/editor_core)

if(AX_ENABLE_PLATFORM)
    add_subdirectory(engine/platform)
endif()

if(AX_ENABLE_RENDER)
    add_subdirectory(engine/render_d3d11)
endif()

if(AX_ENABLE_PLATFORM AND AX_ENABLE_RENDER)
    add_subdirectory(apps/sandbox)
    # M8：独立 Player（AC-01）。与编辑器共用 editor_core 的运行时与资源缓存。
    add_subdirectory(apps/player)
endif()

if(AX_ENABLE_EDITOR)
    add_subdirectory(apps/editor)
endif()

# M9：AxiomServer 专用服务端（无窗口/无渲染，可跨平台构建）。
if(AX_ENABLE_NET)
    add_subdirectory(apps/server)
endif()

if(WIN32 AND AX_ENABLE_EDITOR)
    include(cmake/Packaging.cmake)
endif()

if(AX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "Axiom: platform=${AX_ENABLE_PLATFORM} render=${AX_ENABLE_RENDER} "
               "assets=${AX_ENABLE_ASSETS} editor=${AX_ENABLE_EDITOR} "
               "physics=${AX_ENABLE_PHYSICS} audio=${AX_ENABLE_AUDIO} logic=${AX_ENABLE_LOGIC} "
               "net=${AX_ENABLE_NET} runtime_shader_compile=${AX_ENABLE_RUNTIME_SHADER_COMPILE} "
               "tests=${AX_BUILD_TESTS} "
               "warnings_as_errors=${AX_WARNINGS_AS_ERRORS} build=${CMAKE_BUILD_TYPE}")
