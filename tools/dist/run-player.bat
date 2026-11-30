@echo off
chcp 65001 >nul
rem Axiom Engine 播放器启动脚本（请放在便携包根目录）。
setlocal
cd /d "%~dp0"

if not exist "%~dp0axiom_player.exe" (
    echo [run-player] 未找到 axiom_player.exe。
    echo [run-player] 请完整解压发布包后重试。
    pause
    exit /b 1
)

if "%~1"=="" (
    echo 用法: run-player.bat ^<项目文件^> [其他参数]
    echo 示例: run-player.bat samples\minimal\minimal.axproject.json
    pause
    exit /b 1
)

"%~dp0axiom_player.exe" %*
set "AXIOM_EXIT=%ERRORLEVEL%"
if not "%AXIOM_EXIT%"=="0" (
    echo.
    echo [run-player] 运行结束，退出码 %AXIOM_EXIT%。
    echo [run-player] 日志目录: %LOCALAPPDATA%\Axiom\Logs
    pause
)
endlocal & exit /b %AXIOM_EXIT%
