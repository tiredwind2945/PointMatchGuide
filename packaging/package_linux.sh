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
QT_LIB_DIR=""
QT_PLUGIN_DIR=""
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
source "$SCRIPT_DIR/linuxdependencies.sh" || exit 1
# 脚本位于 packaging/，仓库根目录是脚本目录的上一级。
REPO_ROOT="$(dirname "$SCRIPT_DIR")"
VERSION="1.2.0"
DIST_DIR="${OUT_DIR:-$(dirname "$REPO_ROOT")/dist}"
PKG_NAME="PointMatchGuide_${VERSION}"

step() { echo "== $*"; }

# 把输入法插件的非系统运行库复制到发布目录。Qt 输入上下文插件不是主程序的
# 直接依赖，单纯对 pointmatchguide 执行 ldd 不会收集 Qt5DBus/FcitxQt5 等库。
copy_input_plugin_dependencies() {
    local plugin="$1"
    local dependency=""
    local dependency_name=""

    while IFS= read -r dependency; do
        [ -f "$dependency" ] || continue
        dependency_name="$(basename "$dependency")"
        case "$dependency_name" in
            libQt5*.so.*|libFcitx*.so.*|libfcitx*.so.*|libibus-*.so.*)
                cp -Lf "$dependency" "$BIN_DIR/$dependency_name"
                ;;
        esac
    done < <(
        LD_LIBRARY_PATH="${QT_LIB_DIR:+$QT_LIB_DIR:}${LD_LIBRARY_PATH:-}" \
            ldd "$plugin" 2>/dev/null | awk '/=> \/.*\// {print $3}'
    )
}

# 优先使用当前 Qt 安装或发行版的 Fcitx 插件；同套 Qt Creator 自带插件只作
# 最后兜底，避免把可能含开发机 RPATH 的工具插件优先带入发布包。
find_fcitx_input_plugin() {
    local multiarch=""
    local qt_tool_root=""
    local qmake_plugin_root=""
    local candidate=""
    local candidates=()

    if [ -n "$QT_PLUGIN_DIR" ]; then
        candidates+=(
            "$QT_PLUGIN_DIR/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
        )
    fi
    if [ -n "$QT_DIR" ]; then
        qt_tool_root="$(dirname "$(dirname "$QT_DIR")")"
    fi
    if command -v qmake >/dev/null 2>&1; then
        qmake_plugin_root="$(qmake -query QT_INSTALL_PLUGINS 2>/dev/null || true)"
        [ -n "$qmake_plugin_root" ] && candidates+=(
            "$qmake_plugin_root/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
        )
    fi
    if command -v gcc >/dev/null 2>&1; then
        multiarch="$(gcc -print-multiarch 2>/dev/null || true)"
    elif command -v dpkg-architecture >/dev/null 2>&1; then
        multiarch="$(dpkg-architecture -qDEB_HOST_MULTIARCH 2>/dev/null || true)"
    fi
    [ -n "$multiarch" ] && candidates+=(
        "/usr/lib/$multiarch/qt5/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
    )
    candidates+=(
        "/usr/lib/x86_64-linux-gnu/qt5/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
        "/usr/lib/qt5/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
    )
    if [ -n "$qt_tool_root" ]; then
        candidates+=(
            "$qt_tool_root/Tools/QtCreator/lib/Qt/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
            "$qt_tool_root/Tools/QtCreator-10.0/lib/Qt/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
        )
    fi

    for candidate in "${candidates[@]}"; do
        if [ -f "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    return 1
}

# 收集 Qt 自带的 compose/IBus 插件，并确保 Kylin/Fcitx 部署必需的 Fcitx
# 插件存在。缺少时停止打包，避免生成只能输入英文的损坏发布包。
collect_input_method_plugins() {
    local plugin=""
    local plugin_name=""
    local fcitx_plugin=""
    local target_dir="$BIN_DIR/plugins/platforminputcontexts"

    mkdir -p "$target_dir"
    if [ -n "$QT_PLUGIN_DIR" ] && [ -d "$QT_PLUGIN_DIR/platforminputcontexts" ]; then
        for plugin_name in \
            libcomposeplatforminputcontextplugin.so \
            libibusplatforminputcontextplugin.so
        do
            plugin="$QT_PLUGIN_DIR/platforminputcontexts/$plugin_name"
            [ -f "$plugin" ] || continue
            cp -Lf "$plugin" "$target_dir/$plugin_name"
            copy_input_plugin_dependencies "$plugin"
        done
    fi

    fcitx_plugin="$(find_fcitx_input_plugin || true)"
    if [ -z "$fcitx_plugin" ]; then
        echo "错误：未找到 Qt5 Fcitx 输入法插件。请先安装 fcitx-frontend-qt5 后重新打包。" >&2
        exit 1
    fi
    cp -Lf "$fcitx_plugin" "$target_dir/libfcitxplatforminputcontextplugin.so"
    copy_input_plugin_dependencies "$fcitx_plugin"
    echo "   Fcitx 输入法插件: $fcitx_plugin"
}

# 校验插件本体和动态依赖。该校验在生成 .run 前执行，防止遗漏 Qt5DBus 或
# FcitxQt5 运行库的问题延迟到目标机才暴露。
validate_input_method_bundle() {
    local plugin="$BIN_DIR/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
    local missing=""

    if [ ! -f "$plugin" ]; then
        echo "错误：发布目录缺少 Fcitx 输入法插件: $plugin" >&2
        exit 1
    fi
    # 不继承开发机 LD_LIBRARY_PATH，避免开发环境中的 Qt/ICU 路径掩盖漏打包。
    missing="$(LD_LIBRARY_PATH="$BIN_DIR" \
        ldd "$plugin" 2>&1 | awk '/not found/ {print}')"
    if [ -n "$missing" ]; then
        echo "错误：Fcitx 输入法插件存在未解析依赖：" >&2
        echo "$missing" >&2
        exit 1
    fi
    echo "   Fcitx 输入法插件及动态依赖校验通过"
}

# ---- 1) 可选：先构建 Release（尽力而为；不同机器构建目录可能不同）----
if [ "$BUILD" = "1" ]; then
    step "开始构建 Release ..."
    # 新布局：构建目录为仓库根下 .build/<preset>（见 src/CMakePresets.json），
    # 产物输出到 DEP_ROOT/bin（DEP_ROOT 默认=仓库根/install）。优先用预设构建目录。
    BUILD_DIR=""
    for d in "$REPO_ROOT/.build"/*/; do
        if [ -f "$d/build.ninja" ] || [ -f "$d/Makefile" ]; then BUILD_DIR="${d%/}"; break; fi
    done
    # 发布只构建主程序及其依赖，不受已有 BUILD_TESTING 缓存影响。
    if [ -n "$BUILD_DIR" ]; then
        ( cmake --build "$BUILD_DIR" --target pointmatchguide ) \
            || { echo "构建失败（可手动构建后再运行本脚本）" >&2; exit 1; }
    else
        echo "警告：未找到已配置的构建目录，回退为在 src 下原地构建（一般不是预期路径）" >&2
        ( cd "$REPO_ROOT/src" && cmake --build . --target pointmatchguide ) \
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
if [ -n "$QT_DIR" ]; then
    [ -d "$QT_DIR/lib" ] && QT_LIB_DIR="$QT_DIR/lib"
    [ -d "$QT_DIR/plugins" ] && QT_PLUGIN_DIR="$QT_DIR/plugins"
fi
if command -v qmake >/dev/null 2>&1; then
    [ -n "$QT_LIB_DIR" ] || QT_LIB_DIR="$(qmake -query QT_INSTALL_LIBS 2>/dev/null || true)"
    [ -n "$QT_PLUGIN_DIR" ] || QT_PLUGIN_DIR="$(qmake -query QT_INSTALL_PLUGINS 2>/dev/null || true)"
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
cp -R "$REPO_ROOT/3rdparty/licenses" "$PKG_ROOT/licenses"

# ---- 5) 61850 内核运行时配置目录（内核按 <exe>/../etc 查找）----
# 注意：p61850.ini 由 Ported61850Server::writeIni 在首次启动 61850 服务时
# 自动生成（<exe>/../etc/p61850.ini），_SGCB.ini 已无代码引用。因此打包时
# 只需确保 etc/ 目录存在（相对路径 bin/../etc 有效），无需预置 ini 文件。
step "创建 61850 内核配置目录 ..."
mkdir -p "$ETC_DIR"
echo "   已就绪: $ETC_DIR（p61850.ini 首次启动 61850 服务时自动生成）"

# ---- 6) 收集 Qt 运行库与插件 ----
step "收集 Qt 运行库与插件 ..."
# 先用原始程序的 RPATH 定位工程运行库，再部署 Qt 插件；两条路径共享此步骤。
collect_application_runtime "$EXE" "$BIN_DIR" "$QT_LIB_DIR" || exit 1
if command -v linuxdeployqt >/dev/null 2>&1; then
    echo "   使用 linuxdeployqt ..."
    LD_LIBRARY_PATH="$BIN_DIR:${QT_LIB_DIR:+$QT_LIB_DIR:}${LD_LIBRARY_PATH:-}" \
        linuxdeployqt "$BIN_DIR/pointmatchguide" -bundle-non-qt-libs \
        || { echo "错误：linuxdeployqt 部署失败。" >&2; exit 1; }
elif [ -n "$QT_LIB_DIR" ] && [ -d "$QT_LIB_DIR" ]; then
    echo "   使用手动收集（未安装 linuxdeployqt）..."
    QT_LIB="$QT_LIB_DIR"
    # 主程序的 Qt 和工程运行库已统一收集，以下补齐插件及其常用依赖。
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
    for required_plugin in \
        platforms/libqxcb.so \
        sqldrivers/libqsqlite.so \
        imageformats/libqsvg.so \
        iconengines/libqsvgicon.so
    do
        if [ ! -f "$QT_PLUGIN_DIR/$required_plugin" ]; then
            echo "错误：Qt 安装缺少发布必需插件: $QT_PLUGIN_DIR/$required_plugin" >&2
            exit 1
        fi
        cp -Lf "$QT_PLUGIN_DIR/$required_plugin" "$BIN_DIR/plugins/$(dirname "$required_plugin")/" \
            || { echo "错误：无法收集 Qt 插件: $required_plugin" >&2; exit 1; }
    done
    cp -f "$QT_PLUGIN_DIR/styles/"*.so                "$BIN_DIR/plugins/styles/" 2>/dev/null || true
    cp -f "$QT_PLUGIN_DIR/xcbglintegrations/"*.so     "$BIN_DIR/plugins/xcbglintegrations/" 2>/dev/null || true
else
    echo "警告：未找到 Qt 目录，也未安装 linuxdeployqt，Qt 运行库将不会被收集。" >&2
fi

# linuxdeployqt 默认不保证收集桌面输入法插件，手动分支此前也遗漏了该目录；
# 两条打包路径都统一执行输入法收集和依赖校验。
collect_input_method_plugins
validate_input_method_bundle

# 目录包也必须通过启动器运行，才能稳定设置私有 Qt 插件路径及输入法模块。
cat > "$PKG_ROOT/run.sh" <<'DIRECTORY_LAUNCHER_EOF'
#!/usr/bin/env bash
set -uo pipefail
APP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export LD_LIBRARY_PATH="$APP_ROOT/bin${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$APP_ROOT/bin/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="$APP_ROOT/bin/plugins/platforms"
if [ -z "${QT_IM_MODULE:-}" ]; then
    case "${XMODIFIERS:-}" in
        *@im=fcitx*) export QT_IM_MODULE=fcitx ;;
        *@im=ibus*)  export QT_IM_MODULE=ibus ;;
    esac
fi
cd "$APP_ROOT/bin"
exec ./pointmatchguide "$@"
DIRECTORY_LAUNCHER_EOF
chmod +x "$PKG_ROOT/run.sh"

# ---- 7) 使用说明 ----
step "生成使用说明 ..."
cat > "$PKG_ROOT/使用说明.txt" <<EOF
PointMatchGuide $VERSION 发布包
==============================

运行方式：
    目录版：    chmod +x run.sh && ./run.sh
    单文件版：  chmod +x ${PKG_NAME}.run && ./${PKG_NAME}.run
                （自动解压到临时目录运行，退出后自动清理）

目录结构：
    bin\   主程序、Qt 运行库、平台插件
    etc\   61850 仿真内核配置目录（p61850.ini 首次启动 61850 服务时自动生成）
           * 必须与 bin 保持相对位置（内核按 <exe>/../etc 查找），请勿单独移动。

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
export QT_PLUGIN_PATH="$TMPDIR/bin/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="$TMPDIR/bin/plugins/platforms"
if [ -z "${QT_IM_MODULE:-}" ]; then
    case "${XMODIFIERS:-}" in
        *@im=fcitx*) export QT_IM_MODULE=fcitx ;;
        *@im=ibus*)  export QT_IM_MODULE=ibus ;;
    esac
fi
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
