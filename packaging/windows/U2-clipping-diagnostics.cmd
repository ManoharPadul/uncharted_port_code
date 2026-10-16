@echo off
setlocal
rem Capture transform/copy/frame timing while keeping the U2 skinning ownership fix enabled.
set "BB_GPU_MERGE=0"
set "BB_FRAME_STATS=1"
set "BB_BONE_CHECK=1"
set "BB_CS_BONE_CHECK=6a6422a9"
set "BB_COPY_SHADER_LOG=1"
start "" "%~dp0Uncharted.exe"
