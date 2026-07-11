#!/bin/sh
# clean.sh — remove build artifacts and test logs
set -e

REPO="${REPO:-$HOME/dev/Masque}"
cd "$REPO"

echo "cleaning build artifacts..."
make -C masque/src/com clean 2>/dev/null >/dev/null
make -C masque/src/bind clean 2>/dev/null >/dev/null
make -C masque/src/face clean 2>/dev/null >/dev/null
make -C masque/src/masqued clean 2>/dev/null >/dev/null
make -C masque/src/squiz clean 2>/dev/null >/dev/null
make -C masque/src/polyglot clean 2>/dev/null >/dev/null
make -C facades/veneer clean 2>/dev/null >/dev/null
make -C facades/rapture clean 2>/dev/null >/dev/null
make -C apps/groucho clean 2>/dev/null >/dev/null

find . -name "*.o" -delete 2>/dev/null || true
echo "  done"

echo "cleaning test logs..."
rm -f tests/tmp/veneer-*.log 2>/dev/null || true
rm -f ~/dev/tmp/veneer-*.log 2>/dev/null || true
rm -f ~/dev/tmp/groucho.log 2>/dev/null || true

MASQUE_HOME="${MASQUE_HOME:-$HOME/.masque}"
rm -f "$MASQUE_HOME"/log/*.log 2>/dev/null || true
echo "  done"
