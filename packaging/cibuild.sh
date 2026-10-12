#!/usr/bin/env bash
# Build and package the Qt 6 release in directories owned by the CI workflow.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
fail() { echo "错误：$*" >&2; exit 1; }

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

if [ -n "${GITLAB_DEPENDENCY_USER:-}" ] || [ -n "${GITLAB_DEPENDENCY_PASSWORD:-}" ]; then
    [ -n "${GITLAB_DEPENDENCY_USER:-}" ] && [ -n "${GITLAB_DEPENDENCY_PASSWORD:-}" ] ||
        fail "GITLAB_DEPENDENCY_USER 与 GITLAB_DEPENDENCY_PASSWORD 必须同时设置。"
    export PMG_CI_DEPENDENCY_USER="$GITLAB_DEPENDENCY_USER"
    export PMG_CI_DEPENDENCY_PASSWORD="$GITLAB_DEPENDENCY_PASSWORD"
else
    [ -n "${CI_JOB_TOKEN:-}" ] || fail "请设置依赖仓库凭据或启用 CI_JOB_TOKEN 访问。"
    export PMG_CI_DEPENDENCY_USER=gitlab-ci-token
    export PMG_CI_DEPENDENCY_PASSWORD="$CI_JOB_TOKEN"
fi

QT_VERSION="${QT_VERSION:-6.10.3}"
QT_ROOT="${QT_ROOT:-/opt/Qt/$QT_VERSION/gcc_64}"
[ -d "$QT_ROOT" ] || fail "Qt SDK 目录不存在，请配置 QT_ROOT 或安装所需 Qt SDK。"
QT_ROOT="$(cd "$QT_ROOT" && pwd)"
if [ -z "${CI_COMMIT_TAG:-}" ] && [ -n "${CI_COMMIT_BRANCH:-}" ] &&
    [ "${CI_COMMIT_BRANCH}" = "${CI_DEFAULT_BRANCH:-}" ]; then
    FRAMEWORK_REF="${POWERCOMM_FRAMEWORK_MAIN_REF:-}"
    [ -n "$FRAMEWORK_REF" ] || fail "请设置 POWERCOMM_FRAMEWORK_MAIN_REF。"
else
    FRAMEWORK_REF="${POWERCOMM_FRAMEWORK_REF:-}"
    [ -n "$FRAMEWORK_REF" ] || fail "请设置 POWERCOMM_FRAMEWORK_REF。"
fi
[[ "$FRAMEWORK_REF" != -* && "$FRAMEWORK_REF" != *[[:space:]]* ]] ||
    fail "PowerCommFramework 引用不是有效的 Git 引用。"
if [ -n "${POWERCOMM_FRAMEWORK_URL:-}" ]; then
    FRAMEWORK_URL="$POWERCOMM_FRAMEWORK_URL"
else
    [ -n "${CI_SERVER_URL:-}" ] || fail "请设置 CI_SERVER_URL 或 POWERCOMM_FRAMEWORK_URL。"
    FRAMEWORK_URL="${CI_SERVER_URL%/}/jwang3/powercommframework.git"
fi
[[ "$FRAMEWORK_URL" != *://*@* ]] || fail "依赖仓库 URL 不得包含凭据，请使用凭据变量。"
BUILD_JOBS="${BUILD_JOBS:-auto}"
if [ "$BUILD_JOBS" = auto ]; then
    BUILD_JOBS="$(nproc)"
fi
[[ "$BUILD_JOBS" =~ ^[1-9][0-9]*$ ]] || fail "BUILD_JOBS 必须是正整数或 auto。"
export CC="${CC:-gcc-10}" CXX="${CXX:-g++-10}"
command -v "$CC" >/dev/null || fail "构建环境缺少 C 编译器：$CC。"
command -v "$CXX" >/dev/null || fail "构建环境缺少 C++ 编译器：$CXX。"
[ -x "$QT_ROOT/bin/qmake" ] || fail "Qt SDK 缺少 qmake。"
[ "$("$QT_ROOT/bin/qmake" -query QT_VERSION)" = "$QT_VERSION" ] || fail "Qt SDK 版本与 QT_VERSION 不一致。"
[ -s "$QT_ROOT/plugins/platforminputcontexts/libfcitx5platforminputcontextplugin.so" ] ||
    fail "构建镜像缺少匹配 Qt $QT_VERSION 的 Fcitx 输入法插件；请通过 packaging/ciimage.dockerfile 重建镜像，避免发布包无法中文输入。"
export PATH="$QT_ROOT/bin:$PATH"
export LD_LIBRARY_PATH="$QT_ROOT/lib"
cmake_launcher_options=()
if command -v ccache >/dev/null 2>&1; then
    export CCACHE_BASEDIR="$ROOT"
    export CCACHE_DIR="${CCACHE_DIR:-$ROOT/.cache/ccache}"
    mkdir -p -- "$CCACHE_DIR"
    cmake_launcher_options=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
    ccache --zero-stats
else
    echo "警告：构建镜像缺少 ccache；请按 README 重建镜像以启用跨流水线编译缓存。" >&2
fi
echo "编译并行数：$BUILD_JOBS"

FRAMEWORK_DIR="$ROOT/.build/ci-framework"
BUILD_DIR="$ROOT/.build/ci-release"
INSTALL_DIR="$ROOT/.build/ci-install"
PACKAGE_DIR="$ROOT/package"
mkdir -p "$ROOT/.build"
ASKPASS="$(mktemp "$ROOT/.build/ci-askpass.XXXXXX")"
trap 'rm -f -- "$ASKPASS"' EXIT
cat > "$ASKPASS" <<'SH'
#!/usr/bin/env bash
set -euo pipefail
case "${1:-}" in
    *Username*|*username*) printf '%s\n' "$PMG_CI_DEPENDENCY_USER" ;;
    *Password*|*password*) printf '%s\n' "$PMG_CI_DEPENDENCY_PASSWORD" ;;
    *) exit 1 ;;
esac
SH
chmod 700 "$ASKPASS"
export GIT_ASKPASS="$ASKPASS"
export GIT_TERMINAL_PROMPT=0

rm -rf -- "$FRAMEWORK_DIR" "$BUILD_DIR" "$INSTALL_DIR" "$PACKAGE_DIR"
git init "$FRAMEWORK_DIR"
git -C "$FRAMEWORK_DIR" remote add origin "$FRAMEWORK_URL"
git -C "$FRAMEWORK_DIR" sparse-checkout init --cone
git -C "$FRAMEWORK_DIR" sparse-checkout set core foundation
git -C "$FRAMEWORK_DIR" config remote.origin.promisor true
git -C "$FRAMEWORK_DIR" config remote.origin.partialclonefilter blob:none
git -C "$FRAMEWORK_DIR" -c credential.helper= fetch --depth=1 --filter=blob:none origin "$FRAMEWORK_REF"
git -C "$FRAMEWORK_DIR" -c credential.helper= checkout --detach FETCH_HEAD
FRAMEWORK_COMMIT="$(git -C "$FRAMEWORK_DIR" rev-parse HEAD)"
[[ "$FRAMEWORK_COMMIT" =~ ^[0-9a-f]{40,64}$ ]] || fail "无法确认 PowerCommFramework 的检出提交。"
echo "PowerCommFramework：$FRAMEWORK_REF -> $FRAMEWORK_COMMIT"

cmake -S "$ROOT/src" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=OFF \
    -DDEP_ROOT="$INSTALL_DIR" \
    -DPMG_QML_POWERCOMM_SOURCE_DIR="$FRAMEWORK_DIR/core" \
    -DPMG_QML_FOUNDATION_SOURCE_DIR="$FRAMEWORK_DIR/foundation" \
    -DCMAKE_PREFIX_PATH="$QT_ROOT" \
    "${cmake_launcher_options[@]}"
cmake --build "$BUILD_DIR" --config Release --target pointmatchguide --parallel "$BUILD_JOBS"
if [ "${#cmake_launcher_options[@]}" -gt 0 ]; then
    ccache --show-stats
fi
bash "$ROOT/packaging/package_linux.sh" \
    --build-dir="$BUILD_DIR" --qt="$QT_ROOT" --out="$PACKAGE_DIR"

PACKAGE_NAME="PointMatchGuide_$VERSION.run"
[ -f "$PACKAGE_DIR/$PACKAGE_NAME" ] && [ ! -L "$PACKAGE_DIR/$PACKAGE_NAME" ] &&
    [ -s "$PACKAGE_DIR/$PACKAGE_NAME" ] || fail "未生成所需版本的非空发布包：$PACKAGE_NAME。"
bash "$ROOT/packaging/linuxsmoketest.sh" "$PACKAGE_DIR/$PACKAGE_NAME"
echo "已生成 $PACKAGE_NAME。"
