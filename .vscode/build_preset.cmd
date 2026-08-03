@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d "d:\Code\pointmatchguide\src"
cmake --build --preset msvc2019-release
if errorlevel 1 (
  echo BUILD_FAILED
  exit /b 1
)
echo PRESET_BUILD_OK
