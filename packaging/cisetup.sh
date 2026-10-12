#!/usr/bin/env bash
# Prepare the Ubuntu 20.04 source-built Qt SDK; invoked by ciimage.dockerfile.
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
for module in Core Quick Qml QuickControls2 QuickDialogs2 Core5Compat Svg Sql Concurrent DBus Widgets GuiPrivate CorePrivate; do
    [ -f "$QT_ROOT/lib/cmake/Qt6$module/Qt6${module}Config.cmake" ] ||
        fail "Qt SDK 缺少 $module。请在 Ubuntu 20.04 中从源码补齐 SDK，不得混入较新系统的预编译模块。"
done
[ -x "$QT_ROOT/libexec/qmlimportscanner" ] || fail "Qt SDK 缺少 qmlimportscanner。"

apt-get update
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates curl python3 ripgrep ccache libxcb-icccm4 \
    xvfb xauth x11-utils xdotool extra-cmake-modules zstd \
    libxcb1-dev libxkbcommon-dev libx11-dev

for command in "$CC" "$CXX" cmake ninja git python3 curl rg ccache readelf objdump ldd \
    tar gzip zstd sha256sum realpath awk xvfb-run xauth xwininfo xdotool; do
    command -v "$command" >/dev/null || fail "构建镜像缺少工具：$command。"
done

# Fcitx 4 desktops need their native input context. Build the official hybrid
# Fcitx 4/5 module against this SDK rather than copying a system Qt plugin.
FCITX_QT_VERSION=5.1.16
FCITX_QT_SHA256=2d49cb4dfade430e822377beabae5f23da5caf2b2ff49e1eb54213b64dd0840e
FCITX_WORK="$(mktemp -d)"
trap 'rm -rf -- "$FCITX_WORK"' EXIT
FCITX_ARCHIVE="$FCITX_WORK/fcitx5-qt-$FCITX_QT_VERSION.tar.zst"
curl --fail --location --retry 3 --silent --show-error \
    "https://download.fcitx-im.org/fcitx5/fcitx5-qt/fcitx5-qt-$FCITX_QT_VERSION.tar.zst" \
    --output "$FCITX_ARCHIVE"
printf '%s  %s\n' "$FCITX_QT_SHA256" "$FCITX_ARCHIVE" | sha256sum --check --status ||
    fail "Fcitx Qt $FCITX_QT_VERSION 源码校验失败。"
tar --zstd -xf "$FCITX_ARCHIVE" -C "$FCITX_WORK"
FCITX_SOURCE="$FCITX_WORK/fcitx5-qt-$FCITX_QT_VERSION"
cmake -S "$FCITX_SOURCE" -B "$FCITX_WORK/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT" \
    -DQt6_DIR="$QT_ROOT/lib/cmake/Qt6" \
    -DBUILD_ONLY_PLUGIN=ON -DENABLE_QT4=OFF -DENABLE_QT5=OFF \
    -DENABLE_QT6=ON -DENABLE_X11=ON -DENABLE_QT6_WAYLAND_WORKAROUND=OFF
cmake --build "$FCITX_WORK/build" --target fcitx5platforminputcontextplugin-qt6 \
    --parallel "$(nproc)"
mkdir -p "$QT_ROOT/plugins/platforminputcontexts" "$QT_ROOT/share/licenses/fcitx5-qt"
cp "$FCITX_WORK/build/qt6/platforminputcontext/libfcitx5platforminputcontextplugin.so" \
    "$QT_ROOT/plugins/platforminputcontexts/"
# Keep the exact upstream source and notices available for redistribution.
cp "$FCITX_ARCHIVE" "$FCITX_SOURCE/LICENSES/"*.txt "$QT_ROOT/share/licenses/fcitx5-qt/"
cp /usr/share/common-licenses/GPL-2 "$QT_ROOT/share/licenses/fcitx5-qt/GPL-2.0-or-later.txt"
python3 - "$FCITX_SOURCE" "$QT_ROOT/share/licenses/fcitx5-qt/NOTICES.txt" <<'PY'
import pathlib
import sys

source = pathlib.Path(sys.argv[1])
notices = set()
for directory in ['qt6/platforminputcontext', 'qt6/dbusaddons', 'common']:
    for path in (source / directory).iterdir():
        if path.suffix not in ['.h', '.cpp']:
            continue
        for line in path.read_text(encoding='utf-8').splitlines():
            if 'SPDX-FileCopyrightText:' in line or 'SPDX-License-Identifier:' in line or 'qdbusxml2cpp is Copyright' in line:
                notices.add(line.strip().lstrip('* ').strip())
pathlib.Path(sys.argv[2]).write_text('\n'.join(sorted(notices)) + '\n', encoding='utf-8')
PY
for file in "$QT_ROOT/bin/qmake" "$QT_ROOT/libexec/qmlimportscanner" \
    "$QT_ROOT/lib/libQt6Core.so.6" "$QT_ROOT/lib/libQt6Quick.so.6" \
    "$QT_ROOT/lib/libQt6Qml.so.6" "$QT_ROOT/lib/libQt6Core5Compat.so.6" \
    "$QT_ROOT/lib/libQt6Svg.so.6" "$QT_ROOT/plugins/platforms/libqxcb.so" \
    "$QT_ROOT/plugins/sqldrivers/libqsqlite.so" "$QT_ROOT/plugins/imageformats/libqsvg.so" \
    "$QT_ROOT/plugins/iconengines/libqsvgicon.so" \
    "$QT_ROOT/plugins/platforminputcontexts/libfcitx5platforminputcontextplugin.so"; do
    [ -f "$file" ] || fail "Qt SDK 缺少部署文件：$file。"
    report="$(ldd "$file" 2>&1)" || fail "Qt SDK 动态依赖检查失败：$file：$report"
    [[ "$report" != *"not found"* ]] || fail "Qt SDK 依赖缺失或 ABI 不兼容：$file：$report"
done
rm -rf /var/lib/apt/lists/*
echo "Ubuntu 20.04 / Qt $QT_VERSION / $CXX 构建镜像已就绪。"
