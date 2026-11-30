@echo off
chcp 65001 >nul
rem Axiom Engine 编辑器启动脚本（请放在便携包根目录）。
setlocal
cd /d "%~dp0"

if not exist "%~dp0axiom_editor.exe" (
    echo [run-editor] 未找到 axiom_editor.exe。
    echo [run-editor] 请完整解压发布包后重试。
    pause
    exit /b 1
)

"%~dp0axiom_editor.exe" %*
set "AXIOM_EXIT=%ERRORLEVEL%"
if not "%AXIOM_EXIT%"=="0" (
    echo.
    echo [run-editor] 运行结束，退出码 %AXIOM_EXIT%。
    echo [run-editor] 日志目录: %LOCALAPPDATA%\Axiom\Logs
    pause
)
endlocal & exit /b %AXIOM_EXIT%
