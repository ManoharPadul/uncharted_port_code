@echo off
setlocal
rem Temporary decoder-end handoff test; normal launches remain unchanged.
set "UNCHARTED_MOVIE_END_HANDOFF=1"
start "" "%~dp0Uncharted.exe"
