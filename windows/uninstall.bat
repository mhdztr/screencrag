@echo off
REM Stops ScreenCrag and removes it from Windows Startup
"%~dp0ScreenCrag.exe" --stop
set "STARTUP_LNK=%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\ScreenCrag.lnk"
if exist "%STARTUP_LNK%" (
    del /f /q "%STARTUP_LNK%"
    echo Removed Startup shortcut: %STARTUP_LNK%
) else (
    echo Startup shortcut was not present.
)
echo ScreenCrag stopped and removed from Windows Startup.
pause
