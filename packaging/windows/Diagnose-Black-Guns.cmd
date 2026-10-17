@echo off
setlocal
rem Start once, load the affected save and aim the black gun.
rem Do not arm a capture until the affected scene is visible.
if not exist "%~dp0user\black-gun-diagnostics" mkdir "%~dp0user\black-gun-diagnostics"
set "BB_CAPTURE_DIR=%~dp0user\black-gun-diagnostics"
set "BB_CAPTURE_TRIGGER=%~dp0user\black-gun-diagnostics\capture.trigger"
set "BB_CAPTURE_BY_FLIP=1"
set "BB_CAPTURE_ALL_BUFFERS=1"
start "" "%~dp0Uncharted.exe"
