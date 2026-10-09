#!/usr/bin/env bash
# Complete the existing Qt 6 image; invoked by ciimage.dockerfile.
set -euo pipefail
QT_VERSION="${QT_VERSION:-6.10.2}"
QT_ROOT="${QT_ROOT:-/opt/Qt/$QT_VERSION/gcc_64}"
test "$("$QT_ROOT/bin/qmake" -query QT_VERSION)" = "$QT_VERSION"
apt-get update
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates curl python3 python3-venv ripgrep libxcb-icccm4

if [ ! -f "$QT_ROOT/lib/cmake/Qt6Core5Compat/Qt6Core5CompatConfig.cmake" ]; then
    tools_directory="$(mktemp -d)"
    trap 'rm -rf -- "$tools_directory"' EXIT
    python3 -m venv "$tools_directory/aqt"
    "$tools_directory/aqt/bin/python" -m pip install --no-cache-dir \
        --disable-pip-version-check 'aqtinstall==3.3.0'
    "$tools_directory/aqt/bin/python" -m aqt install-qt linux desktop "$QT_VERSION" linux_gcc_64 \
        --outputdir "$(dirname "$(dirname "$QT_ROOT")")" --modules qt5compat --noarchives
fi
test -f "$QT_ROOT/lib/cmake/Qt6Core5Compat/Qt6Core5CompatConfig.cmake"
test -x "$QT_ROOT/libexec/qmlimportscanner"
if ldd "$QT_ROOT/plugins/platforms/libqxcb.so" | rg 'not found'; then
    echo 'The Qt XCB platform plugin has missing dependencies.' >&2
    exit 1
fi
rm -rf /var/lib/apt/lists/*
