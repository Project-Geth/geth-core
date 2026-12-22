@echo off
REM Build the Project Geth UE editor target.
REM Set GETH_UE_ROOT to override the engine install path.
setlocal
if "%GETH_UE_ROOT%"=="" set "GETH_UE_ROOT=%USERPROFILE%\Epic Games\UE_5.9"
set "PROJ=%~dp0Project_Geth\Project_Geth.uproject"

if not exist "%PROJ%" (
  echo ERROR: project not found at "%PROJ%"
  exit /b 2
)
if not exist "%GETH_UE_ROOT%\Engine\Build\BatchFiles\Build.bat" (
  echo ERROR: engine not found at "%GETH_UE_ROOT%". Set GETH_UE_ROOT.
  exit /b 2
)

call "%GETH_UE_ROOT%\Engine\Build\BatchFiles\Build.bat" Project_GethEditor Win64 Development -Project="%PROJ%" -WaitMutex
set "RC=%ERRORLEVEL%"
echo UBT_EXIT=%RC%
endlocal & exit /b %RC%