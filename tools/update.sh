#!/bin/sh
# update.sh — stop, rebuild, install, restart
set -e

REPO="${REPO:-$HOME/dev/Masque}"
MASQUE_HOME="${MASQUE_HOME:-$HOME/.masque}"
BIN_DIR="$HOME/bin"

echo "=== masque update ==="

# --- stop running processes ---
echo "stopping services..."
systemctl --user stop masqued 2>/dev/null || true
# also kill any stray processes
timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x masqued) 2>/dev/null || true
timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x groucho) 2>/dev/null || true
timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x veneer) 2>/dev/null || true
timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x rapture) 2>/dev/null || true
timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x squiz) 2>/dev/null || true
sleep 1
echo "stopped"

# --- rebuild ---
echo "building..."
cd "$REPO"

make -C masque/src/com clean 2>/dev/null >/dev/null
make -C masque/src/com           >/dev/null 2>&1
echo "  com"

make -C masque/src/bind clean 2>/dev/null >/dev/null
make -C masque/src/bind          >/dev/null 2>&1
echo "  bind"

make -C masque/src/face clean 2>/dev/null >/dev/null
make -C masque/src/face          >/dev/null 2>&1
echo "  face"

make -C masque/src/masqued clean 2>/dev/null >/dev/null
make -C masque/src/masqued       >/dev/null 2>&1
echo "  masqued"

make -C masque/src/squiz clean 2>/dev/null >/dev/null
make -C masque/src/squiz         >/dev/null 2>&1
echo "  squiz"

make -C masque/src/polyglot clean 2>/dev/null >/dev/null
make -C masque/src/polyglot      >/dev/null 2>&1
echo "  polyglot"

make -C facades/veneer clean 2>/dev/null >/dev/null
make -C facades/veneer           >/dev/null 2>&1
echo "  veneer"

make -C facades/rapture clean 2>/dev/null >/dev/null
make -C facades/rapture          >/dev/null 2>&1
echo "  rapture"

make -C apps/groucho clean 2>/dev/null >/dev/null
make -C apps/groucho              >/dev/null 2>&1
echo "  groucho"

# --- install libs ---
echo "installing libs..."
cp masque/lib/libmasque-bind.so "$MASQUE_HOME/lib/"
cp masque/lib/libmasque-face.so "$MASQUE_HOME/lib/"
echo "  libs -> $MASQUE_HOME/lib/"

# --- install binaries ---
echo "installing binaries..."
mkdir -p "$BIN_DIR"
cp masque/src/masqued/masqued    "$BIN_DIR/"
cp masque/src/squiz/squiz        "$BIN_DIR/"
cp masque/src/polyglot/polyglot  "$BIN_DIR/"
cp facades/veneer/veneer         "$BIN_DIR/"
cp facades/rapture/rapture       "$BIN_DIR/"
if [ -f apps/groucho/groucho ]; then
    cp apps/groucho/groucho      "$BIN_DIR/"
fi
echo "  bins -> $BIN_DIR/"

# --- clean logs ---
echo "cleaning logs..."
rm -f "$MASQUE_HOME"/log/*.log
rm -f "$REPO"/tests/tmp/veneer-*.log 2>/dev/null || true
rm -f ~/dev/tmp/veneer-*.log 2>/dev/null || true
rm -f ~/dev/tmp/groucho.log 2>/dev/null || true
echo "  logs cleaned"

# --- restart ---
echo "starting masqued..."
systemctl --user import-environment DISPLAY WAYLAND_DISPLAY 2>/dev/null || true
systemctl --user start masqued 2>/dev/null || {
    LD_LIBRARY_PATH="$MASQUE_HOME/lib" setsid "$BIN_DIR/masqued" </dev/null >/dev/null 2>&1 &
    sleep 1
}
sleep 1
if pgrep -u "$(id -u)" -x masqued >/dev/null 2>&1; then
    echo "  masqued running (pid $(pgrep -u "$(id -u)" -x masqued))"
else
    echo "  WARNING: masqued failed to start"
    echo "  check: $MASQUE_HOME/log/masqued.log"
    exit 1
fi

echo "=== done ==="
