#!/usr/bin/env bash
set -euo pipefail
# Verify release orchestration with isolated tools; no real build or remote upload is performed.
TEST_SOURCE_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
TEST_ROOT="$(mktemp -d)"
trap 'rm -rf -- "$TEST_ROOT"' EXIT
FIXTURE_REPO="$TEST_ROOT/repo with spaces"
FIXTURE_QT="$TEST_ROOT/Qt 6 kit"
TOOLS="$TEST_ROOT/tools"
mkdir -p "$FIXTURE_REPO/src" "$FIXTURE_REPO/packaging" "$FIXTURE_QT/bin" "$TOOLS"
cp "$TEST_SOURCE_ROOT/packaging/cibuild.sh" "$TEST_SOURCE_ROOT/packaging/cipublish.sh" \
    "$TEST_SOURCE_ROOT/packaging/cisetup.sh" "$FIXTURE_REPO/packaging/"
cat > "$FIXTURE_REPO/src/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.22)
project(PointMatchGuide
    VERSION 9.8.7
    LANGUAGES CXX
)
CMAKE
cat > "$FIXTURE_QT/bin/qmake" <<'QMAKE'
#!/usr/bin/env bash
set -euo pipefail
[ "$#" = 2 ] && [ "$1" = -query ] && [ "$2" = QT_VERSION ]
printf '%s\n' "${MOCK_QT_VERSION:-6.10.3}"
QMAKE
chmod +x "$FIXTURE_QT/bin/qmake"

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
    output.write(json.dumps({'tool': tool, 'args': args,
                             'cc': os.environ.get('CC'), 'cxx': os.environ.get('CXX'),
                             'ccache_base': os.environ.get('CCACHE_BASEDIR'),
                             'ccache_dir': os.environ.get('CCACHE_DIR'),
                             'path_first': os.environ['PATH'].split(os.pathsep)[0],
                             'ld_library_path': os.environ.get('LD_LIBRARY_PATH')}) + '\n')
if tool == 'git':
    if 'init' in args:
        root = pathlib.Path(args[-1])
        for component in ['core', 'foundation']:
            (root / component).mkdir(parents=True, exist_ok=True)
    elif 'rev-parse' in args:
        print('0123456789abcdef0123456789abcdef01234567')
    elif 'fetch' in args and os.environ.get('MOCK_GIT_FETCH_FAIL') == '1':
        sys.exit(7)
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
    if '--request' in args and args[args.index('--request') + 1] == 'DELETE':
        if os.environ.get('MOCK_DELETE_FAIL') == '1':
            sys.exit(7)
        if '--write-out' in args or '-w' in args:
            print(os.environ.get('MOCK_DELETE_STATUS', '204'), end='')
        sys.exit(0)
    if os.environ.get('MOCK_CURL_FAIL') == '1':
        # curl reports an HTTP error through its exit status only when fail mode is enabled.
        if any(arg in ['--fail', '--fail-with-body', '-f'] for arg in args):
            sys.exit(22)
        sys.exit(0)
    if '--write-out' in args or '-w' in args:
        print(os.environ.get('MOCK_UPLOAD_STATUS', '201'), end='')
elif tool == 'ccache':
    pass
else:
    sys.exit(9)
TOOL
chmod +x "$TOOLS/citool"
for tool in git cmake curl apt-get ccache; do ln -s citool "$TOOLS/$tool"; done
printf '#!/usr/bin/env bash\nprintf "7\\n"\n' > "$TOOLS/nproc"
chmod +x "$TOOLS/nproc"
for compiler in gcc-10 g++-10; do
    printf '#!/usr/bin/env bash\nexit 0\n' > "$TOOLS/$compiler"
    chmod +x "$TOOLS/$compiler"
done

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
cat > "$FIXTURE_REPO/packaging/linuxsmoketest.sh" <<'SMOKE'
#!/usr/bin/env bash
set -euo pipefail
python3 - "$@" <<'PYTHON'
import json
import os
import pathlib
import sys

with open(os.environ['MOCK_TOOL_LOG'], 'a') as output:
    output.write(json.dumps({'tool': 'smoke', 'args': sys.argv[1:]}) + '\n')
assert len(sys.argv) == 2 and pathlib.Path(sys.argv[1]).is_file()
if os.environ.get('MOCK_SMOKE_FAIL') == '1':
    sys.exit(9)
PYTHON
SMOKE

export PATH="$TOOLS:$PATH" QT_ROOT="$FIXTURE_QT" FIXTURE_REPO
export MOCK_TOOL_LOG="$TEST_ROOT/tools.jsonl"
unset GITLAB_DEPENDENCY_USER GITLAB_DEPENDENCY_PASSWORD POWERCOMM_FRAMEWORK_URL CC CXX
unset CCACHE_BASEDIR CCACHE_DIR
export QT_VERSION=6.10.3
# Each case selects its own branch/tag context instead of inheriting the Runner's.
export CI_SERVER_URL='https://gitlab.invalid' CI_JOB_TOKEN='fixture-job-token' CI_COMMIT_TAG='' CI_COMMIT_BRANCH=''
export POWERCOMM_FRAMEWORK_REF='release/framework-fixture' BUILD_JOBS=3
export CI_DEFAULT_BRANCH=main POWERCOMM_FRAMEWORK_MAIN_REF='refs/heads/codex/qt6-legacy'
export NEXTCLOUD_USER='fixture-user' NEXTCLOUD_PASSWORD='fixture-password'
export NEXTCLOUD_DAV_URL='https://nextcloud.invalid/remote.php/dav/files/fixture-user/releases/'
BUILD_SCRIPT="$FIXTURE_REPO/packaging/cibuild.sh"
PUBLISH_SCRIPT="$FIXTURE_REPO/packaging/cipublish.sh"
SETUP_SCRIPT="$FIXTURE_REPO/packaging/cisetup.sh"
PACKAGE_DIR="$FIXTURE_REPO/package"
PRODUCT="$PACKAGE_DIR/PointMatchGuide_9.8.7.run"

reset_calls() { : > "$MOCK_TOOL_LOG"; }
run_build() { bash "$BUILD_SCRIPT" > "$TEST_ROOT/build.log" 2>&1; }
run_publish() { bash "$PUBLISH_SCRIPT" "$@" > "$TEST_ROOT/publish.log" 2>&1; }
expect_setup_failure() {
    local label="$1"
    if bash "$SETUP_SCRIPT" > "$TEST_ROOT/setup.log" 2>&1; then
        echo "FAIL: $label" >&2; exit 1
    fi
    echo "PASS: $label"
}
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
}
assert_publish_calls() {
    python3 - "$MOCK_TOOL_LOG" "$PRODUCT" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
requests = [call['args'] for call in calls if call['tool'] == 'curl']
uploads = [args for args in requests if '--upload-file' in args]
deletes = [args for args in requests if '--request' in args and args[args.index('--request') + 1] == 'DELETE']
assert len(requests) == 2 and len(uploads) == 1 and len(deletes) == 1, 'one run upload and one exact legacy attachment cleanup'
assert uploads[0][uploads[0].index('--upload-file') + 1] == sys.argv[2], 'only product run uploads'
target = 'https://nextcloud.invalid/remote.php/dav/files/fixture-user/releases/PointMatchGuide_9.8.7.run'
assert uploads[0][-1] == target, 'destination WebDAV path'
assert deletes[0][-1] == target + '.sha256', 'cleanup must target only the matching legacy checksum'
assert requests.index(uploads[0]) < requests.index(deletes[0]), 'cleanup follows successful run upload'
CHECK
}
assert_failed_upload_calls() {
    python3 - "$MOCK_TOOL_LOG" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
requests = [call['args'] for call in calls if call['tool'] == 'curl']
assert len(requests) == 1 and '--upload-file' in requests[0], 'upload failure invokes only PUT and never cleanup DELETE'
CHECK
}

reset_calls
MOCK_QT_VERSION=6.10.2 expect_setup_failure '镜像准备发现 Qt 版本不匹配时不下载或安装'
assert_no_calls
for module in Core Quick Qml QuickControls2 QuickDialogs2 Svg Sql Concurrent GuiPrivate CorePrivate; do
    mkdir -p "$FIXTURE_QT/lib/cmake/Qt6$module"
    : > "$FIXTURE_QT/lib/cmake/Qt6$module/Qt6${module}Config.cmake"
done
expect_setup_failure '镜像缺少 Core5Compat 时失败，不混入预编译 SDK'
assert_no_calls
[[ "$(cat "$TEST_ROOT/setup.log")" == *"Core5Compat"* ]] || {
    echo 'FAIL: missing SDK module must explain which source-built component is required' >&2
    exit 1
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
CXX="$TOOLS/missing-cxx" expect_build_failure '编译器缺失时在克隆前失败'
assert_no_calls
MOCK_QT_VERSION=6.10.2 expect_build_failure 'Qt SDK 版本不匹配时在克隆前失败'
assert_no_calls
reset_calls
POWERCOMM_FRAMEWORK_REF= expect_build_failure '本地构建缺少固定依赖提交时在克隆前失败'
assert_no_calls
reset_calls
CI_COMMIT_TAG=v9.8.7 CI_COMMIT_BRANCH=main POWERCOMM_FRAMEWORK_REF= expect_build_failure '标签缺少固定依赖提交时在克隆前失败'
assert_no_calls
reset_calls
CI_COMMIT_BRANCH=main POWERCOMM_FRAMEWORK_MAIN_REF= expect_build_failure 'main 缺少依赖分支时在克隆前失败'
assert_no_calls

reset_calls
mkdir -p "$FIXTURE_REPO/.cache/ccache"
printf 'cached object\n' > "$FIXTURE_REPO/.cache/ccache/keep"
if ! CI_COMMIT_TAG=v9.8.7 CI_COMMIT_BRANCH=main run_build; then
    echo 'FAIL: matching release tag did not build' >&2
    cat "$TEST_ROOT/build.log" >&2
    exit 1
fi
test -s "$PRODUCT"
test -s "$FIXTURE_REPO/.cache/ccache/keep" || {
    echo 'FAIL: the build deleted the restored compiler cache' >&2; exit 1
}
python3 - "$PACKAGE_DIR" "$(basename "$PRODUCT")" <<'CHECK'
import pathlib
import sys

assert {file.name for file in pathlib.Path(sys.argv[1]).iterdir()} == {sys.argv[2]}, 'build emits only the run artifact'
CHECK
python3 - "$MOCK_TOOL_LOG" "$FIXTURE_REPO" "$FIXTURE_QT" "$TEST_ROOT/build.log" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
root, qt, build_log = sys.argv[2:]
git_calls = [call['args'] for call in calls if call['tool'] == 'git']
assert any('init' in args and args[-1] == root + '/.build/ci-framework' for args in git_calls), 'isolated dependency checkout'
assert any('sparse-checkout' in args and 'init' in args and '--cone' in args for args in git_calls), 'cone mode sparse checkout'
assert any('sparse-checkout' in args and args[-2:] == ['core', 'foundation'] for args in git_calls), 'only required framework modules are checked out'
assert any('fetch' in args and args[-1] == 'release/framework-fixture' for args in git_calls), 'selected framework ref'
assert any('fetch' in args and '--filter=blob:none' in args for args in git_calls), 'skip unused framework blobs when the server supports filtering'
assert any('rev-parse' in args and args[-1] == 'HEAD' for args in git_calls), 'report resolved dependency commit'
assert 'PowerCommFramework：release/framework-fixture -> 0123456789abcdef0123456789abcdef01234567' in pathlib.Path(build_log).read_text(), 'tag logs the pinned dependency commit'
configure = [call['args'] for call in calls if call['tool'] == 'cmake' and '-S' in call['args']]
assert len(configure) == 1
configure_call = next(call for call in calls if call['tool'] == 'cmake' and '-S' in call['args'])
assert configure_call['cc'] == 'gcc-10' and configure_call['cxx'] == 'g++-10', 'default GCC 10 toolchain'
assert configure_call['path_first'] == qt + '/bin', 'Qt 6 tools override inherited Qt 5 PATH'
assert configure_call['ld_library_path'] == qt + '/lib', 'Qt 6 runtime overrides inherited Qt 5 libraries'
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
assert '-DCMAKE_C_COMPILER_LAUNCHER=ccache' in configure_call['args'], 'C compiler cache launcher'
assert '-DCMAKE_CXX_COMPILER_LAUNCHER=ccache' in configure_call['args'], 'C++ compiler cache launcher'
ccache_calls = [call for call in calls if call['tool'] == 'ccache']
assert [call['args'] for call in ccache_calls] == [['--zero-stats'], ['--show-stats']], 'cache statistics wrap compilation'
assert all(call['ccache_base'] == root for call in ccache_calls), 'stable source-relative cache keys'
assert all(call['ccache_dir'] == root + '/.cache/ccache' for call in ccache_calls), 'cache stays in GitLab project directory'
packages = [call['args'] for call in calls if call['tool'] == 'package']
assert len(packages) == 1
assert '--build-dir=' + root + '/.build/ci-release' in packages[0], 'package selected build'
assert '--qt=' + qt in packages[0], 'package selected Qt SDK'
assert '--out=' + root + '/package' in packages[0], 'CI artifacts output'
smokes = [call['args'] for call in calls if call['tool'] == 'smoke']
assert smokes == [[root + '/package/PointMatchGuide_9.8.7.run']], 'validate the actual published run artifact'
assert not any(call['tool'] == 'curl' for call in calls), 'build must not upload'
CHECK
echo 'PASS: 精确版本标签、Release 主程序目标、依赖及 Qt 路径、打包目录一致且只生成 .run'

reset_calls
if ! CI_COMMIT_TAG= CI_COMMIT_BRANCH=main run_build; then
    echo 'FAIL: main branch push did not build' >&2
    cat "$TEST_ROOT/build.log" >&2
    exit 1
fi
python3 - "$MOCK_TOOL_LOG" "$TEST_ROOT/build.log" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
fetch_index = next(index for index, call in enumerate(calls)
                   if call['tool'] == 'git' and 'fetch' in call['args'])
configure_index = next(index for index, call in enumerate(calls)
                       if call['tool'] == 'cmake' and '-S' in call['args'])
build_index = next(index for index, call in enumerate(calls)
                   if call['tool'] == 'cmake' and '--build' in call['args'])
assert calls[fetch_index]['args'][-1] == 'refs/heads/codex/qt6-legacy', 'main fetches the latest dependency branch'
assert fetch_index < configure_index < build_index, 'dependency fetch precedes configure and compile'
assert 'PowerCommFramework：refs/heads/codex/qt6-legacy -> 0123456789abcdef0123456789abcdef01234567' in pathlib.Path(sys.argv[2]).read_text(), 'main logs resolved dependency commit'
CHECK
echo 'PASS: main 推送先拉取依赖分支，再配置和编译'
reset_calls
CI_COMMIT_BRANCH=main MOCK_GIT_FETCH_FAIL=1 expect_build_failure '依赖分支拉取失败时禁止编译'
python3 - "$MOCK_TOOL_LOG" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
assert any(call['tool'] == 'git' and 'fetch' in call['args'] for call in calls)
assert not any(call['tool'] == 'cmake' for call in calls), 'failed fetch must prevent configuration and compilation'
CHECK
reset_calls
if ! BUILD_JOBS=auto run_build; then echo 'FAIL: auto parallelism did not build' >&2; exit 1; fi
python3 - "$MOCK_TOOL_LOG" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
build = next(call['args'] for call in calls if call['tool'] == 'cmake' and '--build' in call['args'])
assert build[build.index('--parallel') + 1] == '7', 'auto uses all available CPUs'
CHECK
echo 'PASS: auto 使用 Runner 可用 CPU 数'
reset_calls
MOCK_CMAKE_FAIL=configure expect_build_failure 'CMake 配置失败不能报告构建成功'
reset_calls
MOCK_CMAKE_FAIL=build expect_build_failure '主程序编译失败不能报告构建成功'
reset_calls
MOCK_PACKAGE_FAIL=1 expect_build_failure '打包失败不能报告构建成功'
reset_calls
MOCK_SMOKE_FAIL=1 expect_build_failure '真实安装包启动验收失败不能报告构建成功'
python3 - "$MOCK_TOOL_LOG" <<'CHECK'
import json
import pathlib
import sys

calls = [json.loads(line) for line in pathlib.Path(sys.argv[1]).read_text().splitlines()]
assert any(call['tool'] == 'smoke' for call in calls), 'smoke failure must exercise the actual artifact gate'
assert not any(call['tool'] == 'curl' for call in calls), 'smoke failure cannot publish'
CHECK

write_valid_packages
reset_calls
if ! run_publish "$PACKAGE_DIR"; then echo 'FAIL: valid package did not upload' >&2; exit 1; fi
assert_publish_calls
echo 'PASS: 无摘要文件也只上传一个 .run，并精确清理旧摘要附件'
reset_calls
if ! run_publish; then echo 'FAIL: default package directory did not upload' >&2; exit 1; fi
assert_publish_calls
echo 'PASS: 默认发布目录与构建产物目录一致'

write_valid_packages
reset_calls
printf 'obsolete checksum\n' > "$PRODUCT.sha256"
printf 'unrelated attachment\n' > "$PACKAGE_DIR/operatornotes.txt"
printf 'other checksum\n' > "$PACKAGE_DIR/PointMatchGuide_9.8.8.run.sha256"
if ! run_publish "$PACKAGE_DIR"; then echo 'FAIL: extra attachments blocked run upload' >&2; exit 1; fi
assert_publish_calls
echo 'PASS: 发布目录中的摘要及其它附件不会被上传'
for status in 200 204; do
    reset_calls
    if ! MOCK_UPLOAD_STATUS="$status" MOCK_DELETE_STATUS=404 run_publish "$PACKAGE_DIR"; then
        echo "FAIL: upload HTTP $status was rejected" >&2
        exit 1
    fi
    assert_publish_calls
    echo "PASS: 发布包上传接受 HTTP $status"
done
for status in 302 307; do
    reset_calls
    MOCK_UPLOAD_STATUS="$status" MOCK_DELETE_STATUS=404 expect_publish_failure "上传 HTTP $status 不能报告成功或清理旧附件" "$PACKAGE_DIR"
    assert_failed_upload_calls
done
for status in 200 404; do
    reset_calls
    if ! MOCK_DELETE_STATUS="$status" run_publish "$PACKAGE_DIR"; then
        echo "FAIL: cleanup HTTP $status was rejected" >&2
        exit 1
    fi
    assert_publish_calls
    echo "PASS: 清理旧附件接受 HTTP $status"
done
for status in 403 500 503; do
    reset_calls
    MOCK_DELETE_STATUS="$status" expect_publish_failure "清理旧附件 HTTP $status 不能报告发布成功" "$PACKAGE_DIR"
    assert_publish_calls
done
reset_calls
MOCK_DELETE_FAIL=1 expect_publish_failure '清理旧附件网络失败不能报告发布成功' "$PACKAGE_DIR"
assert_publish_calls

write_valid_packages
reset_calls
: > "$PRODUCT"
expect_publish_failure '空发布包不能上传' "$PACKAGE_DIR"
assert_no_calls
write_valid_packages
reset_calls
rm "$PRODUCT"
expect_publish_failure '发布目录没有 .run 文件不能上传' "$PACKAGE_DIR"
assert_no_calls
write_valid_packages
reset_calls
mv "$PRODUCT" "$TEST_ROOT/external.run"
ln -s "$TEST_ROOT/external.run" "$PRODUCT"
expect_publish_failure '符号链接不能作为发布包上传' "$PACKAGE_DIR"
assert_no_calls
write_valid_packages
reset_calls
printf 'another release\n' > "$PACKAGE_DIR/PointMatchGuide_9.8.8.run"
expect_publish_failure '先校验全部发布包再开始上传' "$PACKAGE_DIR"
assert_no_calls
write_valid_packages
mv "$PRODUCT" "$PACKAGE_DIR/PointMatchGuide_9.8.8.run"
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
assert_failed_upload_calls
echo 'PASS: CI 构建与发布契约回归完成（无实际编译或上传）'
