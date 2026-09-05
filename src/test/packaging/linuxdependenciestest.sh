#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/../../../packaging/linuxdependencies.sh"

test_root="$(mktemp -d)"
trap 'rm -rf "$test_root"' EXIT
mkdir -p "$test_root/source libs" "$test_root/bundle"
printf 'ZXing runtime\n' > "$test_root/source libs/libzxing.so.2.3.0"
ln -s libzxing.so.2.3.0 "$test_root/source libs/libzxing.so.3"

# 模拟动态加载器输出，只测试打包行为，不构建或运行主程序。
ldd() { printf '%s\n' "$ldd_output"; return "${ldd_status:-0}"; }
ldd_output="libzxing.so.3 => $test_root/source libs/libzxing.so.3 (0x1234)"
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ""
cmp "$test_root/source libs/libzxing.so.2.3.0" "$test_root/bundle/libzxing.so.3"
test ! -L "$test_root/bundle/libzxing.so.3"
echo 'PASS: SONAME、实体复制和含空格路径'

ldd_output="libZXing.so.3 => $test_root/source libs/libzxing.so.3 (0x1234)"
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ""
cmp "$test_root/source libs/libzxing.so.2.3.0" "$test_root/bundle/libZXing.so.3"
echo 'PASS: ZXing 大写库名'

printf 'QXlsx runtime\n' > "$test_root/source libs/libQXlsxQt5.so.1.5.1"
ln -s libQXlsxQt5.so.1.5.1 "$test_root/source libs/libQXlsxQt5.so.1"
printf 'private runtime\n' > "$test_root/source libs/libPrivate.so.1"
printf 'transitive runtime\n' > "$test_root/source libs/libTransitive.so.1"
ldd_output="libQXlsxQt5.so.1 => $test_root/source libs/libQXlsxQt5.so.1 (0x1234)
libPrivate.so.1 => $test_root/source libs/libPrivate.so.1 (0x1234)
libTransitive.so.1 => $test_root/source libs/libTransitive.so.1 (0x1234)"
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ""
cmp "$test_root/source libs/libQXlsxQt5.so.1.5.1" "$test_root/bundle/libQXlsxQt5.so.1"
test ! -L "$test_root/bundle/libQXlsxQt5.so.1"
cmp "$test_root/source libs/libPrivate.so.1" "$test_root/bundle/libPrivate.so.1"
cmp "$test_root/source libs/libTransitive.so.1" "$test_root/bundle/libTransitive.so.1"
echo 'PASS: QXlsx、其它工程私有库及传递依赖'

ldd_output='libc.so.6 => /lib/libc.so.6 (0x1234)'
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ""
test ! -f "$test_root/bundle/libc.so.6"
echo 'PASS: 无动态 ZXing 依赖，不复制系统库'

ldd_output='linux-vdso.so.1 (0x1234)
/lib64/ld-linux-x86-64.so.2 (0x1234)
libGL.so.1 => /usr/lib/libGL.so.1 (0x1234)'
collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" ""
test ! -f "$test_root/bundle/libGL.so.1"
echo 'PASS: 不复制动态加载器、虚拟库和系统图形库'

expect_failure() {
    if collect_application_runtime "$test_root/pointmatchguide" "$test_root/bundle" "" > "$test_root/error" 2>&1; then
        echo "FAIL: $1" >&2
        exit 1
    fi
    echo "PASS: $1"
}
ldd_output='libzxing.so.3 => not found'
expect_failure '缺失依赖时停止'
ldd_output='libQXlsxQt5.so.1 => not found'
expect_failure '缺失 QXlsx 时停止'
# 即使来自系统安装目录，产品依赖仍必须尝试收集，不可按系统路径跳过。
# 这些路径在测试环境不存在，预期收集失败。
ldd_output='libQXlsxQt5.so.1 => /usr/lib/pmg-test-missing/libQXlsxQt5.so.1 (0x1234)'
expect_failure '系统目录中的 QXlsx 仍需收集'
ldd_output='libQt5Core.so.5 => /usr/lib/pmg-test-missing/libQt5Core.so.5 (0x1234)'
expect_failure '系统目录中的 Qt 仍需收集'
ldd_output='not a dynamic executable'
ldd_status=1
expect_failure 'ldd 失败时停止'
ldd_status=0
ldd_output="libzxing.so.3 => $test_root/missing.so (0x1234)"
expect_failure '解析到不存在的文件时停止'
ldd_output="libzxing.so.3 => $test_root/source libs/libzxing.so.3 (0x1234)"
cp() { return 1; }
expect_failure '复制失败时停止'
