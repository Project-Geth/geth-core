@echo off
REM Run the Project Geth save-format automation tests headless.
REM Set GETH_UE_ROOT to override the engine install path.
setlocal
if "%GETH_UE_ROOT%"=="" set "GETH_UE_ROOT=%USERPROFILE%\Epic Games\UE_5.9"
set "PROJ=%~dp0Project_Geth\Project_Geth.uproject"
set "LOG=%~dp0Project_Geth\Saved\GethSaveTests.log"

if not exist "%PROJ%" (
  echo ERROR: project not found at "%PROJ%"
  exit /b 2
)
if not exist "%GETH_UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" (
  echo ERROR: engine not found at "%GETH_UE_ROOT%". Set GETH_UE_ROOT.
  exit /b 2
)

"%GETH_UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%PROJ%" -ExecCmds="Automation RunTests ProjectGeth.SaveFormat" -unattended -nopause -nosplash -abslog="%LOG%"
set "RC=%ERRORLEVEL%"
echo TEST_EXIT=%RC%
endlocal & exit /b %RC%