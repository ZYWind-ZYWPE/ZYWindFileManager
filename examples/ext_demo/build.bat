@echo off
chcp 936 >nul 2>&1
setlocal
rem ============================================================
rem  ext_demo.dll 编译脚本（与外置扩展接口 zywfm_ext.h 配套）
rem  用法： build.bat            -> 编译 x64 Release 到本目录 ext_demo.dll
rem          build.bat x86        -> 编译 x86 (32 位 PE) 版本
rem ============================================================
set "ARCH=x64"
if /i "%~1"=="x86" set "ARCH=x86"

set "VSDIR=C:\Program Files\Microsoft Visual Studio\18\Community"
set "MSVC=%VSDIR%\VC\Tools\MSVC\14.52.37025"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.28000.0"

if /i "%ARCH%"=="x86" (
  set "BINDIR=%MSVC%\bin\Hostx64\x86"
  set "MSVCLIB=%MSVC%\lib\x86"
  set "SDKLIB=%SDK%\Lib\%SDKVER%\ucrt\x86;%SDK%\Lib\%SDKVER%\um\x86"
  set "MACH=X86"
) else (
  set "BINDIR=%MSVC%\bin\Hostx64\x64"
  set "MSVCLIB=%MSVC%\lib\x64"
  set "SDKLIB=%SDK%\Lib\%SDKVER%\ucrt\x64;%SDK%\Lib\%SDKVER%\um\x64"
  set "MACH=X64"
)

pushd "%~dp0"
set "PATH=%BINDIR%;%PATH%"
set "INCLUDE=%MSVC%\include;%SDK%\Include\%SDKVER%\ucrt;%SDK%\Include\%SDKVER%\um;%SDK%\Include\%SDKVER%\shared;..\..\src"
set "LIB=%MSVCLIB%;%SDKLIB%"

cl /nologo /std:c++17 /utf-8 /EHsc /W3 /LD /MT /O2 /DNDEBUG /DUNICODE /D_UNICODE ^
   ext_demo.cpp /Fe:ext_demo.dll ^
   user32.lib kernel32.lib
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
  echo [!] 编译失败，退出码 %RC%
  popd
  exit /b %RC%
)
echo [+] 已生成 %~dp0ext_demo.dll
popd
endlocal
exit /b 0