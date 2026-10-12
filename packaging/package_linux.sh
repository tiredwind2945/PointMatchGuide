#!/usr/bin/env bash
# Qt 6.8+ / QML Release deployment from the selected production build.
# --build-dir=DIR (default .build/linux-qt6-release), --exe=FILE, --qt=PREFIX,
# --out=DIR (default repo/dist), --dir, --build, --input-method=auto|ibus|compose|fcitx.
if [ -z "${BASH_VERSION:-}" ]; then exec /usr/bin/env bash "$0" "$@"; fi
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(dirname "$SCRIPT_DIR")"
source "$SCRIPT_DIR/linuxdependencies.sh"
BUILD=0 DIR_ONLY=0 QT_DIR="" EXE="" INPUT_METHOD=auto
BUILD_DIR="$REPO_ROOT/.build/linux-qt6-release"
DIST_DIR="$REPO_ROOT/dist"
for arg in "$@"; do
    case "$arg" in
        --build) BUILD=1 ;;
        --dir) DIR_ONLY=1 ;;
        --build-dir=*) BUILD_DIR="${arg#--build-dir=}" ;;
        --exe=*) EXE="${arg#--exe=}" ;;
        --qt=*) QT_DIR="${arg#--qt=}" ;;
        --out=*) DIST_DIR="${arg#--out=}" ;;
        --input-method=*) INPUT_METHOD="${arg#--input-method=}" ;;
        *) echo "错误：未知参数：$arg" >&2; exit 1 ;;
    esac
done
fail() { echo "错误：$*" >&2; exit 1; }
step() { echo "== $*"; }
for command in python3 realpath ldd readelf awk cp cmp tar gzip find mktemp; do
    command -v "$command" >/dev/null 2>&1 || fail "缺少打包工具：$command"
done
case "$INPUT_METHOD" in auto|ibus|compose|fcitx) ;; *) fail "无效输入法策略：$INPUT_METHOD" ;; esac
[ -n "$BUILD_DIR" ] && [ -n "$DIST_DIR" ] || fail "构建和输出目录不能为空。"
BUILD_DIR="$(realpath -e -- "$BUILD_DIR")" || fail "构建目录不存在。"
CACHE="$BUILD_DIR/CMakeCache.txt"
[ -f "$CACHE" ] || fail "需要已配置的 Qt 6 Release CMake 构建目录：$BUILD_DIR"
cache_value() { awk -v key="$1" 'index($0,key ":")==1 {sub(/^[^=]*=/, "");sub(/\r$/, "");print;exit}' "$CACHE"; }
source_directory="$(cache_value CMAKE_HOME_DIRECTORY)"
[ "$(realpath -e -- "$source_directory")" = "$REPO_ROOT/src" ] || fail "不能使用独立测试或其他项目的构建目录。"
configurations="$(cache_value CMAKE_CONFIGURATION_TYPES)"
if [ -n "$configurations" ]; then
    [[ ";$configurations;" == *";Release;"* ]] || fail "多配置构建缺少 Release。"
    [ "$(cache_value CMAKE_BUILD_TYPE)" != Debug ] || fail "多配置缓存指定了 Debug 输出根，不能打包 Release。"
else
    [ "$(cache_value CMAKE_BUILD_TYPE)" = Release ] || fail "仅允许 Release 构建，不能混用 Debug。"
fi
qt_cmake_dir="$(cache_value Qt6_DIR)"
[ -d "$qt_cmake_dir" ] || fail "CMake 缓存缺少有效的 Qt6_DIR。"
qt_cmake_dir="$(realpath -e -- "$qt_cmake_dir")"
if [ -z "$QT_DIR" ]; then
    candidate="$qt_cmake_dir"
    while [ "$candidate" != / ]; do
        if [ -x "$candidate/bin/qmake6" ] || [ -x "$candidate/bin/qmake" ]; then QT_DIR="$candidate"; break; fi
        candidate="$(dirname "$candidate")"
    done
fi
[ -n "$QT_DIR" ] || fail "无法定位该构建的 Qt 安装，请指定 --qt=PREFIX。"
QT_DIR="$(realpath -e -- "$QT_DIR")"
QMAKE="$QT_DIR/bin/qmake6"
[ -x "$QMAKE" ] || QMAKE="$QT_DIR/bin/qmake"
[ -x "$QMAKE" ] || fail "选择的 Qt 安装缺少 qmake6/qmake。"
qt_query() { "$QMAKE" -query "$1"; }
qt_version="$(qt_query QT_VERSION)"
[[ "$qt_version" =~ ^6\.([0-9]+)\.[0-9]+$ ]] && ((10#${BASH_REMATCH[1]} >= 8)) || fail "需要 Qt 6.8+，实际为 $qt_version。"
[ "$(realpath -e -- "$(qt_query QT_INSTALL_PREFIX)")" = "$QT_DIR" ] || fail "qmake 不属于选择的 Qt 安装。"
QT_LIB_DIR="$(realpath -e -- "$(qt_query QT_INSTALL_LIBS)")"
QT_PLUGIN_DIR="$(realpath -e -- "$(qt_query QT_INSTALL_PLUGINS)")"
QT_QML_DIR="$(realpath -e -- "$(qt_query QT_INSTALL_QML)")"
for qt_path in "$(realpath -e -- "$QMAKE")" "$QT_LIB_DIR" "$QT_PLUGIN_DIR" "$QT_QML_DIR"; do
    [[ "$qt_path" == "$QT_DIR/"* ]] || fail "Qt 工具或资源越出选择的安装：$qt_path"
done
[ "$qt_cmake_dir" = "$(realpath -e -- "$QT_LIB_DIR/cmake/Qt6")" ] || fail "--qt 与 Release 构建缓存使用的 Qt 不一致。"
SCANNER="$(qt_query QT_INSTALL_LIBEXECS)/qmlimportscanner"
[ -x "$SCANNER" ] || SCANNER="$(qt_query QT_INSTALL_BINS)/qmlimportscanner"
[ -x "$SCANNER" ] || fail "选择的 Qt 安装缺少 qmlimportscanner。"
DEPLOY_ROOT="$(cache_value DEP_ROOT)"
[ -n "$DEPLOY_ROOT" ] && [[ "$DEPLOY_ROOT" = /* ]] || fail "构建缓存缺少绝对 DEP_ROOT。"
expected_exe="$DEPLOY_ROOT/bin/pointmatchguide"
[ -z "$configurations" ] || expected_exe="$DEPLOY_ROOT/bin/Release/pointmatchguide"
[ -z "$EXE" ] || [ "$(realpath -m -- "$EXE")" = "$(realpath -m -- "$expected_exe")" ] || fail "--exe 必须是所选构建的 Release 目标产物。"
EXE="$expected_exe"
if [ "$BUILD" = 1 ]; then
    command -v cmake >/dev/null 2>&1 || fail "缺少 cmake。"
    step "显式构建 Qt 6 Release pointmatchguide"
    cmake --build "$BUILD_DIR" --config Release --target pointmatchguide
fi
[ -f "$EXE" ] && [ -x "$EXE" ] || fail "未找到 Release 可执行文件：$EXE"
EXE="$(realpath -e -- "$EXE")"
[[ "$EXE" != */debug/* && "$EXE" != */Debug/* ]] || fail "不能打包 Debug 产物。"
report="$(linux_dependency_report "$EXE" "$(dirname "$EXE")" "$QT_LIB_DIR")" || exit 1
for qt_module in Core Quick Qml; do
    [[ "$report" == *"libQt6${qt_module}.so.6 =>"* ]] || fail "主程序缺少 Qt 6 QML 运行依赖：$qt_module"
done
VERSION="$(cache_value CMAKE_PROJECT_VERSION)"
[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "无法读取产品版本。"
PKG_NAME="PointMatchGuide_${VERSION}"
mkdir -p -- "$DIST_DIR"
DIST_DIR="$(realpath -e -- "$DIST_DIR")"
[ "$DIST_DIR" != / ] && [ "$DIST_DIR" != "$REPO_ROOT" ] || fail "输出目录不能是根目录或源码根目录。"
WORK_DIR="$(mktemp -d "$DIST_DIR/.pmg-package.XXXXXX")"
PUBLISH_TARGET="" PUBLISH_BACKUP=""
cleanup() {
    local status=$?
    if [ -n "$PUBLISH_BACKUP" ] && [ -e "$PUBLISH_BACKUP" ]; then
        if [ -e "$PUBLISH_TARGET" ] || [ -L "$PUBLISH_TARGET" ] || ! mv -- "$PUBLISH_BACKUP" "$PUBLISH_TARGET"; then
            echo "错误：旧发布包恢复失败，已保留：$PUBLISH_BACKUP" >&2
            return 1
        fi
    fi
    rm -rf -- "$WORK_DIR"
    return "$status"
}
trap cleanup EXIT
PKG_ROOT="$WORK_DIR/$PKG_NAME"
BIN_DIR="$PKG_ROOT/bin"
mkdir -p "$BIN_DIR/plugins" "$BIN_DIR/qml" "$PKG_ROOT/etc"
step "部署 Qt $qt_version / QML Release"
echo "   构建：$BUILD_DIR"
echo "   程序：$EXE"
cp -f -- "$EXE" "$BIN_DIR/pointmatchguide"
collect_application_runtime "$EXE" "$BIN_DIR" "$QT_LIB_DIR"
python3 "$SCRIPT_DIR/linuxqmlimports.py" --scanner "$SCANNER" --qt-prefix "$QT_DIR" --qt-qml "$QT_QML_DIR" \
    --qml-root "$REPO_ROOT/src/ui/qml" --qml-root "$REPO_ROOT/src/ui/widgets/qml" --destination "$BIN_DIR/qml"
copy_plugin() {
    local relative="$1"
    [ -f "$QT_PLUGIN_DIR/$relative" ] || fail "Qt 安装缺少必需插件：$relative"
    [[ "$(realpath -e -- "$QT_PLUGIN_DIR/$relative")" == "$QT_DIR/"* ]] || fail "Qt 插件链接越出选择的安装：$relative"
    mkdir -p "$BIN_DIR/plugins/$(dirname "$relative")"
    cp -Lf -- "$QT_PLUGIN_DIR/$relative" "$BIN_DIR/plugins/$relative"
}
for plugin in platforms/libqxcb.so sqldrivers/libqsqlite.so imageformats/libqsvg.so iconengines/libqsvgicon.so; do copy_plugin "$plugin"; done
shopt -s nullglob
for plugin in "$QT_PLUGIN_DIR"/platforms/libqoffscreen.so "$QT_PLUGIN_DIR"/platforms/libqminimal.so \
    "$QT_PLUGIN_DIR"/xcbglintegrations/*.so "$QT_PLUGIN_DIR"/imageformats/libqjpeg.so \
    "$QT_PLUGIN_DIR"/imageformats/libqgif.so "$QT_PLUGIN_DIR"/imageformats/libqico.so "$QT_PLUGIN_DIR"/imageformats/libqwebp.so; do
    [ ! -f "$plugin" ] || copy_plugin "${plugin#"$QT_PLUGIN_DIR/"}"
done
for method in compose ibus; do
    plugin="platforminputcontexts/lib${method}platforminputcontextplugin.so"
    [ ! -f "$QT_PLUGIN_DIR/$plugin" ] || copy_plugin "$plugin"
done
fcitx_found=0
if [ "$INPUT_METHOD" = auto ] || [ "$INPUT_METHOD" = fcitx ]; then
    for plugin in platforminputcontexts/libfcitx5platforminputcontextplugin.so platforminputcontexts/libfcitxplatforminputcontextplugin.so; do
        if [ -f "$QT_PLUGIN_DIR/$plugin" ]; then copy_plugin "$plugin"; fcitx_found=1; fi
    done
fi
if [ "$INPUT_METHOD" = auto ]; then
    if [ -f "$BIN_DIR/plugins/platforminputcontexts/libibusplatforminputcontextplugin.so" ]; then INPUT_METHOD=ibus
    elif [ -f "$BIN_DIR/plugins/platforminputcontexts/libcomposeplatforminputcontextplugin.so" ]; then INPUT_METHOD=compose
    else fail "Qt 6 安装没有 IBus/Compose 输入上下文插件。"; fi
elif [ "$INPUT_METHOD" = fcitx ]; then
    [ "$fcitx_found" = 1 ] || fail "所选 Qt 6 安装缺少匹配的 Fcitx 插件；请选择 IBus/Compose 或安装该 Qt 6 的插件。"
else
    [ -f "$BIN_DIR/plugins/platforminputcontexts/lib${INPUT_METHOD}platforminputcontextplugin.so" ] || fail "所选 Qt 6 安装缺少 $INPUT_METHOD 插件。"
fi
fcitx_notices="$QT_DIR/share/licenses/fcitx5-qt"
if [ -f "$BIN_DIR/plugins/platforminputcontexts/libfcitx5platforminputcontextplugin.so" ] && [ -d "$fcitx_notices" ]; then
    find -L "$fcitx_notices" -print0 > "$WORK_DIR/fcitx-notice-files"
    while IFS= read -r -d '' notice; do
        [[ "$(realpath -e -- "$notice")" == "$QT_DIR/"* ]] || fail "Fcitx 许可或源码链接越出选择的安装：$notice"
    done < "$WORK_DIR/fcitx-notice-files"
    mkdir -p "$PKG_ROOT/share/licenses"
    cp -RL -- "$fcitx_notices" "$PKG_ROOT/share/licenses/fcitx5-qt"
fi
printf '%s\n' "$INPUT_METHOD" > "$PKG_ROOT/input-method"
find "$BIN_DIR/plugins" "$BIN_DIR/qml" -type f -name '*.so*' -print0 > "$WORK_DIR/plugin-files"
while IFS= read -r -d '' plugin; do collect_runtime_dependencies "$plugin" "$BIN_DIR" "$QT_LIB_DIR"; done < "$WORK_DIR/plugin-files"
cat > "$BIN_DIR/qt.conf" <<'QTC_EOF'
[Paths]
Prefix=.
Plugins=plugins
QmlImports=qml
QTC_EOF
find "$BIN_DIR" -type f \( -name 'pointmatchguide' -o -name '*.so*' \) -print0 > "$WORK_DIR/runtime-files"
while IFS= read -r -d '' file; do validate_runtime_bundle "$file" "$BIN_DIR"; done < "$WORK_DIR/runtime-files"
python3 "$SCRIPT_DIR/linuxabicheck.py" "$PKG_ROOT"
cat > "$PKG_ROOT/run.sh" <<'RUN_EOF'
#!/usr/bin/env bash
set -euo pipefail
APP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export LD_LIBRARY_PATH="$APP_ROOT/bin"
export QT_PLUGIN_PATH="$APP_ROOT/bin/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="$APP_ROOT/bin/plugins/platforms"
export QML_IMPORT_PATH="$APP_ROOT/bin/qml"
export QML2_IMPORT_PATH="$APP_ROOT/bin/qml"
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
configured_method="$(cat "$APP_ROOT/input-method")"
input_plugin() {
    case "$1" in
        ibus|compose) [ -f "$APP_ROOT/bin/plugins/platforminputcontexts/lib${1}platforminputcontextplugin.so" ] ;;
        fcitx|fcitx5) [ -f "$APP_ROOT/bin/plugins/platforminputcontexts/libfcitx5platforminputcontextplugin.so" ] || [ -f "$APP_ROOT/bin/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so" ] ;;
        *) return 1 ;;
    esac
}
requested_method="${QT_IM_MODULE:-$configured_method}"
if ! input_plugin "$requested_method"; then
    echo "输入法 $requested_method 未部署，使用包内 $configured_method。" >&2
    requested_method="$configured_method"
fi
input_plugin "$requested_method" || { echo "错误：默认输入法模块未部署：$requested_method。" >&2; exit 1; }
export QT_IM_MODULE="$requested_method"
cd "$APP_ROOT/bin"
exec ./pointmatchguide "$@"
RUN_EOF
chmod +x "$PKG_ROOT/run.sh"
cat > "$PKG_ROOT/使用说明.txt" <<DOC_EOF
PointMatchGuide $VERSION / Qt $qt_version / QML Release

目录包：./run.sh；单文件包：chmod +x ${PKG_NAME}.run && ./${PKG_NAME}.run
使用 X11/XWayland（默认 xcb）；系统图形驱动和基础库由目标系统提供。
Linux 发布基线为 Ubuntu 20.04 x86_64 / glibc 2.31；C++ 运行库随包部署。
Qt XCB 的 libxcb/libxkbcommon 依赖（含 cursor）和 PCRE2 16 位运行库随包部署，无需另装。
bin/ 与可写的 etc/ 必须相邻；p61850.ini 首次启动服务时生成。请部署到用户可写目录。
Qt 插件和 QML 模块由 run.sh/qt.conf 指向包内路径；不继承开发机的库或模块搜索目录。
默认输入法：$INPUT_METHOD。IBus 中文转换需要目标机运行 IBus；Compose 只提供组合键输入。
默认打包同时部署所选 Qt 6 SDK 中已有的 Fcitx/Fcitx5 插件；--input-method=fcitx 可要求插件存在并设为默认。
中文转换需要目标桌面运行对应的 IBus/Fcitx 服务及中文引擎；不能混用其他 Qt SDK 的输入法插件。
Fcitx5 Qt 插件的上游许可、通知及原始源码归档（SDK 提供时）位于 share/licenses/fcitx5-qt/。
可用 QT_IM_MODULE 选择包内已部署的输入法；继承了未部署的模块时回退包内默认值。
MMS 102/网络助手特权操作仍通过 pkexec 授权。用户配置保存在 Qt 用户配置目录。
DOC_EOF
if [ "$DIR_ONLY" = 1 ]; then
    target="$DIST_DIR/$PKG_NAME"
    [ ! -L "$target" ] || fail "发布目录是符号链接，未替换。"
    if [ -e "$target" ]; then
        PUBLISH_TARGET="$target"
        PUBLISH_BACKUP="$WORK_DIR/previous-package"
        mv -- "$target" "$PUBLISH_BACKUP"
    fi
    mv -- "$PKG_ROOT" "$target"
    PUBLISH_BACKUP=""
    echo "目录包：$target"
else
    launcher="$WORK_DIR/$PKG_NAME.run"
    cat > "$launcher" <<'SFX_EOF'
#!/usr/bin/env bash
set -euo pipefail
archive_line="$(awk '/^__ARCHIVE_BELOW__/ {print NR+1;exit}' "$0")"
[ -n "$archive_line" ] || { echo "无效发布包" >&2; exit 1; }
PACKAGE_TEMP="$(mktemp -d "${TMPDIR:-/tmp}/pmg_XXXXXX")"
trap 'rm -rf -- "$PACKAGE_TEMP"' EXIT
if ! tail -n +"$archive_line" "$0" | tar xz -C "$PACKAGE_TEMP"; then echo "解压失败" >&2; exit 1; fi
"$PACKAGE_TEMP/run.sh" "$@"
exit $?
__ARCHIVE_BELOW__
SFX_EOF
    tar -C "$PKG_ROOT" -czf "$WORK_DIR/archive.tar.gz" .
    cat "$WORK_DIR/archive.tar.gz" >> "$launcher"
    chmod +x "$launcher"
    [ ! -L "$DIST_DIR/$PKG_NAME.run" ] || fail "发布文件是符号链接，未替换。"
    mv -f -- "$launcher" "$DIST_DIR/$PKG_NAME.run"
    echo "单文件包：$DIST_DIR/$PKG_NAME.run"
fi
