@echo off
REM Project Geth - build the save-format round-trip harness with MSVC.
REM Finds Visual Studio via vswhere, then compiles rt_main.cpp.
REM
REM Usage:  build.bat [savefile ...]
REM         (no args builds only; with args it also runs the harness)
setlocal

set "HERE=%~dp0"
pushd "%HERE%"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo build.bat: vswhere not found at "%VSWHERE%" >&2
  popd
  exit /b 1
)

for /f "usebackq tokens=*" %%i in (`"%VSWHERE" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH (
  echo build.bat: no Visual Studio installation with the MSVC x64 toolset >&2
  popd
  exit /b 1
)

call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
  echo build.bat: vcvars64.bat failed >&2
  popd
  exit /b 1
)

cl /nologo /EHsc /O2 /std:c++17 /W3 /D_CRT_SECURE_NO_WARNINGS rt_main.cpp /Fe:rt.exe
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
  echo BUILD_EXIT=%RC%
  popd
  exit /b %RC%
)
echo BUILD_EXIT=0

if "%~1"=="" (
  popd
  exit /b 0
)

rt.exe %*
set "RT=%ERRORLEVEL%"
echo RT_EXIT=%RT%
popd
exit /b %RT%