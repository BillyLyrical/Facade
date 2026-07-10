#!/bin/sh
# test_rapture_groucho.sh — run masqued + groucho with rapture facade
# Uses MASQUE_HOME for all paths. No hardcoded URIs.
set -e

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
MASQUED="$ROOT/bin/masqued"
GROUPCHO="$ROOT/apps/groucho/groucho"
RAPTURE="$ROOT/facades/rapture/rapture"

export MASQUE_HOME="${MASQUE_HOME:-$HOME/dev/tmp/rapture-groucho}"
rm -rf "$MASQUE_HOME"
mkdir -p "$MASQUE_HOME"/{sock,db,log,blueprints}

# write config — derive all paths from MASQUE_HOME
cat > "$MASQUE_HOME/config.ini" <<EOF
[broker]
listen = unix://$MASQUE_HOME/sock/masqued.sock
face_listen = unix://$MASQUE_HOME/sock/face.sock
db_path = $MASQUE_HOME/db/masque.db
blueprint_dir = $MASQUE_HOME/blueprints

[prefs]
admin = groucho

[facade]
default = $RAPTURE
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
bg = #FFF8E8
surface = #FFFDF0
text = #8B5A00
text_dim = #A08050
border = #DAA520
accent = #B8860B
hover = #FFF0B4
pressed = #DAA520
sep = #DAA520
EOF

export LD_LIBRARY_PATH="$ROOT/masque/lib:$HOME/dev/nng/build:${LD_LIBRARY_PATH}"

cleanup() {
    kill $GROUPCHO_PID 2>/dev/null || true
    kill $MASQUED_PID 2>/dev/null || true
    sleep 0.3
    kill -9 $GROUPCHO_PID 2>/dev/null || true
    kill -9 $MASQUED_PID 2>/dev/null || true
    wait $GROUPCHO_PID 2>/dev/null || true
    wait $MASQUED_PID 2>/dev/null || true
}
trap cleanup EXIT

echo "=== masqued ==="
"$MASQUED" --config "$MASQUE_HOME/config.ini" &
MASQUED_PID=$!
sleep 0.5

if ! kill -0 $MASQUED_PID 2>/dev/null; then
    echo "FAIL: masqued did not start"
    exit 1
fi

echo "=== groucho (MASQUE_HOME=$MASQUE_HOME) ==="
"$GROUPCHO" &
GROUPCHO_PID=$!
sleep 4

echo "=== check ==="
if kill -0 $MASQUED_PID 2>/dev/null && kill -0 $GROUPCHO_PID 2>/dev/null; then
    echo "PASS: masqued (pid $MASQUED_PID) + groucho (pid $GROUPCHO_PID) running"
else
    echo "FAIL: process died"
    echo "--- masqued log ---"
    cat "$MASQUE_HOME/log/masqued.log" 2>/dev/null | grep -E "ERR|WARN|PARSE|SPAWN|BLUEPRINT|FACE" | tail -20
    echo "--- groucho log ---"
    tail -15 "$HOME/dev/tmp/groucho.log" 2>/dev/null
    exit 1
fi

echo "=== log highlights ==="
cat "$MASQUE_HOME/log/masqued.log" 2>/dev/null | grep -E "SPAWN|BLUEPRINT|FACE|OK_SURFACE|tree" | tail -10

echo ""
echo "rapture should have opened a window. Close it to exit."
wait $GROUPCHO_PID 2>/dev/null || true
