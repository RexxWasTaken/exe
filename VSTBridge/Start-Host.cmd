@echo off
setlocal
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "HOST=%ROOT%\VstBridgeHost_x64.exe"
if not exist "%HOST%" set "HOST=%ROOT%\bin\VstBridgeHost_x64.exe"
if not exist "%HOST%" (
    echo [ERROR] VstBridgeHost_x64.exe not found. Run Build.cmd first.
    pause
    exit /b 1
)

set "INI=%ROOT%\bridge.ini"
for /f "tokens=1,* delims==" %%A in ('findstr /I "^TargetVst=" "%INI%"') do set "TARGET=%%B"
for /f "tokens=1,* delims==" %%A in ('findstr /I "^InstanceName=" "%INI%"') do set "INST=%%B"
if "%INST%"=="" set "INST=basiQ"
if "%TARGET%"=="" set "TARGET=C:\Program Files\EqualizerAPO\VSTPlugins\basiQ.dll"

echo Starting VSTBridge host...
echo   Host: %HOST%
echo   Instance: %INST%
echo   Target: %TARGET%
start "" "%HOST%" --instance "%INST%" --target "%TARGET%"
echo Host launched. Check %%TEMP%%\VSTBridgeHost.log for details.
exit /b 0
