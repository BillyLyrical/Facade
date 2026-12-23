#!/bin/sh
# clean.sh — remove build artifacts and test logs
set -e

REPO="${REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
FACES_EXT="${FACES_EXT:-$REPO/../faces}"
cd "$REPO"

echo "cleaning build artifacts..."
make -C facade/src/com clean 2>/dev/null >/dev/null
make -C facade/src/bind clean 2>/dev/null >/dev/null
make -C facade/src/face clean 2>/dev/null >/dev/null
make -C facade/src/broker clean 2>/dev/null >/dev/null
make -C facade/src/squiz clean 2>/dev/null >/dev/null
make -C facade/src/polyglot clean 2>/dev/null >/dev/null
make -C faces/veneer clean 2>/dev/null >/dev/null
[ -d "$FACES_EXT/rapture" ] && make -C "$FACES_EXT/rapture" clean 2>/dev/null >/dev/null || true
[ -d "$FACES_EXT/cockpit" ] && make -C "$FACES_EXT/cockpit" clean 2>/dev/null >/dev/null || true
[ -d "$FACES_EXT/dandy" ] && make -C "$FACES_EXT/dandy" clean 2>/dev/null >/dev/null || true
make -C apps/groucho clean 2>/dev/null >/dev/null

find . -name "*.o" -delete 2>/dev/null || true
echo "  done"

echo "cleaning test logs..."
rm -f test/tmp/veneer-*.log 2>/dev/null || true
rm -f ~/dev/tmp/veneer-*.log 2>/dev/null || true
rm -f ~/dev/tmp/groucho.log 2>/dev/null || true

FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
rm -f "$FACADE_HOME"/log/*.log 2>/dev/null || true
echo "  done"
