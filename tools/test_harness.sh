#!/bin/sh
# test_harness.sh — set up tests/tmp/.masque as a self-contained dev environment
#
# Usage:
#   tools/test_harness.sh              # setup + run masqued + groucho
#   tools/test_harness.sh setup        # setup only
#   tools/test_harness.sh start        # setup + start masqued + groucho
#   tools/test_harness.sh stop         # stop all
#   tools/test_harness.sh log          # tail masqued log
#   tools/test_harness.sh status       # check processes
#
# Source this to get env vars:
#   . tools/test_harness.sh env
set -e

REPO="$(cd "$(dirname "$0")/.." && pwd)"
HARNESS="$REPO/tests/tmp/.masque"
MASQUED="$REPO/masque/src/masqued/masqued"
GROUPCHO="$REPO/apps/groucho/groucho"
FACADES="$REPO/facades"
PID_FILE="$HARNESS/masqued.pid"
GROUCHO_PID_FILE="$HARNESS/groucho.pid"

setup() {
    echo "=== test harness setup ==="

    mkdir -p "$HARNESS"/{sock,db,log,blueprints,i18n,lib}

    echo "installing libs..."
    cp "$REPO/masque/lib/libmasque-bind.so" "$HARNESS/lib/" 2>/dev/null || true
    cp "$REPO/masque/lib/libmasque-face.so" "$HARNESS/lib/" 2>/dev/null || true
    cp "$REPO/masque/lib/libnng.so"*        "$HARNESS/lib/" 2>/dev/null || true

    cat > "$HARNESS/config" <<EOF
[broker]
listen = unix://$HARNESS/sock/masqued.sock
face_listen = unix://$HARNESS/sock/face.sock
db_path = $HARNESS/db/masque.db
blueprint_dir = $HARNESS/blueprints

[facade]
default = $FACADES/veneer/veneer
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
    export MASQUE_HOME="$HARNESS"
    export LD_LIBRARY_PATH="$HARNESS/lib:$REPO/masque/src/com:$REPO/masque/lib:$HOME/dev/nng/build:${LD_LIBRARY_PATH}"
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
    timeout 2 pkill -u "$(id -u)" -f "masqued.*$HARNESS" 2>/dev/null || true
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

    echo "starting masqued..."
    "$MASQUED" &
    echo $! > "$PID_FILE"
    sleep 0.5

    if ! kill -0 "$(cat "$PID_FILE")" 2>/dev/null; then
        echo "FAIL: masqued failed to start"
        tail -20 "$HARNESS/log/masqued.log" 2>/dev/null
        exit 1
    fi

    echo "starting groucho..."
    "$GROUPCHO" --masqued-socket "unix://$HARNESS/sock/masqued.sock" &
    echo $! > "$GROUCHO_PID_FILE"
    GROUCHO_PID=$!
    sleep 1

    trap cleanup EXIT INT TERM

    echo ""
    echo "  masqued:  PID $(cat "$PID_FILE")"
    echo "  groucho:  PID $GROUCHO_PID"
    echo "  MASQUE_HOME=$HARNESS"
    echo "  log:      $HARNESS/log/masqued.log"
    echo "  sock:     $HARNESS/sock/masqued.sock"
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
    tail -f "$HARNESS/log/masqued.log"
    ;;
status)
    if [ -f "$PID_FILE" ] && kill -0 "$(cat "$PID_FILE")" 2>/dev/null; then
        echo "masqued running (PID $(cat "$PID_FILE"))"
    else
        echo "masqued not running"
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
    echo "MASQUE_HOME=$MASQUE_HOME"
    echo "LD_LIBRARY_PATH=$LD_LIBRARY_PATH"
    ;;
*)
    echo "Usage: tools/test_harness.sh [setup|start|stop|log|status|env]"
    exit 1
    ;;
esac
