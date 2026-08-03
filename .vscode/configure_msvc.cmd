@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cmake -S "d:\Code\pointmatchguide\src" -B "d:\.build\pointmatchguide" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DQt5_DIR=C:/Qt/5.15.2/msvc2019_64/lib/cmake/Qt5
if errorlevel 1 (
  echo CONFIGURE_FAILED
  exit /b 1
)
echo CONFIGURE_OK
