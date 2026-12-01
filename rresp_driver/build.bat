@echo off
setlocal

set WDK=D:\Windows Kits\10
set VER=10.0.28000.0
set MSVC=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64

if not exist x64\Release mkdir x64\Release

"%MSVC%\cl.exe" ^
  /kernel /GS- /O2 /W3 /WX- /Zc:wchar_t /Zc:forScope /Zc:inline ^
  /D NDEBUG /D _WIN64 /D _AMD64_ /D AMD64 /D WINNT ^
  /FI"%WDK%\Include\%VER%\shared\warning.h" ^
  /I"%WDK%\Include\%VER%\km" ^
  /I"%WDK%\Include\%VER%\shared" ^
  /nodefaultlib /c ^
  /Fo"x64\Release\rresp_driver.obj" ^
  rresp_driver.cpp

if %ERRORLEVEL% neq 0 ( echo [-] COMPILE FAILED & exit /b 1 )

"%MSVC%\link.exe" ^
  /DRIVER /KERNEL /NODEFAULTLIB /SUBSYSTEM:NATIVE ^
  /ENTRY:DriverEntry /ALIGN:0x1000 ^
  /OUT:"x64\Release\rresp_driver.sys" ^
  "%WDK%\Lib\%VER%\km\x64\ntoskrnl.lib" ^
  "%WDK%\Lib\%VER%\km\x64\BufferOverflowFastFailK.lib" ^
  "x64\Release\rresp_driver.obj"

if exist x64\Release\rresp_driver.sys (
    echo [+] BUILD OK : x64\Release\rresp_driver.sys
) else (
    echo [-] LINK FAILED
)