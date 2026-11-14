@echo off
setlocal
rem The unresolved SRT pre-walk candidate must not enter a normal resource capture.
set "UNCHARTED_SRT_SYNC=0"
rem Original opt-in read-only GPU snapshot; do not use this mode for FPS comparisons.
rem Load the affected save and aim the gun, then run Capture-GPU-Resources-Now.cmd.
if not exist "%~dp0user\gpu-resource-diagnostics" mkdir "%~dp0user\gpu-resource-diagnostics"
set "BB_CAPTURE_DIR=%~dp0user\gpu-resource-diagnostics"
set "BB_CAPTURE_TRIGGER=%~dp0user\gpu-resource-diagnostics\capture.trigger"
set "BB_CAPTURE_BY_FLIP=1"
set "BB_CAPTURE_ALL_BUFFERS=1"
set "UNCHARTED_CAPTURE_GPU_BYTES=1"
start "" "%~dp0Uncharted.exe"
