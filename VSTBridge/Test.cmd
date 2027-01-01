@echo off
setlocal EnableDelayedExpansion

echo ============================================
echo  VSTBridge Test / Diagnostics
echo ============================================
echo.

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "DST=C:\VSTBridge"
set "APO=C:\Program Files\EqualizerAPO"
set "APOVST=%APO%\VSTPlugins"
set "PS=powershell -NoProfile -ExecutionPolicy Bypass"

echo --- Environment ---
echo Computer: %COMPUTERNAME%
ver
echo.

echo --- xtajit (x64 emulation) ---
if exist "C:\Windows\System32\xtajit.dll" (
    echo [OK] C:\Windows\System32\xtajit.dll exists
    %PS% -File "%ROOT%\Test-Arch.ps1" "C:\Windows\System32\xtajit.dll"
) else (
    echo [WARN] xtajit.dll not found at expected path. x64 emulation may be missing.
)
echo.

echo --- Equalizer APO ---
if exist "%APO%\EqualizerAPO.dll" (
    echo [OK] %APO%\EqualizerAPO.dll
    %PS% -File "%ROOT%\Test-Arch.ps1" "%APO%\EqualizerAPO.dll"
) else (
    echo [MISS] %APO%\EqualizerAPO.dll
)
if exist "%APO%\Editor.exe" (
    echo [OK] %APO%\Editor.exe
    %PS% -File "%ROOT%\Test-Arch.ps1" "%APO%\Editor.exe"
) else (
    echo [MISS] %APO%\Editor.exe
)
echo.

echo --- Target VST (basiQ.dll) ---
if exist "%APOVST%\basiQ.dll" (
    echo [OK] %APOVST%\basiQ.dll
    %PS% -File "%ROOT%\Test-Arch.ps1" "%APOVST%\basiQ.dll"
) else (
    echo [MISS] %APOVST%\basiQ.dll
)
echo.

echo --- Bridge binaries ---
if exist "%ROOT%\bin\VstBridgeHost_x64.exe" (
    echo [OK] %ROOT%\bin\VstBridgeHost_x64.exe
    %PS% -File "%ROOT%\Test-Arch.ps1" "%ROOT%\bin\VstBridgeHost_x64.exe"
) else if exist "%DST%\VstBridgeHost_x64.exe" (
    echo [OK] %DST%\VstBridgeHost_x64.exe
    %PS% -File "%ROOT%\Test-Arch.ps1" "%DST%\VstBridgeHost_x64.exe"
) else (
    echo [MISS] VstBridgeHost_x64.exe not built yet. Run Build.cmd.
)
if exist "%ROOT%\bin\VstBridgeProxy_ARM64.dll" (
    echo [OK] %ROOT%\bin\VstBridgeProxy_ARM64.dll
    %PS% -File "%ROOT%\Test-Arch.ps1" "%ROOT%\bin\VstBridgeProxy_ARM64.dll"
) else if exist "%DST%\VstBridgeProxy_ARM64.dll" (
    echo [OK] %DST%\VstBridgeProxy_ARM64.dll
    %PS% -File "%ROOT%\Test-Arch.ps1" "%DST%\VstBridgeProxy_ARM64.dll"
) else (
    echo [MISS] VstBridgeProxy_ARM64.dll not built yet. Run Build.cmd.
)
echo.

echo --- bridge.ini ---
if exist "%ROOT%\bridge.ini" (
    echo [OK] %ROOT%\bridge.ini
    type "%ROOT%\bridge.ini"
) else if exist "%DST%\bridge.ini" (
    echo [OK] %DST%\bridge.ini
    type "%DST%\bridge.ini"
) else (
    echo [MISS] bridge.ini
)
echo.

echo --- Quick host smoke test (manual) ---
echo This will attempt to start the x64 host for 5 seconds to see if it loads basiQ.
echo Close this window if it hangs.
set "HOSTEXE=%ROOT%\bin\VstBridgeHost_x64.exe"
if not exist "%HOSTEXE%" set "HOSTEXE=%DST%\VstBridgeHost_x64.exe"
set "TARGETVST=%APOVST%\basiQ.dll"
if exist "%HOSTEXE%" (
    if exist "%TARGETVST%" (
        echo Starting: "%HOSTEXE%" --instance basiQ --target "%TARGETVST%"
        start "" /B "%HOSTEXE%" --instance basiQ --target "%TARGETVST%"
        timeout /t 3 /nobreak >nul
        tasklist /FI "IMAGENAME eq VstBridgeHost_x64.exe" 2>nul | find /I "VstBridgeHost_x64.exe"
        if !errorlevel!==0 (
            echo [OK] Host process is running.
            echo Stopping host...
            taskkill /IM VstBridgeHost_x64.exe /F >nul 2>nul
        ) else (
            echo [WARN] Host process not found after start. Check %%TEMP%%\VSTBridgeHost.log
        )
    ) else (
        echo [SKIP] Target VST not found: %TARGETVST%
    )
) else (
    echo [SKIP] Host exe not found.
)
echo.

echo --- Logs (if any) ---
if exist "%TEMP%\VSTBridgeHost.log" (
    echo === %TEMP%\VSTBridgeHost.log (last 40 lines) ===
    powershell -NoProfile -Command "Get-Content -LiteralPath $env:TEMP\VSTBridgeHost.log -Tail 40"
) else (
    echo No host log found at %TEMP%\VSTBridgeHost.log
)
echo.
if exist "%TEMP%\VSTBridgeProxy.log" (
    echo === %TEMP%\VSTBridgeProxy.log (last 40 lines) ===
    powershell -NoProfile -Command "Get-Content -LiteralPath $env:TEMP\VSTBridgeProxy.log -Tail 40"
) else (
    echo No proxy log found at %TEMP%\VSTBridgeProxy.log
)

echo.
echo === Test complete ===
echo Review the output above. A successful smoke test means the x64 host can
echo load basiQ.dll on this PocketNT system (x64 emulation works for the VST).
echo.
pause
exit /b 0
