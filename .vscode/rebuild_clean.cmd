@echo off
rem 一键全量清理 + 重新构建（解决产物过期导致的诡异崩溃/链接错误）
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d "d:\Code\pointmatchguide\src"
echo [1/2] 全量清理并重新配置 (Release) ...
cmake --preset msvc2019-release >nul 2>&1
if errorlevel 1 (
  echo CONFIGURE_FAILED
  exit /b 1
)
echo [2/2] 全量重建 (--clean-first) ...
cmake --build --preset msvc2019-release --clean-first
if errorlevel 1 (
  echo BUILD_FAILED
  exit /b 1
)
echo CLEAN_BUILD_OK
