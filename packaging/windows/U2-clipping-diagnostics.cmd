@echo off
setlocal
rem A/B-only synchronous readback diagnostic; this mode reduced FPS in the latest U2 test.
set "BB_GPU_MERGE=0"
set "BB_ALLOW_GPU_MERGE_OVERRIDE=1"
set "BB_FRAME_STATS=1"
set "BB_BONE_CHECK=1"
set "BB_CS_BONE_CHECK=6a6422a9"
set "BB_COPY_SHADER_LOG=1"
start "" "%~dp0Uncharted.exe"
