#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/../../../packaging/linuxdependencies.sh"

test_root="$(mktemp -d)"
trap 'rm -rf "$test_root"' EXIT
mkdir -p "$test_root/source libs" "$test_root/bundle" "$test_root/qt/lib" "$test_root/other qt"
printf 'fixture runtime\n' > "$test_root/source libs/libFixture.so.2.3.0"
ln -s libFixture.so.2.3.0 "$test_root/source libs/libFixture.so.3"
# Only dynamic-loader output is simulated; no production program is built or run.
ldd() { printf '%s\n' "$ldd_output"; return "${ldd_status:-0}"; }
ldd_output="libFixture.so.3 => $test_root/source libs/libFixture.so.3 (0x1234)"
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ""
cmp "$test_root/source libs/libFixture.so.2.3.0" "$test_root/bundle/libFixture.so.3"
test ! -L "$test_root/bundle/libFixture.so.3"
echo 'PASS: SONAME、实体复制和含空格路径'

printf 'QXlsx runtime\n' > "$test_root/source libs/libQXlsxQt6.so.1.5.1"
ln -s libQXlsxQt6.so.1.5.1 "$test_root/source libs/libQXlsxQt6.so.1"
printf 'private runtime\n' > "$test_root/source libs/libPrivate.so.1"
printf 'transitive runtime\n' > "$test_root/source libs/libTransitive.so.1"
printf 'Qt6 runtime\n' > "$test_root/qt/lib/libQt6QuickDialogs2.so.6"
ldd_output="libQXlsxQt6.so.1 => $test_root/source libs/libQXlsxQt6.so.1 (0x1234)
libPrivate.so.1 => $test_root/source libs/libPrivate.so.1 (0x1234)
libTransitive.so.1 => $test_root/source libs/libTransitive.so.1 (0x1234)
libQt6QuickDialogs2.so.6 => $test_root/qt/lib/libQt6QuickDialogs2.so.6 (0x1234)"
collect_runtime_dependencies "$test_root/dialog-plugin.so" "$test_root/bundle" "$test_root/qt/lib"
cmp "$test_root/source libs/libQXlsxQt6.so.1.5.1" "$test_root/bundle/libQXlsxQt6.so.1"
test ! -L "$test_root/bundle/libQXlsxQt6.so.1"
for name in libPrivate.so.1 libTransitive.so.1; do cmp "$test_root/source libs/$name" "$test_root/bundle/$name"; done
cmp "$test_root/qt/lib/libQt6QuickDialogs2.so.6" "$test_root/bundle/libQt6QuickDialogs2.so.6"
echo 'PASS: Qt6 QML 插件、QXlsx 和私有传递依赖'
ldd_output='linux-vdso.so.1 (0x1234)
/lib64/ld-linux-x86-64.so.2 (0x1234)
libc.so.6 => /lib/libc.so.6 (0x1234)
libGL.so.1 => /usr/lib/libGL.so.1 (0x1234)'
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ""
test ! -f "$test_root/bundle/libc.so.6"
test ! -f "$test_root/bundle/libGL.so.1"
echo 'PASS: 不复制动态加载器、虚拟库和系统图形库'

for name in libstdc++.so.6 libgcc_s.so.1; do
    linux_bundled_dependency "$name" "/usr/lib/x86_64-linux-gnu/$name"
    printf 'C++ runtime %s\n' "$name" > "$test_root/source libs/$name"
done
ldd_output="libstdc++.so.6 => $test_root/source libs/libstdc++.so.6 (0x1234)
libgcc_s.so.1 => $test_root/source libs/libgcc_s.so.1 (0x1234)"
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ''
for name in libstdc++.so.6 libgcc_s.so.1; do cmp "$test_root/source libs/$name" "$test_root/bundle/$name"; done
ldd_output="libstdc++.so.6 => $test_root/bundle/libstdc++.so.6 (0x1234)
libgcc_s.so.1 => $test_root/bundle/libgcc_s.so.1 (0x1234)"
validate_runtime_bundle "$test_root/pointmatchguide" "$test_root/bundle"
ldd_output='libstdc++.so.6 => /usr/lib/x86_64-linux-gnu/libstdc++.so.6 (0x1234)'
if validate_runtime_bundle "$test_root/pointmatchguide" "$test_root/bundle" > "$test_root/error" 2>&1; then
    echo 'FAIL: 发布包仍使用系统 C++ 运行库' >&2; exit 1
fi
echo 'PASS: C++ 运行库必须随包部署，不能由系统库掩盖缺失'

desktop_libraries=(libxcb.so.1 libxcb-cursor.so.0 libxcb-image.so.0 libxcb-util.so.1
    libxcb-render-util.so.0 libxcb-render.so.0 libxkbcommon.so.0 libxkbcommon-x11.so.0 libpcre2-16.so.0)
ldd_output=''
# Keep files private to this fixture while simulating the /usr/lib prefix from ldd.
system_fixture="/usr/lib/../..$test_root/source libs"
for name in "${desktop_libraries[@]}"; do
    linux_bundled_dependency "$name" "/lib/x86_64-linux-gnu/$name"
    linux_bundled_dependency "$name" "/usr/lib/x86_64-linux-gnu/$name"
    printf 'desktop runtime %s\n' "$name" > "$test_root/source libs/$name.1"
    ln -s "$name.1" "$test_root/source libs/$name"
    ldd_output+="$name => $system_fixture/$name (0x1234)"$'\n'
done
collect_runtime_dependencies "$test_root/libqxcb.so" "$test_root/bundle" ''
ldd_output=''
for name in "${desktop_libraries[@]}"; do
    cmp "$test_root/source libs/$name.1" "$test_root/bundle/$name"
    test ! -L "$test_root/bundle/$name"
    ldd_output+="$name => $test_root/bundle/$name (0x1234)"$'\n'
done
validate_runtime_bundle "$test_root/libqxcb.so" "$test_root/bundle"
if linux_bundled_dependency libpcre2-8.so.0 /usr/lib/x86_64-linux-gnu/libpcre2-8.so.0; then
    echo 'FAIL: PCRE 部署范围不应扩大到其它系统 PCRE 库' >&2; exit 1
fi
echo 'PASS: 系统 XCB/XKB、cursor helper 链及 PCRE2-16 以实体文件随包部署'

icu_libraries=(libicuuc.so.66 libicui18n.so.66 libicudata.so.66)
ldd_output=''
for name in "${icu_libraries[@]}"; do
    printf 'ICU runtime %s\n' "$name" > "$test_root/source libs/$name.1"
    ln -s "$name.1" "$test_root/source libs/$name"
    ldd_output+="$name => $system_fixture/$name (0x1234)"$'\n'
done
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ''
ldd_output=''
for name in "${icu_libraries[@]}"; do
    cmp "$test_root/source libs/$name.1" "$test_root/bundle/$name"
    test ! -L "$test_root/bundle/$name"
    ldd_output+="$name => $test_root/bundle/$name (0x1234)"$'\n'
done
validate_runtime_bundle "$test_root/pointmatchguide" "$test_root/bundle"
echo 'PASS: 系统 ICU uc、i18n 和 data 按 SONAME 以实体文件随包部署'

expect_failure() {
    if collect_runtime_dependencies "$test_root/pointmatchguide" "$test_root/bundle" "${1:-}" > "$test_root/error" 2>&1; then
        echo "FAIL: $2" >&2; exit 1
    fi
    echo "PASS: $2"
}
for name in libxcb-cursor.so.0 libxcb-image.so.0 libxkbcommon-x11.so.0 "${icu_libraries[@]}"; do
    ldd_output="$name => not found"; expect_failure '' "$name 缺失停止"
    ldd_output="$name => /usr/lib/pmg-test-missing/$name (0x1234)"
    expect_failure '' "$name 系统目录中的文件缺失停止"
    ldd_output="$name => $system_fixture/$name (0x1234)"
    if validate_runtime_bundle "$test_root/libqxcb.so" "$test_root/bundle" > "$test_root/error" 2>&1; then
        echo "FAIL: 发布校验接受包外 $name" >&2; exit 1
    fi
    [[ "$(cat "$test_root/error")" == *'发布包仍依赖开发机路径'* ]]
done
printf 'conflicting XCB runtime\n' > "$test_root/source libs/libxcb-cursor.so.0.1"
ldd_output="libxcb-cursor.so.0 => $system_fixture/libxcb-cursor.so.0 (0x1234)"
expect_failure '' '拒绝同名 XCB cursor 库内容冲突'
printf 'conflicting ICU runtime\n' > "$test_root/source libs/libicuuc.so.66.1"
ldd_output="libicuuc.so.66 => $system_fixture/libicuuc.so.66 (0x1234)"
expect_failure '' '拒绝同名 ICU 库内容冲突'
echo 'PASS: XCB/XKB 与 ICU 缺失、冲突和系统依赖泄漏均阻止发布'
ldd_output='libFixture.so.3 => not found'; expect_failure '' '缺失依赖停止'
ldd_output='libQXlsxQt6.so.1 => /usr/lib/pmg-test-missing/libQXlsxQt6.so.1 (0x1234)'; expect_failure '' '系统目录中的产品库仍需部署'
ldd_output='libQt6Core.so.6 => /usr/lib/libQt6Core.so.6 (0x1234)
libQt7Core.so.7 => /usr/lib/libQt7Core.so.7 (0x1234)'; expect_failure '' 'Qt6 依赖之后仍拒绝其他主版本运行库'
ldd_output='libQXlsxQt7.so.1 => /usr/lib/libQXlsxQt7.so.1 (0x1234)'; expect_failure '' 'QXlsx 必须匹配 Qt6'
if validate_runtime_bundle "$test_root/pointmatchguide" "$test_root/bundle" > "$test_root/error" 2>&1; then echo 'FAIL: 发布校验接受了不匹配的运行库' >&2; exit 1; fi
echo 'PASS: 发布校验同样拒绝不匹配的运行库'
ldd_output='not a dynamic executable'; ldd_status=1; expect_failure '' 'ldd 失败停止'; ldd_status=0
ldd_output=''; expect_failure '' '空依赖报告停止'
ldd_output='statically linked'; expect_failure '' '非动态文件停止'
readelf() { printf '  Type: DYN (Shared object file)\n'; }
linux_dependency_report "$test_root/libicudata.so.73" "$test_root/bundle" '' >/dev/null
validate_runtime_bundle "$test_root/libicudata.so.73" "$test_root/bundle"
echo 'PASS: 合法 ICU 数据共享库无 DT_NEEDED 仍可发布'
readelf() { printf '  Type: EXEC (Executable file)\n'; }
if validate_runtime_bundle "$test_root/libinvalid.so" "$test_root/bundle" > "$test_root/error" 2>&1; then echo 'FAIL: 非共享 ELF 不可伪装 ICU 数据库' >&2; exit 1; fi
echo 'PASS: 无依赖报告仍拒绝非法 ELF 对象'
unset -f readelf
ldd_output="libFixture.so.3 => $test_root/missing.so (0x1234)"; expect_failure '' '不存在的库停止'
printf 'other kit\n' > "$test_root/other qt/libQt6Core.so.6"
ldd_output="libQt6Core.so.6 => $test_root/other qt/libQt6Core.so.6 (0x1234)"; expect_failure "$test_root/qt/lib" '拒绝其它 Qt SDK 的运行库'
printf 'conflict\n' > "$test_root/source libs/libQt6QuickDialogs2.so.6"
ldd_output="libQt6QuickDialogs2.so.6 => $test_root/source libs/libQt6QuickDialogs2.so.6 (0x1234)"; expect_failure '' '拒绝同名库内容冲突'
ldd_output="libFixture.so.3 => $test_root/bundle/libFixture.so.3 (0x1234)"
validate_runtime_bundle "$test_root/pointmatchguide" "$test_root/bundle"
echo 'PASS: 发布校验只接受包内产品库'
ldd_output="libFixture.so.3 => $test_root/source libs/libFixture.so.3 (0x1234)"
if validate_runtime_bundle "$test_root/pointmatchguide" "$test_root/bundle" > "$test_root/error" 2>&1; then echo 'FAIL: 开发机 RPATH 掩盖未部署库' >&2; exit 1; fi
echo 'PASS: 拒绝开发机 RPATH 掩盖缺失库'
printf 'new runtime\n' > "$test_root/source libs/libNew.so.1"
ldd_output="libNew.so.1 => $test_root/source libs/libNew.so.1 (0x1234)"
cp() { return 1; }
expect_failure '' '复制失败停止'
