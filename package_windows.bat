@echo off
rem PointMatchGuide - one-click Windows packaging entry.
rem Double-click directly produces the self-contained single-file exe
rem (program + Qt libs + platform plugins + VC runtime in one exe),
rem plus the plain folder package.
rem By default runs package_windows.ps1 with -Sfx; extra args are passed
rem through (e.g. -Build to rebuild first). See package_windows.ps1.
chcp 65001 >nul
set "ROOT=%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%package_windows.ps1" -Sfx %*
set "EXITCODE=%ERRORLEVEL%"
echo.
if not "%EXITCODE%"=="0" (
    echo Packaging FAILED with exit code %EXITCODE%.
) else (
    echo Packaging done.
)
pause
exit /b %EXITCODE%
