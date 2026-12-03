@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"

if not exist "stringra_editor.exe" (
    echo [错误] 未找到 stringra_editor.exe，请完整解压安装包后重试。
    pause
    exit /b 1
)

"stringra_editor.exe" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo.
    echo [错误] stringra_editor.exe 退出码 %RC%。
    echo 日志目录: %LOCALAPPDATA%\Stringra\Logs
    pause
)
exit /b %RC%
