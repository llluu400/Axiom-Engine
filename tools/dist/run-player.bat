@echo off
rem Axiom Engine portable player launcher (A3).
rem Example: run-player.bat --project samples\hello_scene\hello_scene.axproj
setlocal
cd /d "%~dp0"

if not exist "axiom_player.exe" (
    echo [Axiom] axiom_player.exe not found in "%~dp0".
    echo [Axiom] Please extract the whole portable zip before running.
    pause
    exit /b 1
)

if "%~1"=="" (
    echo [Axiom] Usage: run-player.bat --project samples\hello_scene\hello_scene.axproj
    echo [Axiom]        Add --frames 200 for automated smoke runs ^(no error dialog^).
)

axiom_player.exe %*
set "AXIOM_RC=%ERRORLEVEL%"
if not "%AXIOM_RC%"=="0" (
    echo.
    echo [Axiom] Player exited with code %AXIOM_RC%.
    echo [Axiom] Logs: %LOCALAPPDATA%\Axiom\Logs
    pause
)
exit /b %AXIOM_RC%
