@echo off
setlocal
rem The SRT candidate failed live U3 tests. Keep it OFF for normal diagnostics.
rem Only the explicit unsafe-experimental argument enables that unresolved candidate.
set "UNCHARTED_SRT_SYNC=0"
if /i "%~1"=="unsafe-experimental" set "UNCHARTED_SRT_SYNC=1"
set "BB_FRAME_STATS=1"
rem Optional one-frame GPU snapshot while this diagnostic session is running.
if not exist "%~dp0user\gpu-resource-diagnostics" mkdir "%~dp0user\gpu-resource-diagnostics"
set "BB_CAPTURE_DIR=%~dp0user\gpu-resource-diagnostics"
set "BB_CAPTURE_TRIGGER=%~dp0user\gpu-resource-diagnostics\capture.trigger"
set "BB_CAPTURE_BY_FLIP=1"
set "BB_CAPTURE_ALL_BUFFERS=1"
set "UNCHARTED_CAPTURE_GPU_BYTES=1"
start "" "%~dp0Uncharted.exe"
