#!/usr/bin/env bash

# 在 Ubuntu 20.04 上同步 pointmatchguide 与同级 powercommcore 仓库。
# 默认从脚本所在目录识别 pointmatchguide，并将 powercommcore 放在其同级目录。

set -Eeuo pipefail
# 即使调用方误用 bash -x，也不在跟踪输出中暴露认证信息。
set +x

readonly GITLAB_BASE_URL="${GITLAB_BASE_URL:-http://172.18.87.100:8090}"
readonly GITLAB_NAMESPACE="${GITLAB_NAMESPACE:-jwang3}"
readonly GITLAB_USERNAME="${GITLAB_USERNAME:-jwang3}"
readonly MAIN_BRANCH="${MAIN_BRANCH:-main}"

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
WORKSPACE_DIR="$(dirname -- "${SCRIPT_DIR}")"
POINTMATCHGUIDE_DIR="${SCRIPT_DIR}"
POWERCOMMCORE_DIR="${WORKSPACE_DIR}/powercommcore"

POINTMATCHGUIDE_REMOTE="${GITLAB_BASE_URL%/}/${GITLAB_NAMESPACE}/pointmatchguide"
POWERCOMMCORE_REMOTE="${GITLAB_BASE_URL%/}/${GITLAB_NAMESPACE}/powercommcore"

log() {
    printf '[INFO] %s\n' "$*"
}

fail() {
    printf '[ERROR] %s\n' "$*" >&2
    exit 1
}

command -v git >/dev/null 2>&1 || fail '未找到 git，请先执行：sudo apt update && sudo apt install -y git'

# 密码不写入脚本、Git URL 或命令行参数；默认在终端中隐藏读取。
if [[ -z "${GITLAB_PASSWORD:-}" ]]; then
    [[ -t 0 ]] || fail '当前不是交互式终端，请通过 GITLAB_PASSWORD 环境变量提供 GitLab 密码。'
    read -r -s -p "GitLab password for ${GITLAB_USERNAME}: " GITLAB_PASSWORD
    printf '\n'
fi
[[ -n "${GITLAB_PASSWORD}" ]] || fail 'GitLab 密码不能为空。'
export GITLAB_USERNAME GITLAB_PASSWORD

# 用临时 askpass 程序向 Git 提供凭据，避免把密码拼接到仓库地址中。
ASKPASS_DIR="$(mktemp -d)"
ASKPASS_FILE="${ASKPASS_DIR}/git-askpass.sh"
cleanup() {
    rm -f -- "${ASKPASS_FILE}"
    rmdir -- "${ASKPASS_DIR}" 2>/dev/null || true
    unset GITLAB_PASSWORD GIT_ASKPASS GIT_TERMINAL_PROMPT
}
trap cleanup EXIT

cat >"${ASKPASS_FILE}" <<'ASKPASS'
#!/usr/bin/env bash
case "${1:-}" in
    *Username*|*username*) printf '%s\n' "${GITLAB_USERNAME}" ;;
    *Password*|*password*) printf '%s\n' "${GITLAB_PASSWORD}" ;;
    *) exit 1 ;;
esac
ASKPASS
chmod 700 "${ASKPASS_FILE}"
export GIT_ASKPASS="${ASKPASS_FILE}"
export GIT_TERMINAL_PROMPT=0

sync_repository() {
    local display_name="$1"
    local repository_dir="$2"
    local remote_url="$3"
    local current_branch

    if [[ ! -e "${repository_dir}" ]]; then
        log "${display_name} 不存在，克隆到 ${repository_dir}"
        git clone --branch "${MAIN_BRANCH}" --single-branch "${remote_url}" "${repository_dir}"
        return
    fi

    [[ -d "${repository_dir}/.git" ]] || fail "${repository_dir} 已存在，但不是 Git 仓库。"

    current_branch="$(git -C "${repository_dir}" symbolic-ref --quiet --short HEAD || true)"
    [[ "${current_branch}" == "${MAIN_BRANCH}" ]] || \
        fail "${display_name} 当前分支为 '${current_branch:-detached HEAD}'，请切换到 ${MAIN_BRANCH} 后重试。"

    # 未提交的已跟踪改动可能与远端更新冲突，因此不自动暂存或覆盖。
    if [[ -n "$(git -C "${repository_dir}" status --porcelain --untracked-files=no)" ]]; then
        fail "${display_name} 存在未提交的已跟踪改动，请先提交或暂存后重试。"
    fi

    log "正在更新 ${display_name}：${repository_dir}"
    git -C "${repository_dir}" pull --ff-only origin "${MAIN_BRANCH}"
}

sync_repository 'pointmatchguide' "${POINTMATCHGUIDE_DIR}" "${POINTMATCHGUIDE_REMOTE}"
sync_repository 'powercommcore' "${POWERCOMMCORE_DIR}" "${POWERCOMMCORE_REMOTE}"

log '两个仓库均已同步到最新版本。'
