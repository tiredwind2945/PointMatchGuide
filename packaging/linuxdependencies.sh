#!/usr/bin/env bash

# ldd 包含传递依赖；收集工程/自定义安装目录中的库，以及可能由发行版提供的
# Qt、ZXing 和 QXlsx。按加载名称复制实体文件，避免链接指向开发机目录。
collect_application_runtime() {
    local executable="$1"
    local destination="$2"
    local qt_lib_dir="$3"
    local executable_dir="$(dirname "$executable")"
    local dependencies=""
    local name="" arrow="" resolved=""

    if ! dependencies="$(LC_ALL=C LD_LIBRARY_PATH="$executable_dir:$executable_dir/../lib:${qt_lib_dir:+$qt_lib_dir:}${LD_LIBRARY_PATH:-}" \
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
        resolved="${resolved% (*}"
        case "$name" in
            libQt5*.so*|libzxing.so*|libZXing.so*|libQXlsx*.so*) ;;
            *)
                # 不随包覆盖目标机的 glibc、动态加载器和图形驱动等系统库。
                case "$resolved" in
                    /lib/*|/lib64/*|/usr/lib/*|/usr/lib64/*) continue ;;
                esac
                ;;
        esac
        if [ ! -f "$resolved" ] || ! cp -Lf -- "$resolved" "$destination/$name"; then
            echo "错误：无法收集主程序运行库：$name => $resolved" >&2
            return 1
        fi
    done <<< "$dependencies"
}
