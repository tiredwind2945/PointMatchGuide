#!/usr/bin/env bash
# ===================================================================
# PointMatchGuide - Linux 一键打包脚本（单文件自解压版）
#
# 功能：把 Release 版 pointmatchguide 及其 Qt 运行库、平台插件、
#       61850 内核配置，打包成一个自解压单文件 .run：
#       拷到目标 Linux 机器后 chmod +x 直接运行，自动解压到临时目录、
#       启动程序、退出后清理临时文件，不留多余文件。
#       等价于 Windows 端 package_windows.bat 的单文件自解压方案。
#
# 用法：
#   ./package_linux.sh              打包现有 Release 构建（产出单文件 .run）
#   ./package_linux.sh --build      先构建 Release 再打包（尽力而为）
#   ./package_linux.sh --dir        只生成目录包（bin/ + etc/），不生成单文件
#   ./package_linux.sh --out=DIR    指定输出目录（默认：仓库上级的 dist）
#   ./package_linux.sh --qt=DIR     指定 Qt 安装目录（默认自动探测）
#
# 依赖：
#   定位 exe 后，优先用 linuxdeployqt 收集 Qt 运行库（推荐，需已安装）；
#   未安装时回退为手动收集（ldd 解析 + 复制 Qt 插件，配合运行时
#   LD_LIBRARY_PATH / QT_QPA_PLATFORM_PLUGIN_PATH 生效）。
# ===================================================================
# 本脚本依赖 bash 特性（数组、BASH_SOURCE 等）。若被 sh 等其它 shell
# 调用（如 `sh package_linux.sh`），重新用 bash 执行自身。
if [ -z "${BASH_VERSION:-}" ]; then
    exec /usr/bin/env bash "$0" "$@"
fi
set -uo pipefail

# ---- 参数解析 ----
BUILD=0
DIR_ONLY=0
OUT_DIR=""
QT_DIR=""
for arg in "$@"; do
    case "$arg" in
        --build)  BUILD=1 ;;
        --dir)    DIR_ONLY=1 ;;
        --out=*)  OUT_DIR="${arg#--out=}" ;;
        --qt=*)   QT_DIR="${arg#--qt=}" ;;
        *) echo "未知参数: $arg" >&2; exit 1 ;;
    esac
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$SCRIPT_DIR"
VERSION="1.1.0"
DIST_DIR="${OUT_DIR:-$(dirname "$REPO_ROOT")/dist}"
PKG_NAME="PointMatchGuide_${VERSION}"

step() { echo "== $*"; }

# ---- 1) 可选：先构建 Release（尽力而为；不同机器构建目录可能不同）----
if [ "$BUILD" = "1" ]; then
    step "开始构建 Release ..."
    # 新布局：构建目录为仓库根下 .build/<preset>（见 src/CMakePresets.json），
    # 产物输出到 DEP_ROOT/bin（DEP_ROOT 默认=仓库根/install）。优先用预设构建目录。
    BUILD_DIR=""
    for d in "$REPO_ROOT/.build"/*/; do
        if [ -f "$d/build.ninja" ] || [ -f "$d/Makefile" ]; then BUILD_DIR="${d%/}"; break; fi
    done
    if [ -n "$BUILD_DIR" ]; then
        ( cmake --build "$BUILD_DIR" ) \
            || { echo "构建失败（可手动构建后再运行本脚本）" >&2; exit 1; }
    else
        echo "警告：未找到已配置的构建目录，回退为在 src 下原地构建（一般不是预期路径）" >&2
        ( cd "$REPO_ROOT/src" && cmake --build . ) \
            || { echo "构建失败（可手动构建后再运行本脚本）" >&2; exit 1; }
    fi
fi

# ---- 2) 定位主程序 ----
step "定位 pointmatchguide ..."
# 当前 CMake 布局：Release exe 输出到 DEP_ROOT/bin（DEP_ROOT 默认=仓库根/install，见 src/CMakeLists.txt）
SIBLING_DEP="$(dirname "$(dirname "$REPO_ROOT")")/dep"
CANDIDATES=(
    "$REPO_ROOT/install/bin/pointmatchguide"
    "$REPO_ROOT/install/bin/debug/pointmatchguide"
    "${DEP_ROOT:-}/bin/pointmatchguide"
    "$SIBLING_DEP/bin/pointmatchguide"
    "$SIBLING_DEP/bin/debug/pointmatchguide"
    "$REPO_ROOT/dep/bin/pointmatchguide"
    "$HOME/dep/bin/pointmatchguide"
    "$REPO_ROOT/src/build/pointmatchguide"
    "$REPO_ROOT/src/out/build/release/pointmatchguide"
)
EXE=""
for c in "${CANDIDATES[@]}"; do
    if [ -n "$c" ] && [ -f "$c" ]; then EXE="$c"; break; fi
done
if [ -z "$EXE" ]; then
    echo "未找到 pointmatchguide。请先构建 Release，或使用 --build。" >&2
    exit 1
fi
echo "   使用: $EXE"

# ---- 3) 探测 Qt 安装目录 ----
if [ -z "$QT_DIR" ]; then
    for d in \
        /usr/wiscom/tools/Qt5.15.2/5.15.2/gcc_64 \
        /opt/Qt/5.15.2/gcc_64 \
        /usr/lib/qt5 \
    ; do
        if [ -d "$d/lib" ]; then QT_DIR="$d"; break; fi
    done
fi

# ---- 4) 组装发布目录 ----
step "组装发布目录 ..."
PKG_ROOT="$DIST_DIR/$PKG_NAME"
BIN_DIR="$PKG_ROOT/bin"
ETC_DIR="$PKG_ROOT/etc"
rm -rf "$PKG_ROOT"
mkdir -p "$BIN_DIR" "$ETC_DIR"
cp -f "$EXE" "$BIN_DIR/pointmatchguide"
chmod +x "$BIN_DIR/pointmatchguide"

# ---- 5) 61850 内核运行时配置（内核按 <exe>/../etc 查找）----
step "拷贝 61850 内核配置 ..."
# 从 exe 所在目录附近逐级探测含 p61850.ini / _SGCB.ini 的 etc 目录，
# 兼容 exe 位于 bin/ 或 bin/debug/ 等不同层级的情况。
ETC_SRC=""
for d in \
    "$(dirname "$EXE")/../etc" \
    "$(dirname "$(dirname "$EXE")")/etc" \
    "$SIBLING_DEP/etc" \
    "$(dirname "$(dirname "$(dirname "$EXE")")")/etc"
do
    if [ -f "$d/p61850.ini" ] && [ -f "$d/_SGCB.ini" ]; then
        ETC_SRC="$d"
        break
    fi
done
if [ -z "$ETC_SRC" ]; then
    echo "找不到 61850 配置目录（需同时包含 p61850.ini 与 _SGCB.ini）" >&2
    exit 1
fi
echo "   使用配置目录: $ETC_SRC"
cp -f "$ETC_SRC/p61850.ini" "$ETC_DIR/"
cp -f "$ETC_SRC/_SGCB.ini"  "$ETC_DIR/"

# ---- 6) 收集 Qt 运行库与插件 ----
step "收集 Qt 运行库与插件 ..."
if command -v linuxdeployqt >/dev/null 2>&1; then
    echo "   使用 linuxdeployqt ..."
    linuxdeployqt "$BIN_DIR/pointmatchguide" -bundle-non-qt-libs
elif [ -n "$QT_DIR" ] && [ -d "$QT_DIR/lib" ]; then
    echo "   使用手动收集（未安装 linuxdeployqt）..."
    QT_LIB="$QT_DIR/lib"
    # 复制 exe 直接依赖的、位于 Qt 目录内的 .so
    for lib in $(ldd "$EXE" | awk '/=>/ {print $3}' | grep -E "^${QT_LIB}/" | sort -u); do
        cp -f "$lib" "$BIN_DIR/" 2>/dev/null || true
    done
    # 常用 Qt 库（可能被插件间接依赖）
    cp -f "$QT_LIB"/libQt5Svg.so.5         "$BIN_DIR/" 2>/dev/null || true
    cp -f "$QT_LIB"/libQt5XcbQpa.so.5      "$BIN_DIR/" 2>/dev/null || true
    cp -f "$QT_LIB"/libicu*.so.*           "$BIN_DIR/" 2>/dev/null || true
    # 平台与常用插件
    mkdir -p "$BIN_DIR/plugins/platforms" \
             "$BIN_DIR/plugins/sqldrivers" \
             "$BIN_DIR/plugins/imageformats" \
             "$BIN_DIR/plugins/iconengines" \
             "$BIN_DIR/plugins/styles" \
             "$BIN_DIR/plugins/xcbglintegrations"
    cp -f "$QT_DIR/plugins/platforms/libqxcb.so"       "$BIN_DIR/plugins/platforms/" 2>/dev/null || true
    cp -f "$QT_DIR/plugins/sqldrivers/libqsqlite.so"   "$BIN_DIR/plugins/sqldrivers/" 2>/dev/null || true
    cp -f "$QT_DIR/plugins/imageformats/libqsvg.so"    "$BIN_DIR/plugins/imageformats/" 2>/dev/null || true
    cp -f "$QT_DIR/plugins/iconengines/libqsvgicon.so" "$BIN_DIR/plugins/iconengines/" 2>/dev/null || true
    cp -f "$QT_DIR/plugins/styles/"*.so                "$BIN_DIR/plugins/styles/" 2>/dev/null || true
    cp -f "$QT_DIR/plugins/xcbglintegrations/"*.so     "$BIN_DIR/plugins/xcbglintegrations/" 2>/dev/null || true
else
    echo "警告：未找到 Qt 目录，也未安装 linuxdeployqt，Qt 运行库将不会被收集。" >&2
fi

# ---- 7) 使用说明 ----
step "生成使用说明 ..."
cat > "$PKG_ROOT/使用说明.txt" <<EOF
PointMatchGuide $VERSION 发布包
==============================

运行方式：
    目录版：    chmod +x bin/pointmatchguide && ./bin/pointmatchguide
    单文件版：  chmod +x ${PKG_NAME}.run && ./${PKG_NAME}.run
                （自动解压到临时目录运行，退出后自动清理）

目录结构：
    bin\   主程序、Qt 运行库、平台插件
    etc\   61850 仿真内核配置（p61850.ini / _SGCB.ini）
           * 必须与 bin 保持相对位置（内核按 <exe>/../etc 查找）。

其它说明：
    绑定 102 特权端口 / GOOSE 原始套接字需要 root（程序自动走 pkexec 提权）。
    应用配置保存在用户目录（QStandardPaths::AppConfigLocation）。
EOF

# ---- 8) 单文件自解压版（默认）----
if [ "$DIR_ONLY" = "1" ]; then
    echo ""
    echo "目录包 : $PKG_ROOT"
    exit 0
fi

step "生成单文件自解压版 ..."
mkdir -p "$DIST_DIR"
RUN_FILE="$DIST_DIR/${PKG_NAME}.run"
LAUNCHER="$PKG_ROOT/../_launcher.sh"

cat > "$LAUNCHER" <<'LAUNCHER_EOF'
#!/usr/bin/env bash
# PointMatchGuide 自解压启动器（由 package_linux.sh 生成）
# 自身包含 tar.gz 数据；运行后解压到临时目录并启动程序，退出后清理。
set -uo pipefail
SKIP=$(awk '/^__ARCHIVE_BELOW__/ {print NR + 1; exit 0; }' "$0")
TMPDIR="$(mktemp -d /tmp/pmg_XXXXXX)"
trap 'rm -rf "$TMPDIR"' EXIT
tail -n +"$SKIP" "$0" | tar xz -C "$TMPDIR" || { echo "解压失败" >&2; exit 1; }
export LD_LIBRARY_PATH="$TMPDIR/bin${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_QPA_PLATFORM_PLUGIN_PATH="$TMPDIR/bin/plugins"
cd "$TMPDIR/bin"
./pointmatchguide "$@"
exit $?
__ARCHIVE_BELOW__
LAUNCHER_EOF

chmod +x "$LAUNCHER"
# 以包目录为根打 tar.gz，追加到启动器后面
( cd "$PKG_ROOT" && tar cz . ) >> "$LAUNCHER"
mv -f "$LAUNCHER" "$RUN_FILE"
chmod +x "$RUN_FILE"
rm -rf "$PKG_ROOT"

echo ""
echo "打包完成："
echo "  单文件 .run : $RUN_FILE"
