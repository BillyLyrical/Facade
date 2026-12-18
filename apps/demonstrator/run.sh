#!/bin/sh
# run.sh — Demonstrator Phase A: dual squiz, no daemon
#
# Two windows on your DISPLAY:
#   1. narrator (demonstrator.face + demonstrator.py as squiz logic)
#   2. countdown (started by the guide on the hands-on beats)
# Click Next to advance; JSON wire show prints to this terminal.
# Everything runs from the code tree — no install, no facaded, no DB.
#
# Usage:
#   apps/demonstrator/run.sh                # veneer face (default)
#   apps/demonstrator/run.sh --face flint   # FLTK face
#
# Requires: system deps + sibling nng (see INSTALL).

set -e
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$REPO"

FACE_TYPE=veneer
while [ $# -gt 0 ]; do
	case "$1" in
		--face)     FACE_TYPE="${2:-veneer}"; shift 2 ;;
		-h|--help)  sed -n '2,14p' "$0"; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 1 ;;
	esac
done

[ -n "$DISPLAY" ] || { echo "ERROR: DISPLAY is not set — the tour shows real windows" >&2; exit 1; }

export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"
export FACADE_HOME="$REPO/test/demonstrator/tmp"
LOGD="$REPO/test/demonstrator/log"

case "$FACE_TYPE" in
	veneer) FACE_BIN="$REPO/faces/veneer/veneer" ;;
	flint)  FACE_BIN="$REPO/faces/flint/flint" ;;
	*) echo "unknown face: $FACE_TYPE (use veneer|flint)" >&2; exit 1 ;;
esac

# Stale binaries die at runtime; make is incremental and cheap.
need() { make -C "$REPO/$1" >/dev/null; }
need facade/src/com
need facade/src/bind
need facade/src/face
need facade/src/squiz
need faces/veneer
need apps/countdown
[ "$FACE_TYPE" = flint ] && need faces/flint
need bindings/python

SQUIZ="$REPO/facade/src/squiz/squiz"
GUIDE="$REPO/apps/demonstrator/demonstrator.py"
COUNTDOWN="$REPO/apps/countdown/countdown"
for b in "$SQUIZ" "$FACE_BIN" "$COUNTDOWN"; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b" >&2; exit 1; }
done
[ -x "$GUIDE" ] || { echo "ERROR: $GUIDE is not executable (chmod +x)" >&2; exit 1; }
ls "$REPO"/bindings/python/_facade_bind*.so >/dev/null 2>&1 || \
	{ echo "ERROR: python binding not built (make -C bindings/python)" >&2; exit 1; }

rm -rf "$FACADE_HOME" "$LOGD"
mkdir -p "$FACADE_HOME/apps/countdown" "$FACADE_HOME/log" "$LOGD"
# countdown reads blueprints from $FACADE_HOME/apps/countdown/
cp "$REPO/apps/countdown/countdown.face" "$REPO/apps/countdown/countdown2.face" \
	"$FACADE_HOME/apps/countdown/"

echo "=== Facade tour (Phase A: dual squiz) ==="
echo "  face:     $FACE_TYPE"
echo "  home:     $FACADE_HOME"
echo "  narrator: $GUIDE"
echo ""

# squiz #1 — narrator. It sets FACADE_BROKER_URI for the guide and
# renders demonstrator.face. The guide may spawn squiz #2 (countdown).
exec "$SQUIZ" \
	-f "$FACE_BIN" \
	-b "$REPO/apps/demonstrator/demonstrator.face" \
	-l "$GUIDE"
