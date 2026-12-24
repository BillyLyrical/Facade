#!/bin/sh
# run.sh — Demonstrator: stage A (squiz) then stage B (facaded)
#
# Windows on your DISPLAY:
#   stage A  narrator (demonstrator.face + demonstrator.py)
#   stage B  narrator on facaded + countdown + visage
# Click Next to advance; wire-show prints to this terminal.
# Everything runs from the code tree — no install required.
# See apps/demonstrator/script.md (script of record).
#
# Usage:
#   apps/demonstrator/run.sh                # veneer face (default)
#   apps/demonstrator/run.sh --face flintlock   # FLTK face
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
	flintlock)  FACE_BIN="$REPO/faces/flintlock/flintlock" ;;
	*) echo "unknown face: $FACE_TYPE (use veneer|flintlock)" >&2; exit 1 ;;
esac

# Stale binaries die at runtime; make is incremental and cheap.
need() { make -C "$REPO/$1" >/dev/null; }
need facade/src/com
need facade/src/bind
need facade/src/face
need facade/src/squiz
need facade/src/broker
need faces/veneer
need faces/flintlock
need apps/countdown
need apps/visage
need apps/brochure
[ "$FACE_TYPE" = flintlock ] && need faces/flintlock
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

# Opening skin: bluepencil (draft, understated). A6 skin-flick then
# hot-reloads live.css through aqua/bakelite/… — dull → technicolor.
cp "$REPO/faces/veneer/styles/gtk-bluepencil.css" "$FACADE_HOME/live.css"

echo "=== Facade tour (A: squiz → B: facaded) ==="
echo "  face:     $FACE_TYPE"
echo "  home:     $FACADE_HOME"
echo "  narrator: $GUIDE"
echo "  script:   $REPO/apps/demonstrator/script.md"
echo ""

# squiz #1 — narrator. Sets FACADE_BROKER_URI for the guide.
# Phase A open is squiz-only (no facaded). Guide times the open via
# DEMO_OPEN_TIMEOUT_S (default 15s) and fails loud if no surface.
# -s live.css  → A6 skin flick (mtime hot-reload; starts on bluepencil)
# No -i: i18n is a Stage B (facaded/broker-DB) beat, not squiz.
echo "  [run] starting squiz open (no facaded)…"
exec "$SQUIZ" \
	-f "$FACE_BIN" \
	-b "$REPO/apps/demonstrator/demonstrator.face" \
	-l "$GUIDE" \
	-s "$FACADE_HOME/live.css"
