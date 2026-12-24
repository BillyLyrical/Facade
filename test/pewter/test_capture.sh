#!/bin/sh
# test_capture.sh — pewter text+PNG capture gate
#
# squiz + PTY (pewter needs a TTY) + capture_probe as logic.
# Verifies CMD_CAPTURE_TEXT (0x2E) and CMD_CAPTURE_IMAGE (0x27) from
# the live SLsmg grid. Temp/logs under test/pewter/{tmp,log}.
#
# Usage: ~/bin/suck -T 60 ./test/pewter/test_capture.sh

set -e
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$REPO"

WORK="$REPO/test/pewter/tmp"
LOGD="$REPO/test/pewter/log"
rm -rf "$WORK/cap" "$LOGD"
mkdir -p "$WORK/cap" "$LOGD"

SQUIZ="$REPO/facade/src/squiz/squiz"
PEWTER="$REPO/faces/pewter/pewter"
BP="$REPO/apps/hello/hello.face"
PROBE="$WORK/capture_probe"

for b in "$SQUIZ" "$PEWTER"; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b (run make first)" >&2; exit 1; }
done
[ -f "$BP" ] || { echo "ERROR: missing blueprint: $BP" >&2; exit 1; }

# Probe links the installed bind lib (same as hello).
export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"
cc -std=c99 -Wall -Wextra -O2 \
	-I"$REPO/facade/sdk/2025/include" -I"$HOME/.facade/include" \
	-o "$PROBE" "$REPO/test/pewter/capture_probe.c" \
	-L"$REPO/facade/lib" -lfacade-bind \
	-L"$REPO/facade/src/com" -lipc -lnng -lpthread \
	-Wl,-rpath,"$REPO/facade/lib" \
	|| { echo "ERROR: probe build failed" >&2; exit 1; }

PASS=0; FAIL=0
ok()  { echo "  PASS: $1"; PASS=$((PASS + 1)); }
bad() { echo "  FAIL: $1"; FAIL=$((FAIL + 1)); }

echo "=== pewter text+PNG capture gate ==="

# pty.fork so pewter sees a TTY on stdin/stdout (it refuses otherwise).
# Do NOT redirect stdout away from the PTY — that is what makes pewter
# think it has no terminal. Drain the PTY in Python instead.
python3 - "$SQUIZ" "$PEWTER" "$BP" "$PROBE" "$WORK/cap" "$LOGD" <<'PY'
import os, pty, select, sys, time, signal

squiz, pewter, bp, probe, out, logd = sys.argv[1:7]
cmd = [squiz, "-f", pewter, "-b", bp, "-l", probe,
       "--", "--blueprint", bp, "--out", out]
pid, fd = pty.fork()
if pid == 0:
    os.environ["TERM"] = "xterm"
    os.environ["HOME"] = os.environ.get("HOME", "/home/clam")
    os.execv(cmd[0], cmd)

deadline = time.time() + 25
status = None
while time.time() < deadline:
    r, _, _ = select.select([fd], [], [], 0.2)
    if r:
        try:
            os.read(fd, 8192)
        except OSError:
            pass
    wp, st = os.waitpid(pid, os.WNOHANG)
    if wp == pid:
        status = st
        break

if status is None:
    os.kill(pid, signal.SIGTERM)
    time.sleep(0.3)
    try:
        os.kill(pid, signal.SIGKILL)
    except ProcessLookupError:
        pass
    os.waitpid(pid, 0)
    sys.exit(124)

# squiz's exit code is not the probe's. Probe writes cap/status.
if os.WIFEXITED(status) or os.WIFSIGNALED(status):
    sys.exit(0)
sys.exit(1)
PY
RC=$?

TEXT="$WORK/cap/capture.txt"
PNG="$WORK/cap/capture.png"
STATUS_FILE="$WORK/cap/status"

if [ -f "$STATUS_FILE" ] && [ "$(cat "$STATUS_FILE")" = "0" ]; then
	ok "probe status 0"
else
	bad "probe status (see $STATUS_FILE and $WORK/cap/capture_probe.log)"
fi

if [ -s "$TEXT" ] && grep -q 'Hello\|Facade\|hello\|Label\|Greet' "$TEXT"; then
	ok "text grid has app chrome/content"
else
	bad "text grid missing/unexpected (see $TEXT)"
fi

if [ -s "$TEXT" ] && ! grep -q $'\x1b' "$TEXT"; then
	ok "text grid has no ANSI"
else
	bad "text grid contains ANSI escapes"
fi

if [ -s "$PNG" ] && file "$PNG" | grep -q 'PNG image data'; then
	ok "file(1) says PNG ($(file -b "$PNG" | cut -d, -f1))"
else
	bad "PNG missing/invalid"
fi

echo ""
echo "=== capture gate: $PASS passed, $FAIL failed ==="
[ -s "$TEXT" ] && echo "  text: $TEXT ($(wc -c < "$TEXT") bytes)"
[ -s "$PNG" ] && echo "  png:  $PNG ($(wc -c < "$PNG") bytes)"
echo "  log:  $LOGD"
exit $([ "$FAIL" -eq 0 ] && echo 0 || echo 1)
