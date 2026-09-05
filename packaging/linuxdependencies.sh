#!/usr/bin/env bash

# ZXing 不属于 Qt 安装目录；按 ldd 给出的加载名称复制实体文件，保留 SONAME，
# 避免只带入 libzxing.so.2.3.0 或指向构建目录的符号链接。
collect_zxing_runtime() {
    local executable="$1"
    local destination="$2"
    local qt_dir="$3"
    local executable_dir="$(dirname "$executable")"
    local dependencies=""
    local name="" arrow="" resolved=""

    if ! dependencies="$(LC_ALL=C LD_LIBRARY_PATH="$executable_dir:$executable_dir/../lib:${qt_dir:+$qt_dir/lib:}${LD_LIBRARY_PATH:-}" \
        ldd "$executable" 2>&1)"; then
        echo "错误：无法检查主程序动态依赖：$dependencies" >&2
        return 1
    fi
    if [[ "$dependencies" == *"not found"* ]]; then
        echo "错误：打包机缺少主程序动态依赖，请补齐后重新打包：" >&2
        echo "$dependencies" >&2
        return 1
    fi

    while read -r name arrow resolved; do
        [ "$arrow" = "=>" ] || continue
        case "$name" in
            libzxing.so*|libZXing.so*)
                resolved="${resolved% (*}"
                if [ ! -f "$resolved" ] || ! cp -Lf -- "$resolved" "$destination/$name"; then
                    echo "错误：无法收集 ZXing 运行库：$name => $resolved" >&2
                    return 1
                fi
                ;;
        esac
    done <<< "$dependencies"
}
