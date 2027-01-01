@echo off
setlocal EnableExtensions

echo ============================================
echo  VSTBridge Build Script (PocketNT / Windows)
echo ============================================
echo.

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "SRC=%ROOT%\src"
set "OUT=%ROOT%\bin"
if not exist "%OUT%" mkdir "%OUT%"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VCVARS="
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.Tools.ARM64 -property installationPath`) do (
        set "VSROOT=%%i"
    )
)
if defined VSROOT (
    if exist "%VSROOT%\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARS=%VSROOT%\VC\Auxiliary\Build\vcvarsall.bat"
)
if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat"

if not defined VCVARS (
    echo [ERROR] Visual Studio C++ Build Tools with x64 and ARM64 support are required.
    exit /b 1
)

echo [OK] Using vcvars: %VCVARS%
echo.

echo --- Building x64 host ---
call "%VCVARS%" x64
if errorlevel 1 ( echo [ERROR] vcvars x64 failed & exit /b 1 )
if /I not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo [ERROR] Expected an x64 MSVC environment, got "%VSCMD_ARG_TGT_ARCH%".
    exit /b 1
)
set "SDK_VERSION=%WindowsSDKLibVersion%"
if "%SDK_VERSION:~-1%"=="\" set "SDK_VERSION=%SDK_VERSION:~0,-1%"
where cl.exe >nul 2>nul
if errorlevel 1 ( echo [ERROR] x64 cl.exe was not found & exit /b 1 )
if not exist "%VCToolsInstallDir%lib\x64\libcmt.lib" (
    echo [ERROR] x64 MSVC CRT libraries are missing.
    exit /b 1
)
if not exist "%WindowsSdkDir%Lib\%SDK_VERSION%\um\x64\kernel32.lib" (
    echo [ERROR] x64 Windows SDK libraries are missing.
    exit /b 1
)
if not exist "%WindowsSdkDir%Lib\%SDK_VERSION%\ucrt\x64\ucrt.lib" (
    echo [ERROR] x64 Windows SDK UCRT libraries are missing.
    exit /b 1
)
set "HOST_OBJ=%OUT%\host_main.obj"
if exist "%HOST_OBJ%" del /f /q "%HOST_OBJ%"
if exist "%HOST_OBJ%" (
    echo [ERROR] Could not remove stale host_main.obj.
    exit /b 1
)
pushd "%OUT%"
echo [x64 compile] "%SRC%\host_main.cpp" to "%HOST_OBJ%"
cl.exe /nologo /std:c++17 /O2 /MT /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I"%SRC%" /c "%SRC%\host_main.cpp" /Fo"%HOST_OBJ%"
set "HOST_ERR=%errorlevel%"
if not "%HOST_ERR%"=="0" (
    popd
    echo [ERROR] Host compilation failed.
    exit /b 1
)
dumpbin.exe /nologo /headers "%HOST_OBJ%" | findstr /C:"8664 machine (x64)" >nul
if errorlevel 1 (
    popd
    echo [ERROR] host_main.obj is not an x64 object.
    exit /b 1
)
echo [x64 link] "%HOST_OBJ%" to "%OUT%\VstBridgeHost_x64.exe"
link.exe /nologo /MACHINE:X64 /LIBPATH:"%VCToolsInstallDir%lib\x64" /LIBPATH:"%WindowsSdkDir%Lib\%SDK_VERSION%\ucrt\x64" /LIBPATH:"%WindowsSdkDir%Lib\%SDK_VERSION%\um\x64" /OUT:"%OUT%\VstBridgeHost_x64.exe" "%HOST_OBJ%" kernel32.lib user32.lib
set "HOST_ERR=%errorlevel%"
popd
if not "%HOST_ERR%"=="0" ( echo [ERROR] Host build failed & exit /b 1 )
echo [OK] VstBridgeHost_x64.exe

echo.
echo --- Building ARM64 proxy ---
call "%VCVARS%" arm64
if errorlevel 1 ( echo [ERROR] vcvars arm64 failed. Install ARM64 build tools. & exit /b 1 )
if /I not "%VSCMD_ARG_TGT_ARCH%"=="arm64" (
    echo [ERROR] Expected an ARM64 MSVC environment, got "%VSCMD_ARG_TGT_ARCH%".
    exit /b 1
)
set "ARM64_TOOLS=%VCToolsInstallDir%bin\Hostx64\arm64"
set "ARM64_CL=%ARM64_TOOLS%\cl.exe"
set "ARM64_LINK=%ARM64_TOOLS%\link.exe"
set "ARM64_DUMPBIN=%VCToolsInstallDir%bin\Hostx64\x64\dumpbin.exe"
if not exist "%ARM64_CL%" (
    echo [ERROR] ARM64-targeting MSVC compiler was not found at "%ARM64_CL%".
    exit /b 1
)
if not exist "%ARM64_LINK%" (
    echo [ERROR] ARM64-targeting MSVC linker was not found at "%ARM64_LINK%".
    exit /b 1
)
if not exist "%ARM64_DUMPBIN%" (
    echo [ERROR] dumpbin.exe was not found at "%ARM64_DUMPBIN%".
    exit /b 1
)
set "SDK_VERSION=%WindowsSDKLibVersion%"
if "%SDK_VERSION:~-1%"=="\" set "SDK_VERSION=%SDK_VERSION:~0,-1%"
if not exist "%VCToolsInstallDir%lib\arm64\libcmt.lib" (
    echo [ERROR] ARM64 MSVC CRT libraries are missing from "%VCToolsInstallDir%lib\arm64".
    exit /b 1
)
if not exist "%VCToolsInstallDir%lib\arm64\libcpmt.lib" (
    echo [ERROR] ARM64 MSVC C++ runtime libraries are missing.
    exit /b 1
)
if not exist "%WindowsSdkDir%Lib\%SDK_VERSION%\um\arm64\kernel32.lib" (
    echo [ERROR] ARM64 Windows SDK libraries are missing.
    exit /b 1
)
if not exist "%WindowsSdkDir%Lib\%SDK_VERSION%\um\arm64\user32.lib" (
    echo [ERROR] ARM64 Windows SDK libraries are missing.
    exit /b 1
)
if not exist "%WindowsSdkDir%Lib\%SDK_VERSION%\ucrt\arm64\ucrt.lib" (
    echo [ERROR] ARM64 Windows SDK UCRT libraries are missing.
    exit /b 1
)
if exist "%OUT%\proxy_vst2.obj" del /f /q "%OUT%\proxy_vst2.obj"
if exist "%OUT%\proxy_vst2.obj" (
    echo [ERROR] Could not remove stale proxy_vst2.obj.
    exit /b 1
)
pushd "%OUT%"
echo [ARM64 compile] "%ARM64_CL%" /nologo /std:c++17 /O2 /MT /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I"%SRC%" /c "%SRC%\proxy_vst2.cpp" /Fo"%OUT%\proxy_vst2.obj"
"%ARM64_CL%" /nologo /std:c++17 /O2 /MT /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I"%SRC%" /c "%SRC%\proxy_vst2.cpp" /Fo"%OUT%\proxy_vst2.obj"
set "COMPILE_ERR=%errorlevel%"
if not "%COMPILE_ERR%"=="0" (
    popd
    echo [ERROR] ARM64 proxy compilation failed.
    exit /b 1
)
echo [ARM64 object verification] "%ARM64_DUMPBIN%" /nologo /headers "%OUT%\proxy_vst2.obj"
"%ARM64_DUMPBIN%" /nologo /headers "%OUT%\proxy_vst2.obj" | findstr /C:"AA64 machine (ARM64)" >nul
if errorlevel 1 (
    popd
    echo [ERROR] proxy_vst2.obj is not an ARM64 object.
    exit /b 1
)
echo [ARM64 link] "%ARM64_LINK%" /nologo /DLL /MACHINE:ARM64 /LIBPATH:"%VCToolsInstallDir%lib\arm64" /LIBPATH:"%WindowsSdkDir%Lib\%SDK_VERSION%\ucrt\arm64" /LIBPATH:"%WindowsSdkDir%Lib\%SDK_VERSION%\um\arm64" /OUT:"%OUT%\VstBridgeProxy_ARM64.dll" /DEF:"%ROOT%\proxy.def" "%OUT%\proxy_vst2.obj" kernel32.lib user32.lib
"%ARM64_LINK%" /nologo /DLL /MACHINE:ARM64 /LIBPATH:"%VCToolsInstallDir%lib\arm64" /LIBPATH:"%WindowsSdkDir%Lib\%SDK_VERSION%\ucrt\arm64" /LIBPATH:"%WindowsSdkDir%Lib\%SDK_VERSION%\um\arm64" /OUT:"%OUT%\VstBridgeProxy_ARM64.dll" /DEF:"%ROOT%\proxy.def" "%OUT%\proxy_vst2.obj" kernel32.lib user32.lib
set "PROXY_ERR=%errorlevel%"
popd
if not "%PROXY_ERR%"=="0" ( echo [ERROR] Proxy build failed & exit /b 1 )
echo [OK] VstBridgeProxy_ARM64.dll

echo.
echo === Verify PE architectures ===
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Test-Arch.ps1" -Path "%OUT%\VstBridgeHost_x64.exe" -ExpectedMachine "0x8664"
if errorlevel 1 ( echo [ERROR] Host is not AMD64 & exit /b 1 )
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Test-Arch.ps1" -Path "%OUT%\VstBridgeProxy_ARM64.dll" -ExpectedMachine "0xAA64"
if errorlevel 1 ( echo [ERROR] Proxy is not ARM64 & exit /b 1 )
dumpbin.exe /nologo /exports "%OUT%\VstBridgeProxy_ARM64.dll" | findstr /C:"VSTPluginMain" >nul
if errorlevel 1 ( echo [ERROR] VSTPluginMain export is missing & exit /b 1 )
echo.
echo Build, architecture, and VST2 export verification passed.
exit /b 0
