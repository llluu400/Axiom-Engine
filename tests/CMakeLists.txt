include(Catch)

add_executable(stringra_tests_core unit/core_tests.cpp)
target_link_libraries(stringra_tests_core PRIVATE stringra_core Catch2::Catch2WithMain)
stringra_apply_warnings(stringra_tests_core)
# 测试目标包含第三方测试框架头，避免其告警触发 /WX 导致构建失败。
if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
    target_compile_options(stringra_tests_core PRIVATE /WX-)
endif()
catch_discover_tests(stringra_tests_core)

add_executable(stringra_tests_math unit/math_tests.cpp)
target_link_libraries(stringra_tests_math PRIVATE stringra_core stringra_math Catch2::Catch2WithMain)
stringra_apply_warnings(stringra_tests_math)
if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
    target_compile_options(stringra_tests_math PRIVATE /WX-)
endif()
catch_discover_tests(stringra_tests_math)

add_executable(stringra_tests_render unit/render_tests.cpp)
target_link_libraries(stringra_tests_render PRIVATE stringra_core stringra_render Catch2::Catch2WithMain)
stringra_apply_warnings(stringra_tests_render)
if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
    target_compile_options(stringra_tests_render PRIVATE /WX-)
endif()
catch_discover_tests(stringra_tests_render)

add_executable(stringra_tests_scene unit/scene_tests.cpp)
target_link_libraries(stringra_tests_scene PRIVATE stringra_core stringra_math stringra_scene Catch2::Catch2WithMain)
stringra_apply_warnings(stringra_tests_scene)
if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
    target_compile_options(stringra_tests_scene PRIVATE /WX-)
endif()
catch_discover_tests(stringra_tests_scene)

add_executable(stringra_tests_assets unit/assets_tests.cpp)
target_link_libraries(stringra_tests_assets PRIVATE stringra_core stringra_assets Catch2::Catch2WithMain)
stringra_apply_warnings(stringra_tests_assets)
if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
    target_compile_options(stringra_tests_assets PRIVATE /WX-)
endif()
catch_discover_tests(stringra_tests_assets)

add_executable(stringra_tests_editor_core unit/editor_core_tests.cpp)
target_link_libraries(stringra_tests_editor_core PRIVATE
    stringra_core stringra_math stringra_render stringra_scene stringra_editor_core stringra_assets Catch2::Catch2WithMain)
stringra_apply_warnings(stringra_tests_editor_core)
target_compile_definitions(stringra_tests_editor_core PRIVATE
    STRINGRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
    target_compile_options(stringra_tests_editor_core PRIVATE /WX-)
endif()
catch_discover_tests(stringra_tests_editor_core)

if(STRINGRA_ENABLE_PHYSICS)
    add_executable(stringra_tests_physics unit/physics_tests.cpp)
    target_link_libraries(stringra_tests_physics PRIVATE
        stringra_core stringra_math stringra_scene stringra_physics Catch2::Catch2WithMain)
    stringra_apply_warnings(stringra_tests_physics)
    if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
        target_compile_options(stringra_tests_physics PRIVATE /WX-)
    endif()
    catch_discover_tests(stringra_tests_physics)
endif()

if(STRINGRA_ENABLE_AUDIO)
    add_executable(stringra_tests_audio unit/audio_tests.cpp)
    target_link_libraries(stringra_tests_audio PRIVATE
        stringra_core stringra_math stringra_scene stringra_audio Catch2::Catch2WithMain)
    stringra_apply_warnings(stringra_tests_audio)
    if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
        target_compile_options(stringra_tests_audio PRIVATE /WX-)
    endif()
    catch_discover_tests(stringra_tests_audio)
endif()

if(STRINGRA_ENABLE_NET)
    add_executable(stringra_tests_net unit/net_tests.cpp)
    target_link_libraries(stringra_tests_net PRIVATE
        stringra_core stringra_math stringra_scene stringra_net Catch2::Catch2WithMain)
    stringra_apply_warnings(stringra_tests_net)
    if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
        target_compile_options(stringra_tests_net PRIVATE /WX-)
    endif()
    catch_discover_tests(stringra_tests_net)
endif()

if(STRINGRA_ENABLE_LOGIC)
    add_library(stringra_test_game_module SHARED modules/test_game_module.cpp)
    target_include_directories(stringra_test_game_module PRIVATE
        ${CMAKE_SOURCE_DIR}/engine/logic/include)

    add_library(stringra_test_bad_module SHARED modules/test_game_module.cpp)
    target_include_directories(stringra_test_bad_module PRIVATE
        ${CMAKE_SOURCE_DIR}/engine/logic/include)
    target_compile_definitions(stringra_test_bad_module PRIVATE STRINGRA_TEST_BAD_ABI=1)

    add_executable(stringra_tests_logic unit/logic_tests.cpp)
    target_link_libraries(stringra_tests_logic PRIVATE
        stringra_core stringra_math stringra_scene stringra_logic Catch2::Catch2WithMain)
    target_compile_definitions(stringra_tests_logic PRIVATE
        STRINGRA_TEST_MODULE_PATH="$<TARGET_FILE:stringra_test_game_module>"
        STRINGRA_TEST_BAD_MODULE_PATH="$<TARGET_FILE:stringra_test_bad_module>")
    add_dependencies(stringra_tests_logic stringra_test_game_module stringra_test_bad_module)
    stringra_apply_warnings(stringra_tests_logic)
    if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
        target_compile_options(stringra_tests_logic PRIVATE /WX-)
    endif()
    catch_discover_tests(stringra_tests_logic)
endif()

# 集成测试：WARP 设备 + 离屏 RT + 像素读回（AC-05），仅 Windows + 渲染后端
if(WIN32 AND STRINGRA_ENABLE_RENDER)
    add_executable(stringra_it_render_smoke_warp integration/render_smoke_warp.cpp)
    target_link_libraries(stringra_it_render_smoke_warp PRIVATE
        stringra_core stringra_render stringra_render_d3d11 Catch2::Catch2WithMain)
    stringra_apply_warnings(stringra_it_render_smoke_warp)
    if(MSVC AND STRINGRA_WARNINGS_AS_ERRORS)
        target_compile_options(stringra_it_render_smoke_warp PRIVATE /WX-)
    endif()
    catch_discover_tests(stringra_it_render_smoke_warp)
endif()
