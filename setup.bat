@echo off
rem setup [step]: the whole installation, or one step of it. "setup --help" lists them.
setlocal
set "python=%~dp0bin\python\python.exe"
if exist "%python%" goto own
where py >nul 2>nul
if not errorlevel 1 goto installed
echo Python is missing. The release of this project brings its own: see INSTALL.md.
exit /b 1

:own
"%python%" -I "%~dp0tools\setup.py" %*
exit /b %errorlevel%

:installed
py -3 -I "%~dp0tools\setup.py" %*
exit /b %errorlevel%
