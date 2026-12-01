@echo off
setlocal

set SRC=D:\map\to_build\robrun_esp_final.cpp
set OUT=robrun_esp.exe
set ZHVCI_INC=D:\map\to_build\ZeroHVCI\ZeroHVCI
set WDK=D:\Windows Kits\10\Include\10.0.28000.0
set KM_BRIDGE=D:\map\to_build\km_bridge.cpp
set MSBUILD="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe"

echo [*] Recherche env MSVC...

for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    set VS_PATH=%%i
)

if not defined VS_PATH ( echo [-] Visual Studio introuvable. & pause & exit /b 1 )

call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 ( echo [-] vcvars64.bat failed. & pause & exit /b 1 )

echo [*] Compilation finale...

cl /std:c++17 /O2 /MT /EHsc /W0 ^
   /I"%ZHVCI_INC%" ^
   /I"%WDK%\shared" ^
   /I"%WDK%\um" ^
   /I"%WDK%\ucrt" ^
   /Fe:"%OUT%" "%SRC%" "%KM_BRIDGE%" ^
   d3d11.lib dxgi.lib user32.lib gdi32.lib psapi.lib kernel32.lib ntdll.lib ksuser.lib ksproxy.lib ^
   /link /subsystem:windows

if errorlevel 1 ( echo [-] Build failed & pause & exit /b 1 )
echo [+] Done : %OUT%
pause