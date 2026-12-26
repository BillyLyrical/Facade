#!/bin/sh
# clean.sh — remove build artifacts and test logs
set -e

REPO="${REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
FACES_EXT="${FACES_EXT:-$REPO/../faces}"
cd "$REPO"

echo "cleaning build artifacts..."
make -C facade/src/log clean 2>/dev/null >/dev/null || true
make -C facade/src/com clean 2>/dev/null >/dev/null || true
make -C facade/src/bind clean 2>/dev/null >/dev/null || true
make -C facade/src/face clean 2>/dev/null >/dev/null || true
make -C facade/src/broker clean 2>/dev/null >/dev/null || true
make -C facade/src/squiz clean 2>/dev/null >/dev/null || true
make -C facade/src/polyglot clean 2>/dev/null >/dev/null || true
make -C faces/veneer clean 2>/dev/null >/dev/null || true
make -C faces/flintlock clean 2>/dev/null >/dev/null || true
make -C faces/facade-ctl clean 2>/dev/null >/dev/null || true
[ -d "$FACES_EXT/rapture" ] && make -C "$FACES_EXT/rapture" clean 2>/dev/null >/dev/null || true
[ -d "$FACES_EXT/cockpit" ] && make -C "$FACES_EXT/cockpit" clean 2>/dev/null >/dev/null || true
[ -d faces/dandy ] && make -C faces/dandy clean 2>/dev/null >/dev/null || true
[ -d faces/trinket ] && make -C faces/trinket clean 2>/dev/null >/dev/null || true
make -C apps/groucho clean 2>/dev/null >/dev/null || true
make -C apps/hello clean 2>/dev/null >/dev/null || true
make -C apps/countdown clean 2>/dev/null >/dev/null || true
make -C apps/visage clean 2>/dev/null >/dev/null || true
make -C apps/fonzie clean 2>/dev/null >/dev/null || true
make -C apps/facade-wiz clean 2>/dev/null >/dev/null || true
make -C apps/facade-acme clean 2>/dev/null >/dev/null || true
make -C tools clean 2>/dev/null >/dev/null || true

find . -name "*.o" -delete 2>/dev/null || true
echo "  done"

echo "cleaning test logs..."
FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
rm -f "$FACADE_HOME"/log/*.log 2>/dev/null || true
echo "  done"
