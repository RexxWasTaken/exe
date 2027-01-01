@echo off
setlocal EnableDelayedExpansion

echo ============================================
echo  VSTBridge Install (PocketNT / Windows ARM64)
echo ============================================
echo.
echo This script installs the VSTBridge proxy/host.
echo It does NOT modify Windows system DLLs and does NOT overwrite Equalizer APO binaries.
echo.

net session >nul 2>nul
if %errorlevel% neq 0 (
    echo [!] Please run as Administrator.
    echo     Right-click Install.cmd -^> Run as administrator.
    pause
    exit /b 1
)

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "DST=C:\VSTBridge"
set "APO=C:\Program Files\EqualizerAPO"
set "APOVST=%APO%\VSTPlugins"

echo [1/6] Creating directories...
if not exist "%DST%" mkdir "%DST%"
if not exist "%DST%\src" mkdir "%DST%\src"
if not exist "%DST%\config" mkdir "%DST%\config"
if not exist "%DST%\bin" mkdir "%DST%\bin"
if not exist "%DST%\docs" mkdir "%DST%\docs"

echo [2/6] Copying files to %DST% ...
copy /Y "%ROOT%\src\*" "%DST%\src\" >nul
copy /Y "%ROOT%\config\*" "%DST%\config\" >nul
copy /Y "%ROOT%\docs\*" "%DST%\docs\" >nul 2>nul
copy /Y "%ROOT%\bridge.ini" "%DST%\bridge.ini" >nul
copy /Y "%ROOT%\proxy.def" "%DST%\proxy.def" >nul
copy /Y "%ROOT%\CMakeLists.txt" "%DST%\CMakeLists.txt" >nul
copy /Y "%ROOT%\Build.cmd" "%DST%\Build.cmd" >nul
copy /Y "%ROOT%\Install.cmd" "%DST%\Install.cmd" >nul
copy /Y "%ROOT%\Uninstall.cmd" "%DST%\Uninstall.cmd" >nul
copy /Y "%ROOT%\Test.cmd" "%DST%\Test.cmd" >nul
copy /Y "%ROOT%\Start-Host.cmd" "%DST%\Start-Host.cmd" >nul
copy /Y "%ROOT%\Stop-Host.cmd" "%DST%\Stop-Host.cmd" >nul
copy /Y "%ROOT%\README.txt" "%DST%\README.txt" >nul
copy /Y "%ROOT%\Test-Arch.ps1" "%DST%\Test-Arch.ps1" >nul

if exist "%ROOT%\bin\VstBridgeHost_x64.exe" copy /Y "%ROOT%\bin\VstBridgeHost_x64.exe" "%DST%\VstBridgeHost_x64.exe" >nul
if exist "%ROOT%\bin\VstBridgeProxy_ARM64.dll" copy /Y "%ROOT%\bin\VstBridgeProxy_ARM64.dll" "%DST%\VstBridgeProxy_ARM64.dll" >nul
if exist "%ROOT%\bin\VstBridgeHost_x64.exe" copy /Y "%ROOT%\bin\VstBridgeHost_x64.exe" "%DST%\bin\VstBridgeHost_x64.exe" >nul
if exist "%ROOT%\bin\VstBridgeProxy_ARM64.dll" copy /Y "%ROOT%\bin\VstBridgeProxy_ARM64.dll" "%DST%\bin\VstBridgeProxy_ARM64.dll" >nul

echo [3/6] Checking Equalizer APO...
if not exist "%APO%" (
    echo [WARN] Equalizer APO not found at "%APO%".
    echo        Install E-APO first, then re-run.
) else (
    echo [OK] Found %APO%
)

echo [4/6] Installing proxy DLL into E-APO VSTPlugins folder (copy only, no overwrite of existing APO files)...
if exist "%APOVST%" (
    if exist "%DST%\VstBridgeProxy_ARM64.dll" (
        copy /Y "%DST%\VstBridgeProxy_ARM64.dll" "%APOVST%\VstBridgeProxy_ARM64.dll" >nul
        echo [OK] Copied VstBridgeProxy_ARM64.dll to %APOVST%
    ) else (
        echo [WARN] %DST%\VstBridgeProxy_ARM64.dll not found. Run Build.cmd first.
    )
) else (
    echo [WARN] %APOVST% not found.
)

echo [5/6] Setting permissions (read/execute for Users and LOCAL SERVICE)...
icacls "%DST%" /grant "NT AUTHORITY\LOCAL SERVICE:(OI)(CI)RX" /T >nul 2>nul
icacls "%DST%" /grant "BUILTIN\Users:(OI)(CI)RX" /T >nul 2>nul
icacls "%DST%" /grant "Administrators:(OI)(CI)F" /T >nul 2>nul
if exist "%APOVST%\VstBridgeProxy_ARM64.dll" (
    icacls "%APOVST%\VstBridgeProxy_ARM64.dll" /grant "NT AUTHORITY\LOCAL SERVICE:(R)" >nul 2>nul
    icacls "%APOVST%\VstBridgeProxy_ARM64.dll" /grant "BUILTIN\Users:(R)" >nul 2>nul
)

echo [6/6] Configuration reminder...
echo.
echo Add this line to your E-APO config (Configurator/Editor or config.txt):
echo.
echo   VSTPlugin: Library "C:\Program Files\EqualizerAPO\VSTPlugins\VstBridgeProxy_ARM64.dll"
echo.
echo Make sure %DST%\bridge.ini points to the real x64 VST:
echo   TargetVst=C:\Program Files\EqualizerAPO\VSTPlugins\basiQ.dll
echo.
echo Then restart the Windows Audio service (or reboot):
echo   net stop audiosrv ^& net start audiosrv
echo.
echo Install complete.
pause
exit /b 0
