@echo off
setlocal
rem Default uses Mindro's worker backoff. Pass original to compare the old spin path.
rem Keep the same save, scene, settings and warmed cache as an ordinary launcher run.
set "UNCHARTED_JOB_WORKER_BACKOFF=1"
if /i "%~1"=="original" set "UNCHARTED_JOB_WORKER_BACKOFF=0"
set "BB_FRAME_STATS=1"
start "" "%~dp0Uncharted.exe"
