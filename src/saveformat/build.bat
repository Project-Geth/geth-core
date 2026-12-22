@echo off
REM Project Geth - build the save-format round-trip harness with MSVC.
REM Finds Visual Studio via vswhere, then compiles rt_main.cpp.
REM
REM Usage:  build.bat [savefile ...]
REM         (no args builds only; with args it also runs the harness)
REM
REM Note: uses goto labels instead of parenthesized blocks, because
REM %ProgramFiles(x86)% expands to a path containing "(x86)" and the
REM closing paren breaks cmd's block parsing ("was unexpected at this
REM time" on the following redirect).
setlocal

set "HERE=%~dp0"
pushd "%HERE%"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" goto :vswhere_found
echo build.bat: vswhere not found at "%VSWHERE%" 1>&2
popd
exit /b 1

:vswhere_found
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if defined VSPATH goto :vs_found
echo build.bat: no Visual Studio installation with the MSVC x64 toolset 1>&2
popd
exit /b 1

:vs_found
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if not errorlevel 1 goto :vcvars_ok
echo build.bat: vcvars64.bat failed 1>&2
popd
exit /b 1

:vcvars_ok
cl /nologo /EHsc /O2 /std:c++17 /W3 /D_CRT_SECURE_NO_WARNINGS rt_main.cpp /Fe:rt.exe
set "RC=%ERRORLEVEL%"
if "%RC%"=="0" goto :build_ok
echo BUILD_EXIT=%RC% 1>&2
popd
exit /b %RC%

:build_ok
echo BUILD_EXIT=0

if "%~1"=="" goto :no_args
rt.exe %*
set "RT=%ERRORLEVEL%"
echo RT_EXIT=%RT%
popd
exit /b %RT%

:no_args
popd
exit /b 0