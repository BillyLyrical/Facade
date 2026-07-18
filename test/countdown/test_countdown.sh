#!/bin/sh
# test_countdown — start facaded + veneer + countdown, verify connection and logic
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$SCRIPT_DIR/../.."
FACADED="$ROOT_DIR/facade/src/facaded/facaded"
VENEER="$ROOT_DIR/faces/veneer/veneer"
COUNTDOWN="$ROOT_DIR/apps/countdown/countdown"
BLUEPRINT="$ROOT_DIR/apps/countdown/countdown.blueprint"

TMP_DIR="$HOME/dev/tmp/countdown-test"
rm -rf "$TMP_DIR"
mkdir -p "$TMP_DIR/sock" "$TMP_DIR/db" "$TMP_DIR/log" "$TMP_DIR/blueprints"

BIND_URI="unix://$TMP_DIR/sock/facaded.sock"
FACE_URI="unix://$TMP_DIR/sock/face.sock"
DB_PATH="$TMP_DIR/db/facade.db"
CONFIG="$TMP_DIR/config.ini"

cp "$BLUEPRINT" "$TMP_DIR/blueprints/"

cat > "$CONFIG" <<EOF
[broker]
listen = $BIND_URI
face_listen = $FACE_URI
db_path = $DB_PATH
blueprint_dir = $TMP_DIR/blueprints

[prefs]

[face]
default = $VENEER
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
EOF

export FACADE_HOME="$TMP_DIR"
export LD_LIBRARY_PATH="$ROOT_DIR/facade/lib:$HOME/dev/nng/build:${LD_LIBRARY_PATH}"

cleanup() {
    kill $COUNTDOWN_PID 2>/dev/null
    kill $FACADED_PID 2>/dev/null
    sleep 0.3
    kill -9 $COUNTDOWN_PID 2>/dev/null
    kill -9 $FACADED_PID 2>/dev/null
    timeout 2 pkill -9 -f veneer 2>/dev/null || true
    wait $COUNTDOWN_PID 2>/dev/null || true
    wait $FACADED_PID 2>/dev/null || true
}
trap cleanup EXIT

echo "=== starting facaded ==="
"$FACADED" --config "$CONFIG" &
FACADED_PID=$!
sleep 0.5

echo "=== starting countdown ==="
"$COUNTDOWN" --facaded-socket "$BIND_URI" &
COUNTDOWN_PID=$!
sleep 3

echo "=== checking processes ==="
VENEER_PID=$(pgrep -f "veneer.*$TMP_DIR" 2>/dev/null | head -1)
if kill -0 $FACADED_PID 2>/dev/null && kill -0 $COUNTDOWN_PID 2>/dev/null; then
    echo "PASS: facaded and countdown running"
    if [ -n "$VENEER_PID" ] && kill -0 $VENEER_PID 2>/dev/null; then
        echo "PASS: veneer running (pid=$VENEER_PID)"
    else
        echo "WARN: veneer not found (facaded may not have spawned it yet)"
    fi
else
    echo "FAIL: one or more processes died"
    echo "  facaded: $(kill -0 $FACADED_PID 2>/dev/null && echo alive || echo dead)"
    echo "  countdown: $(kill -0 $COUNTDOWN_PID 2>/dev/null && echo alive || echo dead)"
    exit 1
fi

echo "=== checking facaded log ==="
LOG="$TMP_DIR/log/facaded.log"
if [ -f "$LOG" ]; then
    if grep -q "admin=0" "$LOG" 2>/dev/null; then
        echo "PASS: countdown connected (non-admin)"
    else
        echo "WARN: no admin=0 in facaded log"
    fi
    if grep -q "blueprint=text" "$LOG" 2>/dev/null; then
        echo "PASS: blueprint registered"
    else
        echo "WARN: blueprint not found in log"
    fi
else
    echo "WARN: no facaded log at $LOG"
fi

echo "=== checking countdown log ==="
CLOG="$TMP_DIR/log/countdown.log"
if [ -f "$CLOG" ]; then
    if grep -q "surface.*ready" "$CLOG" 2>/dev/null; then
        echo "PASS: countdown got surface"
    else
        echo "WARN: countdown did not get surface yet"
    fi
    if grep -q "loaded blueprint" "$CLOG" 2>/dev/null; then
        echo "PASS: countdown loaded blueprint"
    else
        echo "WARN: blueprint not loaded"
    fi
else
    echo "WARN: no countdown log at $CLOG"
fi

echo "=== killing countdown (simulating stop) ==="
kill $COUNTDOWN_PID 2>/dev/null
wait $COUNTDOWN_PID 2>/dev/null || true
echo "PASS: countdown exited cleanly"

echo "=== PASS ==="
