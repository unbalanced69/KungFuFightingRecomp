@echo off
rem RecompLauncher's setup step (recomplauncher.json "prepare"): builds Kung Fu Fighting from the player's own disc.
rem Runs scripts\prepare.py with the first Python 3.8+ found. By hand: prepare.cmd --game=<disc image> --ffmpeg=<folder>
setlocal EnableDelayedExpansion
set "KFF_HERE=%~dp0"
for %%P in (%KFF_PYTHON% py python python3) do (
  %%P -c "import sys; sys.exit(sys.version_info < (3, 8))" >nul 2>&1 && (
    %%P -I "%KFF_HERE%scripts\prepare.py" %*
    exit /b !errorlevel!
  )
)
echo Missing: Python 3.8 or newer (python.org). Install it, then set up the game again.
exit /b 1
