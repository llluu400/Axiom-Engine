@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"

if not exist "stringra_player.exe" (
    echo [错误] 未找到 stringra_player.exe，请完整解压安装包后重试。
    pause
    exit /b 1
)

if "%~1"=="" (
    echo 用法: run-player.bat --project ^<项目文件^> [其他参数]
    echo 示例: run-player.bat --project samples\hello_scene\hello_scene.sgrproj
    echo.
    echo 其他参数: --scene --frames --duration --log-level --warp --null-audio 等
    pause
    exit /b 1
)

"stringra_player.exe" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo.
    echo [错误] stringra_player.exe 退出码 %RC%。
    echo 日志目录: %LOCALAPPDATA%\Stringra\Logs
    pause
)
exit /b %RC%
