@echo off
setlocal
rem Default: new CPU-owned deferred uploads. Optional argument: ordered
rem Compare the same save, camera, graphics settings and warmed shader cache.
tasklist /FI "IMAGENAME eq Uncharted.exe" | find /I "Uncharted.exe" >nul
if not errorlevel 1 (
  echo Close the current game and launcher before this comparison.
  pause
  exit /b 1
)
set "BB_FRAME_STATS=1"
set "UNCHARTED_MATERIAL_DEFER_UPLOAD=1"
if /I "%~1"=="ordered" set "UNCHARTED_MATERIAL_DEFER_UPLOAD=0"
rem Keep all material, exposure, depth-of-field and transition fixes enabled.
start "" "%~dp0Uncharted.exe"
