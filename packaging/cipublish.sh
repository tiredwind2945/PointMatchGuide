#!/usr/bin/env bash
# Validate every release artifact before publishing to the existing DAV directory.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
fail() { echo "错误：$*" >&2; exit 1; }
[ "$#" -le 1 ] || fail "用法：cipublish.sh [发布包目录]。"

VERSION="$(python3 - "$ROOT/src/CMakeLists.txt" <<'PY'
import pathlib
import re
import sys

source = re.sub(r"#[^\n]*", "", pathlib.Path(sys.argv[1]).read_text(encoding="utf-8"))
projects = re.findall(r"\bproject\s*\(\s*PointMatchGuide\b([^)]*)\)", source, re.I | re.S)
versions = re.findall(r"\bVERSION\s+(\S+)", projects[0], re.I) if len(projects) == 1 else []
if len(versions) != 1 or not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", versions[0]):
    raise SystemExit("错误：src/CMakeLists.txt 必须声明唯一的三段产品版本。")
print(versions[0])
PY
)"
if [ -n "${CI_COMMIT_TAG:-}" ] && [ "$CI_COMMIT_TAG" != "v$VERSION" ]; then
    fail "发布标签必须与产品版本一致：v$VERSION。"
fi

[ -n "${NEXTCLOUD_USER:-}" ] || fail "请设置 NEXTCLOUD_USER。"
[ -n "${NEXTCLOUD_PASSWORD:-}" ] || fail "请设置 NEXTCLOUD_PASSWORD。"
[ -n "${NEXTCLOUD_DAV_URL:-}" ] || fail "请设置 NEXTCLOUD_DAV_URL。"
[[ "$NEXTCLOUD_DAV_URL" != *://*@* ]] || fail "Nextcloud URL 不得包含凭据，请使用凭据变量。"
PACKAGE_DIR="${1:-$ROOT/package}"
[ -d "$PACKAGE_DIR" ] || fail "发布包目录不存在。"
PACKAGE_DIR="$(cd "$PACKAGE_DIR" && pwd)"
DAV_URL="${NEXTCLOUD_DAV_URL%/}"
shopt -s nullglob
artifacts=("$PACKAGE_DIR"/*.run)
[ "${#artifacts[@]}" -gt 0 ] || fail "发布包目录中没有 .run 文件。"

# Validate the entire set before uploading any package.
for artifact in "${artifacts[@]}"; do
    name="$(basename "$artifact")"
    [ "$name" = "PointMatchGuide_$VERSION.run" ] || fail "发布包名称与产品版本不一致：$name。"
    [ -f "$artifact" ] && [ ! -L "$artifact" ] && [ -s "$artifact" ] ||
        fail "发布包不是非空普通文件：$name。"
done

for artifact in "${artifacts[@]}"; do
    name="$(basename "$artifact")"
    encoded_name="$(python3 - "$name" <<'PY'
import sys
import urllib.parse

print(urllib.parse.quote(sys.argv[1], safe=""))
PY
)"
    echo "上传 $name 到 Nextcloud"
    upload_status="$(curl --fail --silent --show-error --retry 3 \
        --user "$NEXTCLOUD_USER:$NEXTCLOUD_PASSWORD" \
        --upload-file "$artifact" --output /dev/null --write-out '%{http_code}' \
        "$DAV_URL/$encoded_name")"
    case "$upload_status" in
        200|201|204) ;;
        *) fail "发布包上传失败（HTTP $upload_status）。" ;;
    esac

    # Remove only the obsolete attachment previously published for this package.
    delete_status="$(curl --silent --show-error --retry 3 \
        --user "$NEXTCLOUD_USER:$NEXTCLOUD_PASSWORD" \
        --request DELETE --output /dev/null --write-out '%{http_code}' \
        "$DAV_URL/$encoded_name.sha256")"
    case "$delete_status" in
        200|204|404) echo "旧校验附件已清理（HTTP $delete_status）。" ;;
        *) fail "旧校验附件清理失败（HTTP $delete_status）。" ;;
    esac
done
