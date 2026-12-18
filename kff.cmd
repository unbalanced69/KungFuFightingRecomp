@echo off
rem Starts Kung Fu Fighting as RecompLauncher builds it (recomplauncher.json "start"): the program the setup step
rem built under the launcher's data folder (RECOMPLAUNCHER_DATA, else recompdata beside this file).
setlocal
set "KFF_DATA=%RECOMPLAUNCHER_DATA%"
if "%KFF_DATA%"=="" set "KFF_DATA=%~dp0recompdata"
set "KFF_EXE=%KFF_DATA%\build\kff-recomp.exe"
if not exist "%KFF_EXE%" if exist "%KFF_DATA%\disc\game.iso" (
  echo kff: not built yet: building from the disc setup kept
  call "%~dp0prepare.cmd" "--data=%KFF_DATA%" || exit /b 1
)
if not exist "%KFF_EXE%" (
  echo kff: not built yet: set the game up in RecompLauncher, or run prepare.cmd --game=^<your disc image^>
  exit /b 1
)
"%KFF_EXE%" %*
exit /b %errorlevel%
