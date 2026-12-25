@echo off
REM Toggles ScreenCrag overlay ON/OFF (or starts it if not currently running)
start "" "%~dp0ScreenCrag.exe" --toggle
