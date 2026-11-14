@echo off
setlocal
rem Arm one bounded capture in a session started with Diagnose-GPU-Resources.cmd.
if not exist "%~dp0user\gpu-resource-diagnostics" mkdir "%~dp0user\gpu-resource-diagnostics"
type nul > "%~dp0user\gpu-resource-diagnostics\capture.trigger"
echo Capture armed. Keep the affected scene visible until the capture log appears.
