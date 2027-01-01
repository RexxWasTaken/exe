@echo off
setlocal

echo ============================================
echo  VSTBridge Uninstall
echo ============================================
echo.

net session >nul 2>nul
if %errorlevel% neq 0 (
    echo [!] Please run as Administrator.
    pause
    exit /b 1
)

set "DST=C:\VSTBridge"
set "APOVST=C:\Program Files\EqualizerAPO\VSTPlugins"

echo [1/4] Stopping host process...
taskkill /IM VstBridgeHost_x64.exe /F >nul 2>nul

echo [2/4] Removing proxy DLL from E-APO VSTPlugins (only our file)...
if exist "%APOVST%\VstBridgeProxy_ARM64.dll" (
    del /F /Q "%APOVST%\VstBridgeProxy_ARM64.dll"
    echo [OK] Removed %APOVST%\VstBridgeProxy_ARM64.dll
) else (
    echo [OK] Proxy DLL not found in E-APO folder (nothing to remove)
)

echo [3/4] Removing C:\VSTBridge (our files only)...
echo This will delete %DST%.
choice /M "Delete %DST% completely"
if errorlevel 2 (
    echo Skipped deleting %DST%.
) else (
    rmdir /S /Q "%DST%"
    echo [OK] Removed %DST%
)

echo [4/4] Done.
echo.
echo IMPORTANT: Remove the VSTPlugin line from your E-APO config.txt if you added it.
echo Then restart audio service: net stop audiosrv ^& net start audiosrv
echo.
pause
exit /b 0
