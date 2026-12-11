#!/usr/bin/env bash

# Dynamic plugins and QML modules need the executable's dependency closure.
linux_dependency_free_shared_object() {
    local file="$1" header=""
    case "${file##*/}" in *.so|*.so.*) ;; *) return 1 ;; esac
    header="$(LC_ALL=C readelf -h -- "$file" 2>/dev/null)" || return 1
    # ICU data libraries legitimately have no DT_NEEDED entries. A static executable
    # or uninspectable file must not be accepted merely because ldd said "statically linked".
    [[ "$header" =~ Type:[[:space:]]+DYN[[:space:]]+\(Shared[[:space:]]object[[:space:]]file\) ]]
}

linux_validate_qt_dependencies() {
    local report="$1" file="$2" name=""
    while read -r name _; do
        if [[ "$name" =~ ^lib(Qt|QXlsxQt|Fcitx([0-9]+)?Qt)([0-9]+) ]] &&
            [ "${BASH_REMATCH[3]}" != 6 ]; then
            echo "错误：运行库版本不符合 Qt 6 部署要求：$name ($file)" >&2
            return 1
        fi
    done <<< "$report"
}

linux_dependency_report() {
    local file="$1" destination="$2" qt_lib_dir="$3" report=""
    if ! report="$(LC_ALL=C LD_LIBRARY_PATH="$destination:$(dirname "$file"):$(dirname "$file")/../lib${qt_lib_dir:+:$qt_lib_dir}" ldd "$file" 2>&1)"; then
        echo "错误：无法检查动态依赖 $file：$report" >&2
        return 1
    fi
    if [[ -z "$report" || "$report" == *"not found"* || "$report" == *"not a dynamic executable"* ]] ||
        { [[ "$report" == *"statically linked"* ]] && ! linux_dependency_free_shared_object "$file"; }; then
        echo "错误：动态文件或依赖不可用 $file：$report" >&2
        return 1
    fi
    linux_validate_qt_dependencies "$report" "$file" || return 1
    printf '%s\n' "$report"
}

linux_bundled_dependency() {
    case "$1" in
        libQt6*.so*|libQXlsx*.so*|libFcitx*.so*|libfcitx*.so*|libibus-*.so*|libstdc++.so.*|libgcc_s.so.*|libxcb*.so*|libxkbcommon*.so*|libpcre2-16.so.*|libicu*.so*) return 0 ;;
    esac
    case "$2" in
        /lib/*|/lib64/*|/usr/lib/*|/usr/lib64/*) return 1 ;;
        *) return 0 ;;
    esac
}

collect_runtime_dependencies() {
    local file="$1" destination="$2" qt_lib_dir="$3" report=""
    local name="" arrow="" resolved="" canonical="" qt_root="" destination_root=""
    report="$(linux_dependency_report "$file" "$destination" "$qt_lib_dir")" || return 1
    destination_root="$(realpath -e -- "$destination")" || return 1
    if [ -n "$qt_lib_dir" ]; then qt_root="$(realpath -e -- "$qt_lib_dir")" || return 1; fi
    while read -r name arrow resolved; do
        [ "$arrow" = "=>" ] || continue
        resolved="${resolved% (*}"
        linux_bundled_dependency "$name" "$resolved" || continue
        if [ ! -f "$resolved" ]; then
            echo "错误：运行库不存在：$name => $resolved" >&2; return 1
        fi
        canonical="$(realpath -e -- "$resolved")" || return 1
        if [[ "$name" == libQt6*.so* && -n "$qt_root" && "$canonical" != "$qt_root/"* && "$canonical" != "$destination_root/"* ]]; then
            echo "错误：Qt 运行库不属于选择的安装：$name => $canonical" >&2; return 1
        fi
        if [ -e "$destination/$name" ]; then
            if ! cmp -s -- "$resolved" "$destination/$name"; then
                echo "错误：同名运行库内容冲突：$name" >&2; return 1
            fi
        elif ! cp -Lf -- "$resolved" "$destination/$name"; then
            echo "错误：无法收集运行库：$name => $resolved" >&2; return 1
        fi
    done <<< "$report"
}

collect_application_runtime() { collect_runtime_dependencies "$@"; }

validate_runtime_bundle() {
    local file="$1" destination="$2" report="" name="" arrow="" resolved="" canonical="" bundle=""
    # No developer library/Qt path can hide missing deployment files.
    if ! report="$(LC_ALL=C LD_LIBRARY_PATH="$destination" ldd "$file" 2>&1)"; then
        echo "错误：发布依赖校验失败 $file：$report" >&2; return 1
    fi
    if [[ -z "$report" || "$report" == *"not found"* || "$report" == *"not a dynamic executable"* ]] ||
        { [[ "$report" == *"statically linked"* ]] && ! linux_dependency_free_shared_object "$file"; }; then
        echo "错误：发布包存在缺失或无效依赖 $file：$report" >&2; return 1
    fi
    linux_validate_qt_dependencies "$report" "$file" || return 1
    bundle="$(realpath -e -- "$destination")" || return 1
    while read -r name arrow resolved; do
        [ "$arrow" = "=>" ] || continue
        resolved="${resolved% (*}"
        linux_bundled_dependency "$name" "$resolved" || continue
        canonical="$(realpath -e -- "$resolved")" || return 1
        if [[ "$canonical" != "$bundle/"* ]]; then
            echo "错误：发布包仍依赖开发机路径：$name => $resolved" >&2; return 1
        fi
    done <<< "$report"
}
