@echo off
rem Axiom Engine portable launcher (A3).
rem Keeps the window open on startup failure so the error is readable.
setlocal
cd /d "%~dp0"

if not exist "axiom_editor.exe" (
    echo [Axiom] axiom_editor.exe not found in "%~dp0".
    echo [Axiom] Please extract the whole portable zip before running.
    pause
    exit /b 1
)

axiom_editor.exe %*
set "AXIOM_RC=%ERRORLEVEL%"
if not "%AXIOM_RC%"=="0" (
    echo.
    echo [Axiom] Editor exited with code %AXIOM_RC%.
    echo [Axiom] Logs: %LOCALAPPDATA%\Axiom\Logs
    pause
)
exit /b %AXIOM_RC%
