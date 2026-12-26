@echo off
rem EoSD for the PlayStation: make a disc image from your copy of the game (see make-disc.py).
cd /d "%~dp0"
where py >nul 2>nul
if %errorlevel%==0 (
    py -3 make-disc.py %*
    goto end
)
where python >nul 2>nul
if %errorlevel%==0 (
    python make-disc.py %*
    goto end
)
echo Python wasn't found. Install it from https://www.python.org/downloads/
echo (in the installer, tick "Add python.exe to PATH"), then run this again.
:end
echo.
pause
