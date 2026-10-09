#!/usr/bin/env bash
set -euo pipefail
# Verify release orchestration with isolated tools; no real build or remote upload is performed.
TEST_SOURCE_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
TEST_ROOT="$(mktemp -d)"
trap 'rm -rf -- "$TEST_ROOT"' EXIT
FIXTURE_REPO="$TEST_ROOT/repo with spaces"
FIXTURE_QT="$TEST_ROOT/Qt 6 kit"
TOOLS="$TEST_ROOT/tools"
mkdir -p "$FIXTURE_REPO/src" "$FIXTURE_REPO/packaging" "$FIXTURE_QT" "$TOOLS"
cp "$TEST_SOURCE_ROOT/packaging/cibuild.sh" "$TEST_SOURCE_ROOT/packaging/cipublish.sh" "$FIXTURE_REPO/packaging/"
cat > "$FIXTURE_REPO/src/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.22)
project(PointMatchGuide
    VERSION 9.8.7
    LANGUAGES CXX
)
CMAKE

cat > "$TOOLS/citool" <<'TOOL'
#!/usr/bin/env python3
import json
import os
import pathlib
import re
import sys

tool = pathlib.Path(sys.argv[0]).name
args = sys.argv[1:]
with open(os.environ['MOCK_TOOL_LOG'], 'a') as output:
    output.write(json.dumps({'tool': tool, 'args': args}) + '\n')
if tool == 'git':
    if 'init' in args:
        root = pathlib.Path(args[-1])
        for component in ['core', 'foundation']:
            (root / component).mkdir(parents=True, exist_ok=True)
elif tool == 'cmake':
    if '--build' in args:
        if os.environ.get('MOCK_CMAKE_FAIL') == 'build':
            sys.exit(7)
    else:
        if os.environ.get('MOCK_CMAKE_FAIL') == 'configure':
            sys.exit(7)
        source = pathlib.Path(args[args.index('-S') + 1])
        build = pathlib.Path(args[args.index('-B') + 1])
        build.mkdir(parents=True, exist_ok=True)
        version = re.search(r'\bVERSION\s+(\d+\.\d+\.\d+)', (source / 'CMakeLists.txt').read_text()).group(1)
        cache = [f'CMAKE_HOME_DIRECTORY:INTERNAL={source}',
                 'CMAKE_BUILD_TYPE:STRING=Release',
                 f'CMAKE_PROJECT_VERSION:STATIC={version}',
                 f'Qt6_DIR:PATH={os.environ["QT_ROOT"]}/lib/cmake/Qt6']
        (build / 'CMakeCache.txt').write_text('\n'.join(cache) + '\n')
elif tool == 'curl':
    if os.environ.get('MOCK_CURL_FAIL') == '1':
        # curl reports an HTTP error through its exit status only when fail mode is enabled.
        if any(arg in ['--fail', '--fail-with-body', '-f'] for arg in args):
            sys.exit(22)
        sys.exit(0)
    if '--write-out' in args or '-w' in args:
        print('201', end='')
else:
    sys.exit(9)
TOOL
chmod +x "$TOOLS/citool"
for tool in git cmake curl; do ln -s citool "$TOOLS/$tool"; done

cat > "$FIXTURE_REPO/packaging/package_linux.sh" <<'PACKAGE'
#!/usr/bin/env bash
set -euo pipefail
python3 - "$@" <<'PYTHON'
import json
import os
import pathlib
import re
import sys

args = sys.argv[1:]
with open(os.environ['MOCK_TOOL_LOG'], 'a') as output:
    output.write(json.dumps({'tool': 'package', 'args': args}) + '\n')
if os.environ.get('MOCK_PACKAGE_FAIL') == '1':
    sys.exit(8)
out = pathlib.Path(next(arg.split('=', 1)[1] for arg in args if arg.startswith('--out=')))
out.mkdir(parents=True, exist_ok=True)
source = pathlib.Path(os.environ['FIXTURE_REPO']) / 'src/CMakeLists.txt'
version = re.search(r'\bVERSION\s+(\d+\.\d+\.\d+)', source.read_text()).group(1)
(out / f'PointMatchGuide_{version}.run').write_text('fixture release package\n')
PYTHON
PACKAGE

export PATH="$TOOLS:$PATH" QT_ROOT="$FIXTURE_QT" FIXTURE_REPO
export MOCK_TOOL_LOG="$TEST_ROOT/tools.jsonl"
unset GITLAB_DEPENDENCY_USER GITLAB_DEPENDENCY_PASSWORD POWERCOMM_FRAMEWORK_URL
export CI_SERVER_URL='https://gitlab.invalid' CI_JOB_TOKEN='fixture-job-token' CI_COMMIT_TAG=''
export POWERCOMM_FRAMEWORK_REF='release/framework-fixture' BUILD_JOBS=3
export NEXTCLOUD_USER='fixture-user' NEXTCLOUD_PASSWORD='fixture-password'
export NEXTCLOUD_DAV_URL='https://nextcloud.invalid/remote.php/dav/files/fixture-user/releases/'
BUILD_SCRIPT="$FIXTURE_REPO/packaging/cibuild.sh"
PUBLISH_SCRIPT="$FIXTURE_REPO/packaging/cipublish.sh"
PACKAGE_DIR="$FIXTURE_REPO/package"
PRODUCT="$PACKAGE_DIR/PointMatchGuide_9.8.7.run"

reset_calls() { : > "$MOCK_TOOL_LOG"; }
run_build() { bash "$BUILD_SCRIPT" > "$TEST_ROOT/build.log" 2>&1; }
run_publish() { bash "$PUBLISH_SCRIPT" "$@" > "$TEST_ROOT/publish.log" 2>&1; }
expect_build_failure() {
    local label="$1"
    if run_build; then echo "FAIL: $label" >&2; exit 1; fi
    echo "PASS: $label"
}
expect_publish_failure() {
    local label="$1"; shift
    if run_publish "$@"; then echo "FAIL: $label" >&2; exit 1; fi
    echo "PASS: $label"
}
assert_no_calls() {
    test ! -s "$MOCK_TOOL_LOG" || { echo 'FAIL: invalid input invoked external tools' >&2; exit 1; }
}
write_valid_packages() {
    rm -rf -- "$PACKAGE_DIR"
    mkdir -p "$PACKAGE_DIR"
    printf 'fixture release package\n' > "$PRODUCT"
    (cd "$PACKAGE_DIR" && sha256sum "$(basename "$PRODUCT")" > "$(basename "$PRODUCT").sha256")
}

reset_calls
CI_COMMIT_TAG=v9.8.8 expect_build_failure '版本标签不匹配时在依赖克隆前失败'
assert_no_calls
CI_COMMIT_TAG=9.8.7 expect_build_failure '版本标签必须包含精确的 v 前缀'
assert_no_calls
GITLAB_DEPENDENCY_USER=fixture GITLAB_DEPENDENCY_PASSWORD= expect_build_failure '依赖凭证只配置一项时在克隆前失败'
assert_no_calls
BUILD_JOBS=0 expect_build_failure '并行数不是正整数时在克隆前失败'
assert_no_calls

reset_calls
if ! CI_COMMIT_TAG=v9.8.7 run_build; then
    echo 'FAIL: matching release tag did not build' >&2
    cat "$TEST_ROOT/build.log" >&2
    exit 1
fi
test -s "$PRODUCT"
test -s "$PRODUCT.sha256"
(cd "$PACKAGE_DIR" && sha256sum --check "$(basename "$PRODUCT").sha256" >/dev/null)
python3 - "$MOCK_TOOL_LOG" "$FIXTURE_REPO" "$FIXTURE_QT" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
root, qt = sys.argv[2:]
git_calls = [call['args'] for call in calls if call['tool'] == 'git']
assert any('init' in args and args[-1] == root + '/.build/ci-framework' for args in git_calls), 'isolated dependency checkout'
assert any('fetch' in args and args[-1] == 'release/framework-fixture' for args in git_calls), 'selected framework ref'
configure = [call['args'] for call in calls if call['tool'] == 'cmake' and '-S' in call['args']]
assert len(configure) == 1
args = configure[0]
assert args[args.index('-S') + 1] == root + '/src'
assert args[args.index('-B') + 1] == root + '/.build/ci-release'
for required in ['-DCMAKE_BUILD_TYPE=Release', '-DBUILD_TESTING=OFF',
                 '-DPMG_QML_POWERCOMM_SOURCE_DIR=' + root + '/.build/ci-framework/core',
                 '-DPMG_QML_FOUNDATION_SOURCE_DIR=' + root + '/.build/ci-framework/foundation']:
    assert required in args, required
assert any(arg == '-DCMAKE_PREFIX_PATH=' + qt or arg == '-DQt6_DIR=' + qt + '/lib/cmake/Qt6' for arg in args), 'selected Qt SDK'
builds = [call['args'] for call in calls if call['tool'] == 'cmake' and '--build' in call['args']]
assert len(builds) == 1
args = builds[0]
assert args[args.index('--build') + 1] == root + '/.build/ci-release'
assert args[args.index('--target') + 1] == 'pointmatchguide', 'explicit product target'
assert args[args.index('--parallel') + 1] == '3', 'selected build parallelism'
packages = [call['args'] for call in calls if call['tool'] == 'package']
assert len(packages) == 1
assert '--build-dir=' + root + '/.build/ci-release' in packages[0], 'package selected build'
assert '--qt=' + qt in packages[0], 'package selected Qt SDK'
assert '--out=' + root + '/package' in packages[0], 'CI artifacts output'
assert not any(call['tool'] == 'curl' for call in calls), 'build must not upload'
CHECK
echo 'PASS: 精确版本标签、Release 主程序目标、依赖及 Qt 路径、打包目录与摘要一致'

reset_calls
if ! CI_COMMIT_TAG= run_build; then echo 'FAIL: branch push did not build' >&2; exit 1; fi
echo 'PASS: 普通分支推送自动构建'
reset_calls
MOCK_CMAKE_FAIL=configure expect_build_failure 'CMake 配置失败不能报告构建成功'
reset_calls
MOCK_CMAKE_FAIL=build expect_build_failure '主程序编译失败不能报告构建成功'
reset_calls
MOCK_PACKAGE_FAIL=1 expect_build_failure '打包失败不能报告构建成功'

write_valid_packages
reset_calls
if ! run_publish "$PACKAGE_DIR"; then echo 'FAIL: valid package did not upload' >&2; exit 1; fi
python3 - "$MOCK_TOOL_LOG" "$PRODUCT" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
uploads = [call['args'] for call in calls if call['tool'] == 'curl' and '--upload-file' in call['args']]
assert len(uploads) == 2, 'run and SHA-256 must both upload'
assert {args[args.index('--upload-file') + 1] for args in uploads} == {sys.argv[2], sys.argv[2] + '.sha256'}
for args in uploads:
    assert any(arg.startswith('https://nextcloud.invalid/remote.php/dav/files/fixture-user/releases/PointMatchGuide_9.8.7.run') for arg in args), 'destination WebDAV path'
CHECK
echo 'PASS: 发布上传已验证的 .run 和 SHA-256 文件'
reset_calls
if ! run_publish; then echo 'FAIL: default package directory did not upload' >&2; exit 1; fi
echo 'PASS: 默认发布目录与构建产物目录一致'

write_valid_packages
reset_calls
: > "$PRODUCT"
expect_publish_failure '空发布包不能上传' "$PACKAGE_DIR"
assert_no_calls
write_valid_packages
reset_calls
rm "$PRODUCT.sha256"
expect_publish_failure '摘要文件缺失不能上传' "$PACKAGE_DIR"
assert_no_calls
write_valid_packages
reset_calls
printf 'tampered package\n' >> "$PRODUCT"
expect_publish_failure '摘要与产物不符不能上传' "$PACKAGE_DIR"
assert_no_calls
write_valid_packages
reset_calls
printf 'another release\n' > "$PACKAGE_DIR/PointMatchGuide_9.8.8.run"
expect_publish_failure '先校验全部发布包再开始上传' "$PACKAGE_DIR"
assert_no_calls
write_valid_packages
mv "$PRODUCT" "$PACKAGE_DIR/PointMatchGuide_9.8.8.run"
rm "$PRODUCT.sha256"
(cd "$PACKAGE_DIR" && sha256sum PointMatchGuide_9.8.8.run > PointMatchGuide_9.8.8.run.sha256)
for tag in v9.8.7 ''; do
    reset_calls
    CI_COMMIT_TAG="$tag" expect_publish_failure "源码版本与产物版本不一致时不能上传（标签：${tag:-无}）" "$PACKAGE_DIR"
    assert_no_calls
done
write_valid_packages
reset_calls
NEXTCLOUD_USER= expect_publish_failure '用户名缺失不能上传' "$PACKAGE_DIR"
assert_no_calls
NEXTCLOUD_PASSWORD= expect_publish_failure '凭证缺失不能上传' "$PACKAGE_DIR"
assert_no_calls
NEXTCLOUD_DAV_URL= expect_publish_failure 'WebDAV 地址缺失不能上传' "$PACKAGE_DIR"
assert_no_calls
CI_COMMIT_TAG=v9.8.8 expect_publish_failure '发布标签不匹配不能上传' "$PACKAGE_DIR"
assert_no_calls
reset_calls
MOCK_CURL_FAIL=1 expect_publish_failure '上传请求失败不能返回成功' "$PACKAGE_DIR"
python3 - "$MOCK_TOOL_LOG" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
assert any(call['tool'] == 'curl' for call in calls), 'upload failure fixture must invoke curl'
CHECK
echo 'PASS: CI 构建与发布契约回归完成（无实际编译或上传）'
