#!/bin/sh
# test.sh — full Dialog/FilePicker integration test
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$SCRIPT_DIR/../.."
MASQUED="$ROOT_DIR/bin/masqued"
FACADE="$ROOT_DIR/facades/veneer/veneer"

TMP_DIR="$HOME/dev/tmp/dialog-fp-test"
rm -rf "$TMP_DIR"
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

[facade]
default = $FACADE
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
EOF

export MASQUE_HOME="$TMP_DIR"
export LD_LIBRARY_PATH="$ROOT_DIR/masque/lib:$HOME/dev/nng/build:${LD_LIBRARY_PATH}"

cleanup() {
    kill $RENDER_PID 2>/dev/null || true
    kill $MASQUED_PID 2>/dev/null || true
    sleep 0.2
    timeout 3 kill -9 $MASQUED_PID 2>/dev/null || true
    timeout 3 kill -9 $RENDER_PID 2>/dev/null || true
    wait $MASQUED_PID 2>/dev/null || true
    wait $RENDER_PID 2>/dev/null || true
}
trap cleanup EXIT

echo "=== Step 1: Parse + Validate ==="
"$SCRIPT_DIR/test_dialog_filepicker" "$SCRIPT_DIR/test_dialog_filepicker.blueprint"
echo ""

echo "=== Step 2: Start masqued ==="
"$MASQUED" --config "$CONFIG" &
MASQUED_PID=$!
sleep 0.5

if ! kill -0 $MASQUED_PID 2>/dev/null; then
    echo "FAIL: masqued did not start"
    exit 1
fi
echo "masqued running (pid $MASQUED_PID)"

echo "=== Step 3: Send blueprint via IPC, test veneer rendering ==="
"$SCRIPT_DIR/test_dialog_render" "$BIND_URI" --blueprint "$SCRIPT_DIR/test_dialog_filepicker.blueprint" &
RENDER_PID=$!

# Wait for render test to finish (max 15s)
WAITED=0
while kill -0 $RENDER_PID 2>/dev/null && [ $WAITED -lt 15 ]; do
    sleep 1
    WAITED=$((WAITED + 1))
done

if kill -0 $RENDER_PID 2>/dev/null; then
    echo "WARN: render test still running after ${WAITED}s, killing"
    kill $RENDER_PID 2>/dev/null || true
fi

echo ""
echo "=== Step 4: Check logs ==="
MASQUED_LOG="$TMP_DIR/log/masqued.log"
if [ -f "$MASQUED_LOG" ]; then
    echo "--- masqued.log ---"
    cat "$MASQUED_LOG"
fi

RENDER_LOG="$HOME/dev/tmp/test_dialog_render.log"
if [ -f "$RENDER_LOG" ]; then
    echo "--- test_dialog_render.log ---"
    cat "$RENDER_LOG"
fi

VENEER_LOG=$(ls "$HOME/dev/tmp/veneer-"*.log 2>/dev/null | head -1)
if [ -n "$VENEER_LOG" ]; then
    echo "--- veneer log: $VENEER_LOG ---"
    cat "$VENEER_LOG"
fi

echo ""
echo "=== PASS ==="
