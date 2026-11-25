include(Catch)

add_executable(ax_tests_core unit/core_tests.cpp)
target_link_libraries(ax_tests_core PRIVATE ax_core Catch2::Catch2WithMain)
ax_apply_warnings(ax_tests_core)
# 测试目标包含第三方测试框架头，避免其告警触发 /WX 导致构建失败。
if(MSVC AND AX_WARNINGS_AS_ERRORS)
    target_compile_options(ax_tests_core PRIVATE /WX-)
endif()
catch_discover_tests(ax_tests_core)

add_executable(ax_tests_math unit/math_tests.cpp)
target_link_libraries(ax_tests_math PRIVATE ax_core ax_math Catch2::Catch2WithMain)
ax_apply_warnings(ax_tests_math)
if(MSVC AND AX_WARNINGS_AS_ERRORS)
    target_compile_options(ax_tests_math PRIVATE /WX-)
endif()
catch_discover_tests(ax_tests_math)

add_executable(ax_tests_render unit/render_tests.cpp)
target_link_libraries(ax_tests_render PRIVATE ax_core ax_render Catch2::Catch2WithMain)
ax_apply_warnings(ax_tests_render)
if(MSVC AND AX_WARNINGS_AS_ERRORS)
    target_compile_options(ax_tests_render PRIVATE /WX-)
endif()
catch_discover_tests(ax_tests_render)

add_executable(ax_tests_scene unit/scene_tests.cpp)
target_link_libraries(ax_tests_scene PRIVATE ax_core ax_math ax_scene Catch2::Catch2WithMain)
ax_apply_warnings(ax_tests_scene)
if(MSVC AND AX_WARNINGS_AS_ERRORS)
    target_compile_options(ax_tests_scene PRIVATE /WX-)
endif()
catch_discover_tests(ax_tests_scene)

add_executable(ax_tests_assets unit/assets_tests.cpp)
target_link_libraries(ax_tests_assets PRIVATE ax_core ax_assets Catch2::Catch2WithMain)
ax_apply_warnings(ax_tests_assets)
if(MSVC AND AX_WARNINGS_AS_ERRORS)
    target_compile_options(ax_tests_assets PRIVATE /WX-)
endif()
catch_discover_tests(ax_tests_assets)

add_executable(ax_tests_editor_core unit/editor_core_tests.cpp)
target_link_libraries(ax_tests_editor_core PRIVATE
    ax_core ax_math ax_render ax_scene ax_editor_core ax_assets Catch2::Catch2WithMain)
ax_apply_warnings(ax_tests_editor_core)
target_compile_definitions(ax_tests_editor_core PRIVATE
    AX_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
if(MSVC AND AX_WARNINGS_AS_ERRORS)
    target_compile_options(ax_tests_editor_core PRIVATE /WX-)
endif()
catch_discover_tests(ax_tests_editor_core)

if(AX_ENABLE_PHYSICS)
    add_executable(ax_tests_physics unit/physics_tests.cpp)
    target_link_libraries(ax_tests_physics PRIVATE
        ax_core ax_math ax_scene ax_physics Catch2::Catch2WithMain)
    ax_apply_warnings(ax_tests_physics)
    if(MSVC AND AX_WARNINGS_AS_ERRORS)
        target_compile_options(ax_tests_physics PRIVATE /WX-)
    endif()
    catch_discover_tests(ax_tests_physics)
endif()

if(AX_ENABLE_AUDIO)
    add_executable(ax_tests_audio unit/audio_tests.cpp)
    target_link_libraries(ax_tests_audio PRIVATE
        ax_core ax_math ax_scene ax_audio Catch2::Catch2WithMain)
    ax_apply_warnings(ax_tests_audio)
    if(MSVC AND AX_WARNINGS_AS_ERRORS)
        target_compile_options(ax_tests_audio PRIVATE /WX-)
    endif()
    catch_discover_tests(ax_tests_audio)
endif()

if(AX_ENABLE_NET)
    add_executable(ax_tests_net unit/net_tests.cpp)
    target_link_libraries(ax_tests_net PRIVATE
        ax_core ax_math ax_scene ax_net Catch2::Catch2WithMain)
    ax_apply_warnings(ax_tests_net)
    if(MSVC AND AX_WARNINGS_AS_ERRORS)
        target_compile_options(ax_tests_net PRIVATE /WX-)
    endif()
    catch_discover_tests(ax_tests_net)
endif()

if(AX_ENABLE_LOGIC)
    add_library(ax_test_game_module SHARED modules/test_game_module.cpp)
    target_include_directories(ax_test_game_module PRIVATE
        ${CMAKE_SOURCE_DIR}/engine/logic/include)

    add_library(ax_test_bad_module SHARED modules/test_game_module.cpp)
    target_include_directories(ax_test_bad_module PRIVATE
        ${CMAKE_SOURCE_DIR}/engine/logic/include)
    target_compile_definitions(ax_test_bad_module PRIVATE AX_TEST_BAD_ABI=1)

    add_executable(ax_tests_logic unit/logic_tests.cpp)
    target_link_libraries(ax_tests_logic PRIVATE
        ax_core ax_math ax_scene ax_logic Catch2::Catch2WithMain)
    target_compile_definitions(ax_tests_logic PRIVATE
        AX_TEST_MODULE_PATH="$<TARGET_FILE:ax_test_game_module>"
        AX_TEST_BAD_MODULE_PATH="$<TARGET_FILE:ax_test_bad_module>")
    add_dependencies(ax_tests_logic ax_test_game_module ax_test_bad_module)
    ax_apply_warnings(ax_tests_logic)
    if(MSVC AND AX_WARNINGS_AS_ERRORS)
        target_compile_options(ax_tests_logic PRIVATE /WX-)
    endif()
    catch_discover_tests(ax_tests_logic)
endif()

# 集成测试：WARP 设备 + 离屏 RT + 像素读回（AC-05），仅 Windows + 渲染后端
if(WIN32 AND AX_ENABLE_RENDER)
    add_executable(ax_it_render_smoke_warp integration/render_smoke_warp.cpp)
    target_link_libraries(ax_it_render_smoke_warp PRIVATE
        ax_core ax_render ax_render_d3d11 Catch2::Catch2WithMain)
    ax_apply_warnings(ax_it_render_smoke_warp)
    if(MSVC AND AX_WARNINGS_AS_ERRORS)
        target_compile_options(ax_it_render_smoke_warp PRIVATE /WX-)
    endif()
    catch_discover_tests(ax_it_render_smoke_warp)
endif()
