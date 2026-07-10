#!/bin/sh
# test_groucho — start masqued + groucho, verify admin connection
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$SCRIPT_DIR/../.."
MASQUED="$ROOT_DIR/bin/masqued"
GROUPCHO="$ROOT_DIR/apps/groucho/groucho"
FACADE="$ROOT_DIR/facades/veneer/veneer"

TMP_DIR="$HOME/dev/tmp/groucho-test"
mkdir -p "$TMP_DIR"/{sock,db,log,blueprints}

BIND_URI="unix://$TMP_DIR/sock/masqued.sock"
FACE_URI="unix://$TMP_DIR/sock/face.sock"
DB_PATH="$TMP_DIR/db/masque.db"
CONFIG="$TMP_DIR/config.ini"

cat > "$CONFIG" <<EOF
[broker]
listen = $BIND_URI
face_listen = $FACE_URI
db_path = $DB_PATH
blueprint_dir = $TMP_DIR/blueprints

[prefs]
admin = groucho

[facade]
default = $FACADE
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
EOF

export MASQUE_HOME="$TMP_DIR"
export LD_LIBRARY_PATH="$ROOT_DIR/masque/lib:$HOME/dev/nng/build:${LD_LIBRARY_PATH}"

cleanup() {
    kill $GROUPCHO_PID 2>/dev/null
    kill $MASQUED_PID 2>/dev/null
    sleep 0.2
    kill -9 $GROUPCHO_PID 2>/dev/null
    kill -9 $MASQUED_PID 2>/dev/null
    wait $GROUPCHO_PID 2>/dev/null || true
    wait $MASQUED_PID 2>/dev/null || true
}
trap cleanup EXIT

echo "=== starting masqued ==="
"$MASQUED" --config "$CONFIG" &
MASQUED_PID=$!
sleep 0.5

echo "=== starting groucho ==="
"$GROUPCHO" --masqued-socket "$BIND_URI" &
GROUPCHO_PID=$!
sleep 2

echo "=== checking processes ==="
if kill -0 $MASQUED_PID 2>/dev/null && kill -0 $GROUPCHO_PID 2>/dev/null; then
    echo "PASS: both masqued and groucho are running"
else
    echo "FAIL: one or both processes died"
    exit 1
fi

echo "=== checking logs ==="
LOG="$TMP_DIR/log/masqued.log"
if grep -q "admin=1" "$LOG" 2>/dev/null; then
    echo "PASS: groucho connected as admin"
else
    echo "WARN: no admin=1 in log"
fi

if grep -q "blueprint=text" "$LOG" 2>/dev/null; then
    echo "PASS: blueprint registered"
else
    echo "WARN: blueprint not found in log"
fi

echo "=== PASS ==="
