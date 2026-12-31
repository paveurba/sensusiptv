@echo off
cd /d "%~dp0"
if not exist build\host\iptvcore.exe python build.py host
python tools\preview.py %*
