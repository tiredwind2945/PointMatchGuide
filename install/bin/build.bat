@echo off
setlocal EnableExtensions
for %%I in ("%~dp0..\..") do set "PROJECT_DIR=%%~fI"
if not exist "%PROJECT_DIR%\.build" mkdir "%PROJECT_DIR%\.build"
if not exist "%PROJECT_DIR%\.build" (echo Cannot create build log directory.& exit /b 1)
set "BUILD_LOG=%PROJECT_DIR%\.build\build-windows.log"
echo Building. Full log: %BUILD_LOG%
call :run_build %* > "%BUILD_LOG%" 2>&1
set "BUILD_RESULT=%ERRORLEVEL%"
type "%BUILD_LOG%"
echo Full log: %BUILD_LOG%
if not "%BUILD_RESULT%"=="0" echo Build failed with exit code %BUILD_RESULT%.
if not "%PMG_NO_PAUSE%"=="1" pause
exit /b %BUILD_RESULT%

:run_build
for %%I in ("%~dp0..\..") do set "PROJECT_DIR=%%~fI"
set "CONFIG=Release"
set "QT_ROOT="
set "JOBS=%NUMBER_OF_PROCESSORS%"
if not defined JOBS set "JOBS=4"
set "DRY_RUN=0"

:parse
if "%~1"=="" goto args_done
if /i "%~1"=="Release" (set "CONFIG=Release"& shift & goto parse)
if /i "%~1"=="Debug" (set "CONFIG=Debug"& shift & goto parse)
if /i "%~1"=="-qt" (
    if "%~2"=="" goto bad_usage
    set "QT_ROOT=%~2"
    shift
    shift
    goto parse
)
if /i "%~1"=="-jobs" (
    if "%~2"=="" goto bad_usage
    set "JOBS=%~2"
    shift
    shift
    goto parse
)
if /i "%~1"=="--dry-run" (set "DRY_RUN=1"& shift & goto parse)
if /i "%~1"=="--help" goto usage
if /i "%~1"=="-h" goto usage
echo Unknown argument: %~1
goto bad_usage

:args_done
echo(%JOBS%| findstr /r "^[1-9][0-9]*$" >nul || (echo Invalid job count: %JOBS%& goto failed)
where cmake >nul 2>&1 || (echo CMake not found in PATH.& goto failed)
if not defined QT_ROOT if defined QT6_ROOT set "QT_ROOT=%QT6_ROOT%"
if not defined QT_ROOT if defined CMAKE_PREFIX_PATH set "QT_ROOT=%CMAKE_PREFIX_PATH%"
if not defined QT_ROOT for /f "usebackq delims=" %%I in (`powershell -NoProfile -Command "$roots=@('C:\Qt',(Join-Path $env:ProgramFiles 'Qt'),(Join-Path $env:USERPROFILE 'Qt'));$best=$null;$bestVer=[version]'6.8.0';foreach($root in $roots){if(Test-Path -LiteralPath $root){foreach($dir in (Get-ChildItem -LiteralPath $root -Directory)){$v=$null;if([version]::TryParse($dir.Name,[ref]$v) -and $v -ge $bestVer){$kit=Join-Path $dir.FullName 'msvc2022_64';if(Test-Path -LiteralPath (Join-Path $kit 'lib\cmake\Qt6\Qt6Config.cmake')){$bestVer=$v;$best=$kit}}}}};if($best){$best}"`) do set "QT_ROOT=%%I"
if not defined QT_ROOT (echo Qt 6.8+ MSVC 2022 x64 not found. Use -qt ^<directory^>.& goto failed)
if /i "%CONFIG%"=="Debug" (set "BUILD_DIR=%PROJECT_DIR%\.build\qt6-debug"& set "OUTPUT_EXE=%PROJECT_DIR%\install\bin\debug\Debug\pointmatchguide.exe") else (set "BUILD_DIR=%PROJECT_DIR%\.build\qt6-release"& set "OUTPUT_EXE=%PROJECT_DIR%\install\bin\Release\pointmatchguide.exe")
echo Project: %PROJECT_DIR%
echo Configuration: %CONFIG%
echo Qt prefix: %QT_ROOT%
echo Build directory: %BUILD_DIR%
echo Build target: pointmatchguide
echo Output executable: %OUTPUT_EXE%
if "%DRY_RUN%"=="1" goto success
cmake -S "%PROJECT_DIR%\src" -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=%CONFIG% -DBUILD_TESTING=OFF "-DCMAKE_PREFIX_PATH=%QT_ROOT%"
if errorlevel 1 goto failed
for /f "tokens=1,* delims==" %%A in ('findstr /b /c:"DEP_ROOT:PATH=" "%BUILD_DIR%\CMakeCache.txt"') do set "OUTPUT_ROOT=%%B"
for /f "tokens=1,* delims==" %%A in ('findstr /b /c:"Qt6_DIR:PATH=" "%BUILD_DIR%\CMakeCache.txt"') do set "QT_CMAKE_DIR=%%B"
if not defined OUTPUT_ROOT (echo DEP_ROOT missing from CMake cache.& goto failed)
for %%I in ("%OUTPUT_ROOT%") do set "OUTPUT_ROOT=%%~fI"
if /i "%CONFIG%"=="Debug" (set "OUTPUT_EXE=%OUTPUT_ROOT%\bin\debug\Debug\pointmatchguide.exe") else (set "OUTPUT_EXE=%OUTPUT_ROOT%\bin\Release\pointmatchguide.exe")
cmake --build "%BUILD_DIR%" --config %CONFIG% --target pointmatchguide --parallel %JOBS%
if errorlevel 1 goto failed
if not exist "%OUTPUT_EXE%" (echo Build succeeded but executable not found: %OUTPUT_EXE%& goto failed)
if /i "%CONFIG%"=="Release" call :deploy_release
if errorlevel 1 goto failed
echo Build complete: %OUTPUT_EXE%
if /i "%CONFIG%"=="Release" echo Run: %OUTPUT_ROOT%\bin\pointmatchguide.exe
:success
exit /b 0
:deploy_release
if not defined QT_CMAKE_DIR (echo Qt6_DIR missing from build cache.& exit /b 1)
for %%I in ("%QT_CMAKE_DIR%\..\..\..\bin") do set "QT_BIN=%%~fI"
if not exist "%QT_BIN%\windeployqt.exe" (echo windeployqt not found: %QT_BIN%& exit /b 1)
echo Deploying Qt runtime to %OUTPUT_ROOT%/bin ...
"%QT_BIN%\windeployqt.exe" --release --force --dir "%OUTPUT_ROOT%/bin" --qmldir "%PROJECT_DIR%\src\ui" --qml-deploy-dir "%OUTPUT_ROOT%/bin/qml" "%OUTPUT_EXE%"
if errorlevel 1 (echo Qt deployment failed.& exit /b 1)
copy /y "%OUTPUT_EXE%" "%OUTPUT_ROOT%\bin\pointmatchguide.exe" >nul
if errorlevel 1 (echo Cannot update executable. Close the running program and retry.& exit /b 1)
exit /b 0

:usage
echo Usage: build.bat [Release^|Debug] [-qt Qt_directory] [-jobs count] [--dry-run]
echo Release is the default. Set PMG_NO_PAUSE=1 for unattended use.
exit /b 0
:bad_usage
echo Usage: build.bat [Release^|Debug] [-qt Qt_directory] [-jobs count] [--dry-run]
:failed
echo Build failed.
exit /b 1
