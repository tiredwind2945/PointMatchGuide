#!/usr/bin/env bash
# Verify the Ubuntu 20.04 source-built Qt SDK; invoked by ciimage.dockerfile.
set -euo pipefail
fail() { echo "错误：$*" >&2; exit 1; }
QT_VERSION="${QT_VERSION:-6.10.3}"
QT_ROOT="${QT_ROOT:-/opt/Qt/$QT_VERSION/gcc_64}"
export CC="${CC:-gcc-10}" CXX="${CXX:-g++-10}"
export PATH="$QT_ROOT/bin:$PATH"
export LD_LIBRARY_PATH="$QT_ROOT/lib"
export CMAKE_PREFIX_PATH="$QT_ROOT"
export LC_ALL=C.UTF-8

[ -x "$QT_ROOT/bin/qmake" ] || fail "缺少 Qt $QT_VERSION SDK：$QT_ROOT。请在 Ubuntu 20.04 中从源码构建完整 SDK。"
[ "$("$QT_ROOT/bin/qmake" -query QT_VERSION)" = "$QT_VERSION" ] || fail "Qt SDK 版本与 QT_VERSION 不一致。"
for module in Core Quick Qml QuickControls2 QuickDialogs2 Core5Compat Svg Sql Concurrent GuiPrivate CorePrivate; do
    [ -f "$QT_ROOT/lib/cmake/Qt6$module/Qt6${module}Config.cmake" ] ||
        fail "Qt SDK 缺少 $module。请在 Ubuntu 20.04 中从源码补齐 SDK，不得混入较新系统的预编译模块。"
done
[ -x "$QT_ROOT/libexec/qmlimportscanner" ] || fail "Qt SDK 缺少 qmlimportscanner。"

apt-get update
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates curl python3 ripgrep ccache libxcb-icccm4 \
    xvfb xauth x11-utils xdotool

for command in "$CC" "$CXX" cmake ninja git python3 curl rg ccache readelf objdump ldd \
    tar gzip realpath awk xvfb-run xauth xwininfo xdotool; do
    command -v "$command" >/dev/null || fail "构建镜像缺少工具：$command。"
done
for file in "$QT_ROOT/bin/qmake" "$QT_ROOT/libexec/qmlimportscanner" \
    "$QT_ROOT/lib/libQt6Core.so.6" "$QT_ROOT/lib/libQt6Quick.so.6" \
    "$QT_ROOT/lib/libQt6Qml.so.6" "$QT_ROOT/lib/libQt6Core5Compat.so.6" \
    "$QT_ROOT/lib/libQt6Svg.so.6" "$QT_ROOT/plugins/platforms/libqxcb.so" \
    "$QT_ROOT/plugins/sqldrivers/libqsqlite.so" "$QT_ROOT/plugins/imageformats/libqsvg.so" \
    "$QT_ROOT/plugins/iconengines/libqsvgicon.so"; do
    [ -f "$file" ] || fail "Qt SDK 缺少部署文件：$file。"
    report="$(ldd "$file" 2>&1)" || fail "Qt SDK 动态依赖检查失败：$file：$report"
    [[ "$report" != *"not found"* ]] || fail "Qt SDK 依赖缺失或 ABI 不兼容：$file：$report"
done
rm -rf /var/lib/apt/lists/*
echo "Ubuntu 20.04 / Qt $QT_VERSION / $CXX 构建镜像已就绪。"
