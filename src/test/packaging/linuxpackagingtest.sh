#!/usr/bin/env bash
set -euo pipefail
# Exercise the complete entry point with temporary SDK/build fixtures, never the product executable.
TEST_SOURCE_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
TEST_ROOT="$(mktemp -d)"
trap 'rm -rf -- "$TEST_ROOT"' EXIT
FIXTURE_REPO="$TEST_ROOT/repo with spaces"
FIXTURE_QT="$TEST_ROOT/Qt 6 kit"
FIXTURE_BUILD="$FIXTURE_REPO/.build/linux-qt6-release"
FIXTURE_DEP="$FIXTURE_REPO/install"
TOOLS="$TEST_ROOT/tools"
SYSTEM_LIBS="$TEST_ROOT/system libs"
mkdir -p "$FIXTURE_REPO/packaging" "$FIXTURE_REPO/src/ui/widgets" "$FIXTURE_BUILD" "$FIXTURE_DEP/bin" "$TOOLS" "$SYSTEM_LIBS"
cp "$TEST_SOURCE_ROOT/packaging/package_linux.sh" "$TEST_SOURCE_ROOT/packaging/linuxdependencies.sh" "$TEST_SOURCE_ROOT/packaging/linuxqmlimports.py" "$TEST_SOURCE_ROOT/packaging/linuxabicheck.py" "$FIXTURE_REPO/packaging/"
cp -R "$TEST_SOURCE_ROOT/src/ui/qml" "$FIXTURE_REPO/src/ui/"
cp -R "$TEST_SOURCE_ROOT/src/ui/widgets/qml" "$FIXTURE_REPO/src/ui/widgets/"
# Executable-registered imports do not have directories in the selected Qt SDK.
printf '%s\n' 'import PointMatch.Window 1.0' 'import PointMatch.Document 1.0' 'import PointMatch.Clipboard 1.0' > "$FIXTURE_REPO/src/ui/widgets/qml/runtimeimports.qml"
# Local JavaScript is embedded in QRC rather than deployed as an SDK module.
mkdir -p "$FIXTURE_REPO/src/ui/qml/scripts"
printf '.pragma library\nfunction value() { return 1; }\n' > "$FIXTURE_REPO/src/ui/qml/scripts/fixture.js"
printf 'import QtQuick\nimport "scripts/fixture.js" as Fixture\nItem { property int value: Fixture.value() }\n' > "$FIXTURE_REPO/src/ui/qml/scriptimport.qml"
# This source version intentionally differs; packaging must consume the selected cache version.
printf 'project(PointMatchGuide VERSION 1.2.0)\n' > "$FIXTURE_REPO/src/CMakeLists.txt"
mkdir -p "$FIXTURE_QT/bin" "$FIXTURE_QT/lib/cmake/Qt6" "$FIXTURE_QT/libexec" "$FIXTURE_QT/qml" "$FIXTURE_QT/plugins"
cat > "$FIXTURE_QT/bin/qmake6" <<'QMAKE'
#!/usr/bin/env bash
set -euo pipefail
prefix="$(cd "$(dirname "$0")/.." && pwd)"
case "$2" in
QT_VERSION) echo "${FAKE_QT_VERSION:-6.10.0}" ;;
QT_INSTALL_PREFIX) echo "$prefix" ;;
QT_INSTALL_LIBS) echo "$prefix/lib" ;;
QT_INSTALL_PLUGINS) echo "$prefix/plugins" ;;
QT_INSTALL_QML) echo "$prefix/qml" ;;
QT_INSTALL_LIBEXECS) echo "$prefix/libexec" ;;
QT_INSTALL_BINS) echo "$prefix/bin" ;;
*) exit 1 ;;
esac
QMAKE
cat > "$FIXTURE_QT/libexec/qmlimportscanner" <<'SCANNER'
#!/usr/bin/env python3
import json, os, pathlib, sys
prefix = pathlib.Path(__file__).resolve().parents[1]
with open(os.environ['FAKE_SCANNER_LOG'], 'a') as log:
    log.write(json.dumps(sys.argv[1:]) + '\n')
mode = os.environ.get('FAKE_SCANNER_MODE', '')
if mode == 'failed': sys.exit(2)
if mode == 'invalid': print('{invalid'); sys.exit(0)
if mode == 'empty': print('[]'); sys.exit(0)
names = ['QtQuick', 'QtQuick.Controls', 'QtQuick.Controls.Basic', 'QtQuick.Layouts', 'QtQuick.Shapes', 'QtQuick.Dialogs']
records = [{'type':'module', 'name':name, 'path':str(prefix/'qml'/name.replace('.', '/')), 'relativePath':name.replace('.', '/'), 'plugin':'qmlfixtureplugin'} for name in names]
records += [{'type':'module', 'name':name} for name in ['PointMatch.Window', 'PointMatch.Document', 'PointMatch.Clipboard', 'QtQuick.Controls.NativeFixture']]
records += [{'type':'directory', 'name':'controls', 'path':'qrc:/controls'}]
source = pathlib.Path(sys.argv[sys.argv.index('-rootPath') + 1])
script = source / 'scripts/fixture.js'
if script.is_file():
    records.append({'type':'javascript', 'name':'scripts/fixture.js', 'path':str(script)})
if mode == 'unknown': records.append({'type':'module', 'name':'QtQuick.Unresolved'})
if mode == 'unknown-style': records.append({'type':'module', 'name':'QtQuick.Controls.Unlisted'})
if mode == 'unknown-runtime': records.append({'type':'module', 'name':'PointMatch.Unknown'})
if mode == 'invalid-record': records.append({'type':'unknown', 'name':'unexpected'})
print(json.dumps(records))
SCANNER
for module in QtQuick QtQuick/Controls QtQuick/Controls/Basic QtQuick/Layouts QtQuick/Shapes QtQuick/Dialogs; do
    mkdir -p "$FIXTURE_QT/qml/$module"
    printf 'module %s\nplugin qmlfixtureplugin\n' "${module//\//.}" > "$FIXTURE_QT/qml/$module/qmldir"
    printf 'QML runtime\n' > "$FIXTURE_QT/qml/$module/runtime.qml"
    printf 'QML plugin\n' > "$FIXTURE_QT/qml/$module/libqmlfixtureplugin.so"
    printf 'development symbols\n' > "$FIXTURE_QT/qml/$module/libqmlfixtureplugin.so.debug"
    printf 'development types\n' > "$FIXTURE_QT/qml/$module/plugins.qmltypes"
done
printf 'optional import QtQuick.Controls.NativeFixture auto\n' >> "$FIXTURE_QT/qml/QtQuick/Controls/qmldir"
# An unrelated child module must not be copied just because QtQuick was selected.
mkdir -p "$FIXTURE_QT/qml/QtQuick/Unused"
printf 'module QtQuick.Unused\n' > "$FIXTURE_QT/qml/QtQuick/Unused/qmldir"
printf 'unused\n' > "$FIXTURE_QT/qml/QtQuick/Unused/unneeded.qml"
for plugin in platforms/libqxcb.so platforms/libqoffscreen.so sqldrivers/libqsqlite.so imageformats/libqsvg.so iconengines/libqsvgicon.so platforminputcontexts/libibusplatforminputcontextplugin.so platforminputcontexts/libcomposeplatforminputcontextplugin.so; do
    mkdir -p "$FIXTURE_QT/plugins/$(dirname "$plugin")"
    printf 'Qt6 plugin %s\n' "$plugin" > "$FIXTURE_QT/plugins/$plugin"
done
for name in Core Quick Qml QuickDialogs2QuickImpl Svg Sql; do printf 'Qt6 %s\n' "$name" > "$FIXTURE_QT/lib/libQt6$name.so.6"; done
printf 'private transitive runtime\n' > "$FIXTURE_QT/lib/libFixturePrivate.so.1"
for name in libFcitxQt6DBusAddons.so.1 libFcitx5Qt6DBusAddons.so.1; do
    printf 'Qt6 Fcitx runtime %s\n' "$name" > "$FIXTURE_QT/lib/$name"
done
for name in libstdc++.so.6 libgcc_s.so.1; do printf 'C++ runtime %s\n' "$name" > "$FIXTURE_QT/lib/$name"; done
for name in libxcb.so.1 libxcb-cursor.so.0 libxcb-image.so.0 libxcb-util.so.1 libxcb-render-util.so.0 libxcb-render.so.0 libxkbcommon.so.0 libxkbcommon-x11.so.0 libpcre2-16.so.0 libicuuc.so.66 libicui18n.so.66 libicudata.so.66; do
    printf 'system XCB/XKB runtime %s\n' "$name" > "$SYSTEM_LIBS/$name"
done
for name in libfcitx-utils.so.0 libFcitx5Utils.so.2; do
    printf 'system Fcitx transitive runtime %s\n' "$name" > "$SYSTEM_LIBS/$name"
done
cat > "$TOOLS/ldd" <<'LDD'
#!/usr/bin/env bash
set -euo pipefail
case "${FAKE_LDD_MODE:-}" in
missing) echo 'libQt6Core.so.6 => not found'; exit 0 ;;
icu-missing) echo 'libicuuc.so.66 => not found'; exit 0 ;;
runtime) echo 'libQt7Core.so.7 => /usr/lib/libQt7Core.so.7 (0x1234)'; exit 0 ;;
failed) exit 1 ;;
esac
if [ "${FAKE_LDD_MODE:-}" = xcb-missing ] && [[ "$1" == */libqxcb.so ]]; then
    echo 'libxcb-cursor.so.0 => not found'; exit 0
fi
if [[ "$1" == */libfcitxplatforminputcontextplugin.so || "$1" == */libfcitx5platforminputcontextplugin.so ]]; then
    case "${FAKE_LDD_MODE:-}" in
        fcitx-missing) echo 'libFcitxQt6DBusAddons.so.1 => not found'; exit 0 ;;
        fcitx-qt5) echo 'libQt5Core.so.5 => /usr/lib/libQt5Core.so.5 (0x1234)'; exit 0 ;;
    esac
fi
names=(libQt6Core.so.6 libQt6Quick.so.6 libQt6Qml.so.6 libstdc++.so.6 libgcc_s.so.1 libpcre2-16.so.0 libicuuc.so.66 libicui18n.so.66 libicudata.so.66)
case "$1" in *qmlfixtureplugin.so) names+=(libQt6QuickDialogs2QuickImpl.so.6 libFixturePrivate.so.1);; *qsvg*.so) names+=(libQt6Svg.so.6);; *qsqlite.so) names+=(libQt6Sql.so.6);; esac
case "$1" in *libqxcb.so|*libxcb-cursor.so.0|*libxkbcommon-x11.so.0) names+=(libxcb.so.1 libxcb-cursor.so.0 libxcb-image.so.0 libxcb-util.so.1 libxcb-render-util.so.0 libxcb-render.so.0 libxkbcommon.so.0 libxkbcommon-x11.so.0);; esac
case "$1" in
    *libfcitxplatforminputcontextplugin.so) names+=(libFcitxQt6DBusAddons.so.1 libfcitx-utils.so.0) ;;
    *libfcitx5platforminputcontextplugin.so) names+=(libFcitx5Qt6DBusAddons.so.1 libFcitx5Utils.so.2) ;;
    *libFcitxQt6DBusAddons.so.1) names+=(libfcitx-utils.so.0) ;;
    *libFcitx5Qt6DBusAddons.so.1) names+=(libFcitx5Utils.so.2) ;;
esac
IFS=: read -r -a paths <<< "${LD_LIBRARY_PATH:-}"
for name in "${names[@]}"; do
    resolved=""
    for path in "${paths[@]}"; do
        if [ -f "$path/$name" ]; then resolved="$path/$name"; break; fi
    done
    # Model the product's developer RUNPATH. The final bundle check must reject a leak.
    case "$name" in
        libxcb*.so*|libxkbcommon*.so*|libpcre2-16.so.*)
            if [ -z "$resolved" ] || [ "${FAKE_LDD_MODE:-}" = xcb-leak ]; then
                resolved="/usr/lib/../..$FAKE_SYSTEM_LIB_ROOT/$name"
            fi ;;
        libfcitx-utils.so.0|libFcitx5Utils.so.2)
            if [ -z "$resolved" ] || [ "${FAKE_LDD_MODE:-}" = fcitx-leak ]; then
                resolved="/usr/lib/../..$FAKE_SYSTEM_LIB_ROOT/$name"
            fi ;;
        libicu*.so*)
            if [ -z "$resolved" ] || [ "${FAKE_LDD_MODE:-}" = icu-leak ]; then
                resolved="/usr/lib/../..$FAKE_SYSTEM_LIB_ROOT/$name"
            fi ;;
        *) if [ -z "$resolved" ] || [ "${FAKE_LDD_MODE:-}" = leak ]; then resolved="$FAKE_QT_ROOT/lib/$name"; fi ;;
    esac
    printf '%s => %s (0x1234)\n' "$name" "$resolved"
done
printf 'libc.so.6 => /lib/libc.so.6 (0x1234)\n'
LDD
cat > "$TOOLS/readelf" <<'READELF'
#!/usr/bin/env bash
set -euo pipefail
[ "${FAKE_ABI_MODE:-}" != failed ] || exit 1
glibc=GLIBC_2.31
if [ "${FAKE_ABI_MODE:-}" = high ] && [[ "${@: -1}" == */qml/* ]]; then glibc=GLIBC_2.34; fi
if [ "${FAKE_ABI_MODE:-}" = fcitx-high ] && [[ "${@: -1}" == */libfcitx*platforminputcontextplugin.so ]]; then glibc=GLIBC_2.34; fi
cat <<VERSIONS
Version needs section '.gnu.version_r' contains 3 entries:
  0x0000: Version: 1 File: libc.so.6 Cnt: 1
  0x0010: Name: $glibc Flags: none Version: 2
  0x0020: Version: 1 File: libstdc++.so.6 Cnt: 2
  0x0030: Name: GLIBCXX_3.4.28 Flags: none Version: 3
  0x0040: Name: CXXABI_1.3.12 Flags: none Version: 4
  0x0048: Version: 1 File: libgcc_s.so.1 Cnt: 1
  0x0050: Name: GCC_3.0 Flags: none Version: 5
Version definition section '.gnu.version_d' contains 3 entries:
  0x0010: Rev: 1 Flags: none Index: 2 Cnt: 1 Name: GLIBCXX_3.4.28
  0x0020: Rev: 1 Flags: none Index: 3 Cnt: 1 Name: CXXABI_1.3.12
  0x0030: Rev: 1 Flags: none Index: 4 Cnt: 1 Name: GCC_3.0
VERSIONS
READELF
cat > "$TOOLS/mv" <<'MV'
#!/usr/bin/env bash
set -euo pipefail
source_path="${@: -2:1}"
if [ "${FAKE_FAIL_PUBLISH:-0}" = 1 ] && [[ "$source_path" == */.pmg-package.*/PointMatchGuide_* ]]; then
    echo 'simulated final publish failure' >&2
    exit 1
fi
exec /bin/mv "$@"
MV
cat > "$TOOLS/find" <<'FIND'
#!/usr/bin/env bash
set -euo pipefail
[ "${FAKE_FIND_FAILED:-0}" != 1 ] || exit 1
exec /usr/bin/find "$@"
FIND
cat > "$FIXTURE_DEP/bin/pointmatchguide" <<'APP'
#!/usr/bin/env python3
import json, os, pathlib, sys
etc = pathlib.Path('../etc')
etc.joinpath('runtime.txt').write_text('writable')
with open(os.environ['FAKE_RUN_RECORD'], 'w') as output:
    json.dump({'cwd':str(pathlib.Path.cwd()), 'args':sys.argv[1:], 'etc':etc.is_dir(), 'env':{name:os.environ.get(name) for name in ['LD_LIBRARY_PATH','QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QML_IMPORT_PATH','QML2_IMPORT_PATH','QT_IM_MODULE']}}, output)
APP
chmod +x "$FIXTURE_QT/bin/qmake6" "$FIXTURE_QT/libexec/qmlimportscanner" "$TOOLS/ldd" "$TOOLS/readelf" "$TOOLS/mv" "$TOOLS/find" "$FIXTURE_DEP/bin/pointmatchguide"
export PATH="$TOOLS:$PATH" FAKE_QT_ROOT="$FIXTURE_QT" FAKE_SYSTEM_LIB_ROOT="$SYSTEM_LIBS" FAKE_SCANNER_LOG="$TEST_ROOT/scanner.log" FAKE_RUN_RECORD="$TEST_ROOT/run.json"
PACKAGE="$FIXTURE_REPO/packaging/package_linux.sh"
OUT="$FIXTURE_REPO/dist"
PRODUCT="$OUT/PointMatchGuide_9.8.7"
write_cache() {
    cat > "$FIXTURE_BUILD/CMakeCache.txt" <<CACHE
CMAKE_HOME_DIRECTORY:INTERNAL=$FIXTURE_REPO/src
CMAKE_BUILD_TYPE:STRING=Release
CMAKE_PROJECT_VERSION:STATIC=9.8.7
BUILD_TESTING:BOOL=ON
Qt6_DIR:PATH=$FIXTURE_QT/lib/cmake/Qt6
DEP_ROOT:PATH=$FIXTURE_DEP
CACHE
}
run_package() { bash "$PACKAGE" "$@" > "$TEST_ROOT/package.log" 2>&1; }
expect_failure() {
    local label="$1"; shift
    if run_package "$@"; then echo "FAIL: $label" >&2; cat "$TEST_ROOT/package.log" >&2; exit 1; fi
    [ ! -e "$PRODUCT" ] || test "$(cat "$PRODUCT/sentinel")" = original
    echo "PASS: $label（原发布包保留）"
}
write_cache
test ! -e "$FIXTURE_REPO/3rdparty"
if ! run_package --dir; then cat "$TEST_ROOT/package.log" >&2; exit 1; fi
for file in bin/pointmatchguide bin/qt.conf bin/libstdc++.so.6 bin/libgcc_s.so.1 bin/libQt6QuickDialogs2QuickImpl.so.6 bin/libFixturePrivate.so.1 bin/libQt6Svg.so.6 bin/libQt6Sql.so.6 bin/plugins/platforms/libqxcb.so bin/plugins/sqldrivers/libqsqlite.so bin/qml/QtQuick/Controls/Basic/qmldir bin/qml/QtQuick/Dialogs/libqmlfixtureplugin.so; do test -f "$PRODUCT/$file"; done
for name in libxcb.so.1 libxcb-cursor.so.0 libxcb-image.so.0 libxcb-util.so.1 libxcb-render-util.so.0 libxcb-render.so.0 libxkbcommon.so.0 libxkbcommon-x11.so.0 libpcre2-16.so.0 libicuuc.so.66 libicui18n.so.66 libicudata.so.66; do
    cmp "$SYSTEM_LIBS/$name" "$PRODUCT/bin/$name"
    test ! -L "$PRODUCT/bin/$name"
done
echo 'PASS: 完整目录包含系统 XCB cursor、helper 链、XKB、PCRE2-16 及 ICU 运行库'
test "$(cat "$PRODUCT/input-method")" = ibus
test -d "$PRODUCT/etc"
test ! -e "$PRODUCT/licenses"
test ! -e "$PRODUCT/bin/qml/QtQuick/Unused"
test ! -e "$PRODUCT/bin/qml/PointMatch"
echo 'PASS: 应用内注册的 Window、Document、Clipboard 无需外部 QML 模块目录'
test ! -e "$PRODUCT/bin/qml/scripts/fixture.js"
echo 'PASS: QRC 内嵌 JavaScript 导入不作为外部 SDK 模块部署'
test -z "$(find "$PRODUCT" -name '*.debug' -o -name '*.qmltypes')"
rg -q '^QmlImports=qml$' "$PRODUCT/bin/qt.conf"
python3 - "$FAKE_SCANNER_LOG" "$FIXTURE_REPO" <<'CHECK'
import json, pathlib, sys
calls=[json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
assert len(calls)==2
assert {call[call.index('-rootPath')+1] for call in calls}=={sys.argv[2]+'/src/ui/qml',sys.argv[2]+'/src/ui/widgets/qml'}
CHECK
echo 'PASS: 默认 dist、缓存版本、Qt6 QML/插件传递依赖和运行资源'
QT_IM_MODULE=fcitx LD_LIBRARY_PATH=/developer/libs QML_IMPORT_PATH=/developer/qml QML2_IMPORT_PATH=/developer/qml QT_PLUGIN_PATH=/developer/plugins "$PRODUCT/run.sh" 'argument with spaces' > "$TEST_ROOT/run.log" 2>&1
python3 - "$FAKE_RUN_RECORD" "$PRODUCT" <<'CHECK'
import json, sys
record=json.load(open(sys.argv[1])); root=sys.argv[2]
assert record['args']==['argument with spaces'] and record['etc']
assert record['cwd']==root+'/bin'
assert record['env']=={'LD_LIBRARY_PATH':root+'/bin','QT_PLUGIN_PATH':root+'/bin/plugins','QT_QPA_PLATFORM_PLUGIN_PATH':root+'/bin/plugins/platforms','QML_IMPORT_PATH':root+'/bin/qml','QML2_IMPORT_PATH':root+'/bin/qml','QT_IM_MODULE':'ibus'}
CHECK
QT_IM_MODULE=compose "$PRODUCT/run.sh"
python3 - "$FAKE_RUN_RECORD" <<'CHECK'
import json,sys
assert json.load(open(sys.argv[1]))['env']['QT_IM_MODULE']=='compose'
CHECK
echo 'PASS: launcher 隔离开发机路径，输入法回退及已部署覆盖，bin/../etc 可写'
if ! run_package; then cat "$TEST_ROOT/package.log" >&2; exit 1; fi
QT_IM_MODULE=fcitx "$PRODUCT.run" 'self extracting argument' > "$TEST_ROOT/run.log" 2>&1
python3 - "$FAKE_RUN_RECORD" <<'CHECK'
import json,pathlib,sys
record=json.load(open(sys.argv[1]))
assert record['args']==['self extracting argument'] and record['etc']
assert not pathlib.Path(record['cwd']).exists()
CHECK
echo 'PASS: .run 自解压、传参和临时目录清理'
printf 'original' > "$PRODUCT/sentinel"
FAKE_FAIL_PUBLISH=1 expect_failure '第二次 mv 失败恢复旧目录包' --dir
expect_failure '拒绝未知参数' --unknown
expect_failure '拒绝任意 exe 路径' --dir --exe=/tmp/pointmatchguide
expect_failure '拒绝不存在的构建目录' --dir --build-dir="$TEST_ROOT/missing"
sed -i 's/CMAKE_BUILD_TYPE:STRING=Release/CMAKE_BUILD_TYPE:STRING=Debug/' "$FIXTURE_BUILD/CMakeCache.txt"
expect_failure '拒绝 Debug 缓存' --dir; write_cache
printf 'CMAKE_CONFIGURATION_TYPES:STRING=Debug;Release\n' >> "$FIXTURE_BUILD/CMakeCache.txt"
sed -i 's/CMAKE_BUILD_TYPE:STRING=Release/CMAKE_BUILD_TYPE:STRING=Debug/' "$FIXTURE_BUILD/CMakeCache.txt"
mkdir -p "$FIXTURE_DEP/bin/Release"
cp "$FIXTURE_DEP/bin/pointmatchguide" "$FIXTURE_DEP/bin/Release/pointmatchguide"
expect_failure '多配置 Debug 输出根存在旧 Release 文件仍拒绝' --dir
write_cache
sed -i "s|CMAKE_HOME_DIRECTORY:INTERNAL=.*|CMAKE_HOME_DIRECTORY:INTERNAL=$FIXTURE_REPO/src/ui|" "$FIXTURE_BUILD/CMakeCache.txt"
expect_failure '拒绝独立测试构建缓存' --dir; write_cache
FAKE_QT_VERSION=7.0.0 expect_failure 'SDK 必须匹配 Qt6' --dir
FAKE_QT_VERSION=6.7.3 expect_failure '拒绝 Qt6.8 以下' --dir
FAKE_LDD_MODE=runtime expect_failure '动态依赖必须匹配 Qt6' --dir
FAKE_LDD_MODE=missing expect_failure '缺依赖停止' --dir
FAKE_LDD_MODE=failed expect_failure 'ldd 工具失败停止' --dir
FAKE_LDD_MODE=leak expect_failure '拒绝开发机 RUNPATH 泄漏' --dir
FAKE_LDD_MODE=xcb-missing expect_failure 'Qt XCB cursor 缺失时停止发布' --dir
FAKE_LDD_MODE=xcb-leak expect_failure 'XCB/XKB 运行库不能由系统路径掩盖包内缺失' --dir
FAKE_LDD_MODE=icu-missing expect_failure 'ICU 运行库缺失时停止发布' --dir
FAKE_LDD_MODE=icu-leak expect_failure 'ICU 运行库不能由系统路径掩盖包内缺失' --dir
FAKE_FIND_FAILED=1 expect_failure '依赖枚举工具失败停止' --dir
FAKE_ABI_MODE=high expect_failure 'QML 插件超出 Ubuntu20 glibc 基线停止' --dir
FAKE_ABI_MODE=failed expect_failure 'ABI 检查工具失败停止' --dir
for mode in failed invalid empty unknown unknown-style; do FAKE_SCANNER_MODE="$mode" expect_failure "scanner $mode 停止" --dir; done
FAKE_SCANNER_MODE=invalid-record expect_failure 'scanner 未知记录类型停止' --dir
rg -q 'QML import 扫描器返回无效模块记录' "$TEST_ROOT/package.log"
FAKE_SCANNER_MODE=unknown-runtime expect_failure '未注册的 PointMatch 模块停止' --dir
rg -q 'QML 模块未解析：PointMatch.Unknown' "$TEST_ROOT/package.log"
printf 'import PointMatch.Unknown 1.0\n' > "$FIXTURE_REPO/src/ui/widgets/qml/unknownruntime.qml"
expect_failure 'scanner 漏报的未注册 PointMatch 导入停止' --dir
rg -q '缺少实际使用的 QML 模块：PointMatch.Unknown' "$TEST_ROOT/package.log"
rm "$FIXTURE_REPO/src/ui/widgets/qml/unknownruntime.qml"
mv "$FIXTURE_QT/qml/QtQuick/Dialogs/libqmlfixtureplugin.so" "$FIXTURE_QT/qml/QtQuick/Dialogs/plugin.saved"
expect_failure '缺少 Quick Dialogs QML 插件停止' --dir
mv "$FIXTURE_QT/qml/QtQuick/Dialogs/plugin.saved" "$FIXTURE_QT/qml/QtQuick/Dialogs/libqmlfixtureplugin.so"
printf 'import QtQuick.Controls.NativeFixture\n' > "$FIXTURE_REPO/src/ui/qml/linuxinvalid.qml"
expect_failure 'Linux 源码显式导入未解析平台模块时停止' --dir
rm "$FIXTURE_REPO/src/ui/qml/linuxinvalid.qml"
OTHER_QT="$TEST_ROOT/other kit"
mkdir -p "$OTHER_QT"
cp -R "$FIXTURE_QT/." "$OTHER_QT/"
expect_failure '拒绝缓存与 Qt SDK 不一致' --dir --qt="$OTHER_QT"
expect_failure '显式 Fcitx 只使用所选 SDK 的插件' --dir --input-method=fcitx
mv "$FIXTURE_QT/plugins/platforminputcontexts/libibusplatforminputcontextplugin.so" "$FIXTURE_QT/plugins/platforminputcontexts/ibus.saved"
expect_failure '显式 IBus 缺失停止' --dir --input-method=ibus
if ! run_package --dir --input-method=auto; then cat "$TEST_ROOT/package.log" >&2; exit 1; fi
test "$(cat "$PRODUCT/input-method")" = compose
printf 'original' > "$PRODUCT/sentinel"
echo 'PASS: Qt6 SDK 无 IBus 时 auto 选择 Compose'
mv "$FIXTURE_QT/plugins/platforminputcontexts/ibus.saved" "$FIXTURE_QT/plugins/platforminputcontexts/libibusplatforminputcontextplugin.so"
for plugin in platforms/libqxcb.so sqldrivers/libqsqlite.so imageformats/libqsvg.so iconengines/libqsvgicon.so; do
    mv "$FIXTURE_QT/plugins/$plugin" "$FIXTURE_QT/plugins/saved.so"
    expect_failure "缺少必需插件 $plugin 停止" --dir
    mv "$FIXTURE_QT/plugins/saved.so" "$FIXTURE_QT/plugins/$plugin"
done
mv "$FIXTURE_QT/libexec/qmlimportscanner" "$FIXTURE_QT/libexec/scanner.saved"
expect_failure '缺少 scanner 停止' --dir
mv "$FIXTURE_QT/libexec/scanner.saved" "$FIXTURE_QT/libexec/qmlimportscanner"
printf 'external plugin\n' > "$TEST_ROOT/external.so"
mv "$FIXTURE_QT/plugins/platforms/libqxcb.so" "$FIXTURE_QT/plugins/platforms/xcb.saved"
ln -s "$TEST_ROOT/external.so" "$FIXTURE_QT/plugins/platforms/libqxcb.so"
expect_failure '拒绝越出 Qt SDK 的平台插件链接' --dir
rm "$FIXTURE_QT/plugins/platforms/libqxcb.so"
mv "$FIXTURE_QT/plugins/platforms/xcb.saved" "$FIXTURE_QT/plugins/platforms/libqxcb.so"
ln -s "$TEST_ROOT/external.so" "$FIXTURE_QT/qml/QtQuick/external.qml"
expect_failure '拒绝越出 Qt SDK 的 QML 资源链接' --dir
rm "$FIXTURE_QT/qml/QtQuick/external.qml"
ln -s . "$FIXTURE_QT/qml/QtQuick/loop"
expect_failure '拒绝 QML 目录链接循环' --dir
rm "$FIXTURE_QT/qml/QtQuick/loop"
# Check a same-SDK directory symlink is fully deployed rather than silently skipped.
mkdir -p "$FIXTURE_QT/shared"
printf 'shared runtime\n' > "$FIXTURE_QT/shared/shared.js"
ln -s ../../shared "$FIXTURE_QT/qml/QtQuick/shared"
if ! run_package --dir; then cat "$TEST_ROOT/package.log" >&2; exit 1; fi
test -f "$PRODUCT/bin/qml/QtQuick/shared/shared.js"
echo 'PASS: Qt SDK 内部 QML 目录链接完整部署'

# Add Fcitx only after exercising missing-plugin fallback and explicit failure.
for method in fcitx fcitx5; do
    printf 'Qt6 %s input context\n' "$method" > "$FIXTURE_QT/plugins/platforminputcontexts/lib${method}platforminputcontextplugin.so"
done
mkdir -p "$FIXTURE_QT/share/licenses/fcitx5-qt/LICENSES"
printf 'upstream license\n' > "$FIXTURE_QT/share/licenses/fcitx5-qt/LICENSES/BSD-3-Clause.txt"
printf 'upstream source notices\n' > "$FIXTURE_QT/share/licenses/fcitx5-qt/NOTICES.txt"
printf 'original source archive\n' > "$FIXTURE_QT/share/licenses/fcitx5-qt/fcitx5-qt-source.tar.gz"
if ! run_package --dir; then cat "$TEST_ROOT/package.log" >&2; exit 1; fi
test "$(cat "$PRODUCT/input-method")" = ibus
for method in fcitx fcitx5; do
    cmp "$FIXTURE_QT/plugins/platforminputcontexts/lib${method}platforminputcontextplugin.so" "$PRODUCT/bin/plugins/platforminputcontexts/lib${method}platforminputcontextplugin.so"
done
for name in libFcitxQt6DBusAddons.so.1 libFcitx5Qt6DBusAddons.so.1; do
    cmp "$FIXTURE_QT/lib/$name" "$PRODUCT/bin/$name"
done
for name in libfcitx-utils.so.0 libFcitx5Utils.so.2; do
    cmp "$SYSTEM_LIBS/$name" "$PRODUCT/bin/$name"
done
for notice in LICENSES/BSD-3-Clause.txt NOTICES.txt fcitx5-qt-source.tar.gz; do
    cmp "$FIXTURE_QT/share/licenses/fcitx5-qt/$notice" "$PRODUCT/share/licenses/fcitx5-qt/$notice"
done
for method in fcitx fcitx5; do
    QT_IM_MODULE="$method" "$PRODUCT/run.sh" 'Chinese input context'
    python3 - "$FAKE_RUN_RECORD" "$method" <<'CHECK'
import json, sys
record=json.load(open(sys.argv[1]))
assert record['env']['QT_IM_MODULE']==sys.argv[2]
assert record['args']==['Chinese input context'] and record['etc']
CHECK
done
echo 'PASS: auto 部署 Fcitx/Fcitx5 及传递依赖，保留桌面输入法且默认仍为 IBus'
if ! run_package; then cat "$TEST_ROOT/package.log" >&2; exit 1; fi
for method in fcitx fcitx5; do
    QT_IM_MODULE="$method" "$PRODUCT.run" 'Fcitx self extracting argument'
    python3 - "$FAKE_RUN_RECORD" "$method" <<'CHECK'
import json, pathlib, sys
record=json.load(open(sys.argv[1]))
assert record['env']['QT_IM_MODULE']==sys.argv[2]
assert record['args']==['Fcitx self extracting argument'] and record['etc']
assert not pathlib.Path(record['cwd']).exists()
CHECK
done
echo 'PASS: .run 保留 Fcitx/Fcitx5 桌面输入法并清理临时目录'
# Either SDK plugin filename must support explicit Fcitx packaging on its own.
for method in fcitx fcitx5; do
    other=fcitx
    [ "$method" != fcitx ] || other=fcitx5
    mv "$FIXTURE_QT/plugins/platforminputcontexts/lib${other}platforminputcontextplugin.so" "$TEST_ROOT/fcitx.saved"
    if ! run_package --dir --input-method=fcitx; then cat "$TEST_ROOT/package.log" >&2; exit 1; fi
    test "$(cat "$PRODUCT/input-method")" = fcitx
    test -f "$PRODUCT/bin/plugins/platforminputcontexts/lib${method}platforminputcontextplugin.so"
    test ! -e "$PRODUCT/bin/plugins/platforminputcontexts/lib${other}platforminputcontextplugin.so"
    if [ "$method" = fcitx5 ]; then
        test -f "$PRODUCT/share/licenses/fcitx5-qt/fcitx5-qt-source.tar.gz"
    else
        test ! -e "$PRODUCT/share/licenses/fcitx5-qt"
    fi
    env -u QT_IM_MODULE "$PRODUCT/run.sh"
    python3 - "$FAKE_RUN_RECORD" <<'CHECK'
import json, sys
assert json.load(open(sys.argv[1]))['env']['QT_IM_MODULE']=='fcitx'
CHECK
    mv "$TEST_ROOT/fcitx.saved" "$FIXTURE_QT/plugins/platforminputcontexts/lib${other}platforminputcontextplugin.so"
done
echo 'PASS: 显式 Fcitx 分别支持 Fcitx/Fcitx5 插件并作为启动默认值'
printf 'original' > "$PRODUCT/sentinel"
cp "$PRODUCT.run" "$TEST_ROOT/fcitx-original.run"
FAKE_LDD_MODE=fcitx-missing expect_failure 'Fcitx 缺少动态依赖停止'
rg -q 'libFcitxQt6DBusAddons.so.1 => not found' "$TEST_ROOT/package.log"
cmp "$PRODUCT.run" "$TEST_ROOT/fcitx-original.run"
FAKE_LDD_MODE=fcitx-qt5 expect_failure 'Fcitx 依赖 Qt5 时停止'
rg -q '运行库版本不符合 Qt 6 部署要求' "$TEST_ROOT/package.log"
cmp "$PRODUCT.run" "$TEST_ROOT/fcitx-original.run"
FAKE_LDD_MODE=fcitx-leak expect_failure 'Fcitx 传递依赖不能由系统路径掩盖包内缺失'
rg -q '发布包仍依赖开发机路径' "$TEST_ROOT/package.log"
cmp "$PRODUCT.run" "$TEST_ROOT/fcitx-original.run"
FAKE_ABI_MODE=fcitx-high expect_failure 'Fcitx 插件超出 glibc 基线停止'
cmp "$PRODUCT.run" "$TEST_ROOT/fcitx-original.run"
mv "$FIXTURE_QT/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so" "$TEST_ROOT/fcitx.saved"
ln -s "$TEST_ROOT/external.so" "$FIXTURE_QT/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
expect_failure '拒绝越出 Qt SDK 的 Fcitx 插件链接'
rg -q 'Qt 插件链接越出选择的安装' "$TEST_ROOT/package.log"
cmp "$PRODUCT.run" "$TEST_ROOT/fcitx-original.run"
rm "$FIXTURE_QT/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
mv "$TEST_ROOT/fcitx.saved" "$FIXTURE_QT/plugins/platforminputcontexts/libfcitxplatforminputcontextplugin.so"
ln -s "$TEST_ROOT/external.so" "$FIXTURE_QT/share/licenses/fcitx5-qt/external.notice"
expect_failure '拒绝越出 Qt SDK 的 Fcitx 许可或源码链接'
rg -q 'Fcitx 许可或源码链接越出选择的安装' "$TEST_ROOT/package.log"
cmp "$PRODUCT.run" "$TEST_ROOT/fcitx-original.run"
rm "$FIXTURE_QT/share/licenses/fcitx5-qt/external.notice"
echo 'PASS: Fcitx 部署失败保留原目录包及 .run 发布包'
