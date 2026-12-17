@echo off
setlocal
cd /d "%~dp0" || exit /b 1
if exist "portable.flag" (
    start "" "%~dp03DGameEngine.exe"
    exit /b
)
if "%~1"=="" if exist "out\build\windows-release\bin\3DGameEngine.exe" if exist "out\build\windows-release\bin\EngineRuntime.dll" (
    pushd "out\build\windows-release\bin"
    start "" "3DGameEngine.exe"
    popd
    exit /b
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0UtilitiesTools\Setup-Windows.ps1" %*
if errorlevel 1 (
    echo Setup interrupted. See the message above and run P.cmd again.
    pause
    exit /b 1
)
