@echo off
setlocal
rem Opt-in five-second frame-time and stall breakdown for diagnosing stutter.
tasklist /FI "IMAGENAME eq Uncharted.exe" | find /I "Uncharted.exe" >nul
if not errorlevel 1 (
  echo Close the existing Uncharted session before starting this diagnostic run.
  pause
  exit /b 1
)
set "BB_FRAME_STATS=1"
start "" "%~dp0Uncharted.exe"
