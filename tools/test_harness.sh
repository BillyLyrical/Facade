#!/bin/sh
# test_harness.sh — set up test/tmp/.facade as a self-contained dev environment
#
# Usage:
#   tools/test_harness.sh              # setup + run facaded + groucho
#   tools/test_harness.sh setup        # setup only
#   tools/test_harness.sh start        # setup + start facaded + groucho
#   tools/test_harness.sh stop         # stop all
#   tools/test_harness.sh log          # tail facaded log
#   tools/test_harness.sh status       # check processes
#
# Source this to get env vars:
#   . tools/test_harness.sh env
set -e

REPO="$(cd "$(dirname "$0")/.." && pwd)"
HARNESS="$REPO/test/tmp/.facade"
FACADED="$REPO/facade/src/broker/facaded"
GROUPCHO="$REPO/apps/groucho/groucho"
FACES="$REPO/faces"
PID_FILE="$HARNESS/facaded.pid"
GROUCHO_PID_FILE="$HARNESS/groucho.pid"

setup() {
    echo "=== test harness setup ==="

    mkdir -p "$HARNESS"/sock
    mkdir -p "$HARNESS"/db
    mkdir -p "$HARNESS"/log
    mkdir -p "$HARNESS"/apps
    mkdir -p "$HARNESS"/i18n
    mkdir -p "$HARNESS"/lib

    echo "installing libs..."
    cp "$REPO/facade/lib/libfacade-bind.so."* "$HARNESS/lib/" 2>/dev/null || true
    cp "$REPO/facade/lib/libfacade-face.so."* "$HARNESS/lib/" 2>/dev/null || true
    cp "$REPO/facade/lib/libfacade-broker.so."* "$HARNESS/lib/" 2>/dev/null || true
    cp "$REPO/facade/lib/libnng.so"*          "$HARNESS/lib/" 2>/dev/null || true

    # groucho loads its blueprint from $FACADE_HOME/apps/groucho/ (no FACADE_SRC in harness)
    mkdir -p "$HARNESS/apps/groucho"
    cp "$REPO/apps/groucho/"*.face "$HARNESS/apps/groucho/" 2>/dev/null || true

    cat > "$HARNESS/config" <<EOF
[broker]
listen = unix://$HARNESS/sock/facaded.sock
face_listen = unix://$HARNESS/sock/face.sock
db_path = $HARNESS/db/facade.db
blueprint_dir = $HARNESS/apps

[face]
default = $FACES/veneer/veneer
font = /usr/share/fonts/truetype/noto/NotoSans-Bold.ttf
font_size = 14

[prefs]
admin = groucho
EOF

    echo "  $HARNESS/"
    echo "  config, sock/, db/, log/, blueprints/, i18n/, lib/"
    echo "=== setup done ==="
}

export_env() {
    export FACADE_HOME="$HARNESS"
    export LD_LIBRARY_PATH="$HARNESS/lib:$REPO/facade/src/com:$REPO/facade/lib:${LD_LIBRARY_PATH}"
}

stop_all() {
    # stop from pid files
    for pf in "$PID_FILE" "$GROUCHO_PID_FILE"; do
        if [ -f "$pf" ]; then
            OLD_PID=$(cat "$pf")
            kill "$OLD_PID" 2>/dev/null && wait "$OLD_PID" 2>/dev/null || true
            rm -f "$pf"
        fi
    done
    # kill anything still running on our socket
    timeout 2 pkill -u "$(id -u)" -f "facaded.*$HARNESS" 2>/dev/null || true
    timeout 2 pkill -u "$(id -u)" -f "groucho.*$HARNESS" 2>/dev/null || true
    sleep 0.3
}

cleanup() {
    echo ""
    echo "shutting down..."
    stop_all
}

start() {
    setup
    stop_all

    export_env

    echo "starting facaded..."
    "$FACADED" &
    echo $! > "$PID_FILE"
    sleep 0.5

    if ! kill -0 "$(cat "$PID_FILE")" 2>/dev/null; then
        echo "FAIL: facaded failed to start"
        tail -20 "$HARNESS/log/facaded.log" 2>/dev/null
        exit 1
    fi

    echo "starting groucho..."
    "$GROUPCHO" --facaded-socket "unix://$HARNESS/sock/facaded.sock" &
    echo $! > "$GROUCHO_PID_FILE"
    GROUCHO_PID=$!
    sleep 1

    trap cleanup EXIT INT TERM

    echo ""
    echo "  facaded:  PID $(cat "$PID_FILE")"
    echo "  groucho:  PID $GROUCHO_PID"
    echo "  FACADE_HOME=$HARNESS"
    echo "  log:      $HARNESS/log/facaded.log"
    echo "  sock:     $HARNESS/sock/facaded.sock"
    echo ""
    echo "  Ctrl+C to stop"
    echo ""
    wait $GROUCHO_PID 2>/dev/null
    stop_all
}

case "${1:-start}" in
setup)
    setup
    ;;
start)
    start
    ;;
stop)
    stop_all
    echo "stopped"
    ;;
log)
    tail -f "$HARNESS/log/facaded.log"
    ;;
status)
    if [ -f "$PID_FILE" ] && kill -0 "$(cat "$PID_FILE")" 2>/dev/null; then
        echo "facaded running (PID $(cat "$PID_FILE"))"
    else
        echo "facaded not running"
    fi
    if [ -f "$GROUCHO_PID_FILE" ] && kill -0 "$(cat "$GROUCHO_PID_FILE")" 2>/dev/null; then
        echo "groucho running (PID $(cat "$GROUCHO_PID_FILE"))"
    else
        echo "groucho not running"
    fi
    ;;
env)
    setup
    export_env
    echo "FACADE_HOME=$FACADE_HOME"
    echo "LD_LIBRARY_PATH=$LD_LIBRARY_PATH"
    ;;
*)
    echo "Usage: tools/test_harness.sh [setup|start|stop|log|status|env]"
    exit 1
    ;;
esac
