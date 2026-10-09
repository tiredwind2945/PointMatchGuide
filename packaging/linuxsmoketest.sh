#!/usr/bin/env bash
# Launch the actual self-extracting release and close its QML main window.
set -euo pipefail
fail() { echo "错误：Linux 发布包启动验证失败：$*" >&2; exit 1; }
if [ "${1:-}" != --under-xvfb ]; then
    [ "$#" = 1 ] || fail '需要指定一个 .run 发布包。'
    package="$(realpath -e -- "$1")"
    [ -x "$package" ] && [ -f "$package" ] || fail '发布包不可执行。'
    for tool in xvfb-run xwininfo xdotool timeout setsid python3; do
        command -v "$tool" >/dev/null || fail "缺少验证工具：$tool"
    done
    exec timeout --kill-after=5s 45s xvfb-run -a -s '-screen 0 1600x1000x24' \
        bash "$0" --under-xvfb "$package"
fi
[ "$#" = 2 ] || fail '无效的验证参数。'
test_root="$(mktemp -d)"
app_pid=''
cleanup() {
    if [ -n "$app_pid" ]; then
        kill -TERM -- "-$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
    fi
    rm -rf -- "$test_root"
}
trap cleanup EXIT
export XDG_CONFIG_HOME="$test_root/config" XDG_DATA_HOME="$test_root/data"
export XDG_CACHE_HOME="$test_root/cache" XDG_RUNTIME_DIR="$test_root/runtime"
export TMPDIR="$test_root" QT_QPA_PLATFORM=xcb QT_QUICK_BACKEND=software QT_IM_MODULE=compose
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
setsid "$2" > "$test_root/startup.log" 2>&1 &
app_pid=$!
window=''
for ((attempt = 0; attempt < 150; attempt++)); do
    if ! kill -0 "$app_pid" 2>/dev/null; then
        cat "$test_root/startup.log" >&2
        fail '主窗口出现前程序已退出。'
    fi
    window="$(xdotool search --onlyvisible --name '^自动对点向导$' 2>/dev/null | head -n 1 || true)"
    [ -z "$window" ] || break
    sleep 0.1
done
if [ -z "$window" ]; then
    cat "$test_root/startup.log" >&2
    fail '未显示 QML 主窗口。'
fi
xwininfo -id "$window" | rg -q 'Map State: IsViewable' || fail '主窗口不可见。'
# WM_DELETE_WINDOW exercises normal Qt teardown without needing a window manager.
python3 - "$window" <<'PY'
import ctypes
import sys

class ClientMessage(ctypes.Structure):
    _fields_ = [('type', ctypes.c_int), ('serial', ctypes.c_ulong),
                ('send_event', ctypes.c_int), ('display', ctypes.c_void_p),
                ('window', ctypes.c_ulong), ('message_type', ctypes.c_ulong),
                ('format', ctypes.c_int), ('data', ctypes.c_long * 5)]

class Event(ctypes.Union):
    _fields_ = [('client', ClientMessage), ('padding', ctypes.c_long * 24)]

x11 = ctypes.CDLL('libX11.so.6')
x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
x11.XOpenDisplay.restype = ctypes.c_void_p
x11.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
x11.XInternAtom.restype = ctypes.c_ulong
x11.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.POINTER(Event)]
x11.XFlush.argtypes = [ctypes.c_void_p]
x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
display = x11.XOpenDisplay(None)
if not display:
    raise SystemExit('无法连接发布验证 X11 服务。')
window = int(sys.argv[1])
event = Event()
event.client = ClientMessage(33, 0, 1, display, window,
    x11.XInternAtom(display, b'WM_PROTOCOLS', 0), 32,
    (ctypes.c_long * 5)(x11.XInternAtom(display, b'WM_DELETE_WINDOW', 0), 0, 0, 0, 0))
sent = x11.XSendEvent(display, window, 0, 0, ctypes.byref(event))
x11.XFlush(display)
x11.XCloseDisplay(display)
if not sent:
    raise SystemExit('发送主窗口关闭事件失败。')
PY
for ((attempt = 0; attempt < 100; attempt++)); do
    kill -0 "$app_pid" 2>/dev/null || break
    sleep 0.1
done
if kill -0 "$app_pid" 2>/dev/null; then
    cat "$test_root/startup.log" >&2
    fail '主窗口关闭后程序未退出。'
fi
if ! wait "$app_pid"; then
    cat "$test_root/startup.log" >&2
    fail '程序未正常退出。'
fi
app_pid=''
echo 'PASS: .run 发布包已显示 QML 主窗口并正常退出。'
