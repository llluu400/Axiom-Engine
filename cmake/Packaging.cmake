# ---------------------------------------------------------------------------
# M10 发布打包：静态 CRT（/MT）+ x64-windows-static，无 VC redist 依赖。
# 主产物为 dist/axiom-mvp-<version>-portable.zip；SHA256/符号包/安装器由
# tools/package.ps1 生成。安装布局：
#   axiom-mvp-<ver>/
#     axiom_editor.exe  axiom_player.exe  axiom_server.exe
#     run-editor.bat  run-player.bat  verify.ps1  manifest.json （A2/A3，解压即用）
#     samples/hello_scene/...   （含预构建的 Library/Modules）
#     docs/ENGINE_MANUAL.md  README.md  THIRD_PARTY_NOTICES.md
#     licenses/
# ---------------------------------------------------------------------------

install(TARGETS axiom_editor
    RUNTIME DESTINATION .
    BUNDLE DESTINATION .)

if(TARGET axiom_player)
    install(TARGETS axiom_player RUNTIME DESTINATION .)
endif()

# M9：专用服务器可执行文件。
if(TARGET axiom_server)
    install(TARGETS axiom_server RUNTIME DESTINATION .)
endif()

install(FILES
    "${CMAKE_SOURCE_DIR}/assets/icon/axiom.png"
    DESTINATION .)

# A2/A3：解压即用入口（一键启动 + 完整性校验）。
install(FILES
    "${CMAKE_SOURCE_DIR}/tools/dist/run-editor.bat"
    "${CMAKE_SOURCE_DIR}/tools/dist/run-player.bat"
    "${CMAKE_SOURCE_DIR}/tools/dist/verify.ps1"
    DESTINATION .)

install(FILES
    "${CMAKE_SOURCE_DIR}/README.md"
    "${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
    "${CMAKE_SOURCE_DIR}/docs/ENGINE_MANUAL.md"
    DESTINATION .)

install(DIRECTORY "${CMAKE_SOURCE_DIR}/samples/hello_scene"
    DESTINATION samples
    PATTERN "Library/ModuleBuild" EXCLUDE)

install(DIRECTORY "${CMAKE_SOURCE_DIR}/samples/minimal"
    DESTINATION samples
    PATTERN "Library/ModuleBuild" EXCLUDE)

install(DIRECTORY "${CMAKE_SOURCE_DIR}/licenses/"
    DESTINATION licenses)

set(CPACK_PACKAGE_NAME "AxiomMVP")
set(CPACK_PACKAGE_VENDOR "Axiom Engine")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Axiom Engine MVP (editor + samples)")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "axiom-mvp-${PROJECT_VERSION}-portable")
set(CPACK_GENERATOR "ZIP")
set(CPACK_OUTPUT_FILE_PREFIX "${CMAKE_SOURCE_DIR}/dist")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}")

include(CPack)
