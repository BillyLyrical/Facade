#!/bin/sh
# test_window_surfaces.sh — topology gate: one top-level Window = one surface.
#
# countdown2.face (App[Window … Window …]) must fan out to TWO surfaces.
# [X] on one surface (FACE CMD_CLOSE) must leave the sibling running
# (SURFACE_CLOSED remaining=1). Last surface close remaining=0 exits the app.
#
# Usage: ~/bin/suck -T 60 ./test/window_surfaces/test_window_surfaces.sh
# Temp/logs under test/window_surfaces/{tmp,log} (see AGENTS.md).

set -e
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$REPO"

if [ -z "${DISPLAY:-}" ]; then
	echo "ERROR: no DISPLAY — veneer is a GUI face" >&2
	exit 1
fi

for b in \
	facade/src/broker/facaded \
	apps/countdown/countdown \
	faces/veneer/veneer; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b (run make first)" >&2; exit 1; }
done

if [ ! -x test/window_surfaces/face_close ]; then
	make -s -C test/window_surfaces \
		|| { echo "ERROR: cannot build test/window_surfaces/face_close" >&2; exit 1; }
fi

export FACADE_HOME="$REPO/test/window_surfaces/tmp"
LOGD="$REPO/test/window_surfaces/log"
rm -rf "$FACADE_HOME" "$LOGD"
mkdir -p "$FACADE_HOME/apps/countdown" "$FACADE_HOME/log" "$LOGD"

cp "$REPO/apps/countdown/countdown.face" \
   "$REPO/apps/countdown/countdown2.face" \
   "$FACADE_HOME/apps/countdown/"

cat > "$FACADE_HOME/config" <<EOF
[broker]
listen = unix://$FACADE_HOME/bind.sock
face_listen = unix://$FACADE_HOME/face.sock
db_path = $FACADE_HOME/db.sqlite
close_grace_ms = 2000
prompt_grace_ms = 5000
face_kill_ms = 2000
[face]
default = $REPO/faces/veneer/veneer
EOF

export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"
FACED="$REPO/facade/src/broker/facaded"
COUNTDOWN="$REPO/apps/countdown/countdown"
FACE_URI="unix://$FACADE_HOME/face.sock"

cleanup() {
	[ -n "${COUNTDOWN_PID:-}" ] && kill "$COUNTDOWN_PID" 2>/dev/null || true
	[ -n "${FACED_PID:-}" ] && kill "$FACED_PID" 2>/dev/null || true
	sleep 0.2
	[ -n "${COUNTDOWN_PID:-}" ] && kill -9 "$COUNTDOWN_PID" 2>/dev/null || true
	[ -n "${FACED_PID:-}" ] && kill -9 "$FACED_PID" 2>/dev/null || true
	wait 2>/dev/null || true
}
trap cleanup EXIT

echo "=== start facaded + countdown (countdown2 = two windows) ==="
"$FACED" --config "$FACADE_HOME/config" >"$LOGD/facaded.out" 2>&1 &
FACED_PID=$!
sleep 0.4
kill -0 "$FACED_PID" 2>/dev/null || { echo "FAIL: facaded did not start" >&2; exit 1; }

FACADE_BROKER_URI="unix://$FACADE_HOME/bind.sock" \
	"$COUNTDOWN" --blueprint "$FACADE_HOME/apps/countdown/countdown2.face" \
	>"$LOGD/countdown.out" 2>&1 &
COUNTDOWN_PID=$!
sleep 1.0

CLOG="$FACADE_HOME/log/countdown.log"
BLOG="$FACADE_HOME/log/facaded.log"
[ -f "$CLOG" ] || { echo "FAIL: no countdown log"; exit 1; }
[ -f "$BLOG" ] || { echo "FAIL: no facaded log"; exit 1; }

fail() { echo "FAIL: $*"; echo "--- countdown ---"; tail -30 "$CLOG"; echo "--- facaded ---"; tail -40 "$BLOG"; exit 1; }

grep -q "blueprint has 2 windows → 2 surfaces" "$BLOG" \
	|| fail "REGISTER did not fan out to 2 surfaces"
grep -q "surface 1 ready" "$CLOG" || fail "no surface 1 ready"
grep -q "surface 2 ready" "$CLOG" || fail "no surface 2 ready"
grep -q "live=2" "$CLOG" || fail "app never saw live=2"
echo "PASS: two windows = two surfaces (live=2)"

# --- close surface 2 only (FACE CMD_CLOSE, the [X] path) ---
echo "=== [X] on surface 2 — sibling must stay ==="
test/window_surfaces/face_close "$FACE_URI" 1 2
sleep 0.6

grep -q "SURFACE_CLOSED sid=2 reason=USER_CLOSED remaining=1" "$CLOG" \
	|| fail "expected SURFACE_CLOSED sid=2 remaining=1"
kill -0 "$COUNTDOWN_PID" 2>/dev/null || fail "countdown exited after closing one window"
grep -q "surface 1 ready" "$CLOG" || fail "lost surface 1 log"
echo "PASS: close one window leaves the other (remaining=1, app alive)"

# --- close surface 1 (last) ---
echo "=== [X] on surface 1 — last surface, app exits ==="
test/window_surfaces/face_close "$FACE_URI" 1 1
sleep 0.8

grep -q "SURFACE_CLOSED sid=1 reason=USER_CLOSED remaining=0" "$CLOG" \
	|| fail "expected SURFACE_CLOSED sid=1 remaining=0"
grep -q "all surfaces closed, exiting" "$CLOG" \
	|| fail "countdown did not take last-surface exit"
if kill -0 "$COUNTDOWN_PID" 2>/dev/null; then
	fail "countdown still running after last surface closed"
fi
echo "PASS: last window close exits the app (remaining=0)"

echo "=== window_surfaces 3/3 ==="
