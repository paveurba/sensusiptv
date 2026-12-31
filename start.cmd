@echo off
cd /d "%~dp0"
if not exist build\host\plexcore.exe python build.py host
python tools\preview.py %*
