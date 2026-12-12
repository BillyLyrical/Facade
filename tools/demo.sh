#!/bin/sh
# demo.sh — golden-path demo for Facade (hello under squiz)
#   tools/demo.sh              # build if needed, run hello ~20s or until Quit
#   tools/demo.sh --timeout 30 # seconds before auto-exit (default 20)
#   tools/demo.sh --countdown  # multi-window countdown instead of hello
#
# Requires: system deps + sibling nng (see LETS_GET_STARTED.md).
# Does not need facaded/systemd — squiz is a one-shot broker.

set -e
REPO="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO"

TIMEOUT_S=20
APP=hello
while [ $# -gt 0 ]; do
	case "$1" in
		--timeout) TIMEOUT_S="${2:-20}"; shift 2 ;;
		--countdown) APP=countdown; shift ;;
		-h|--help)
			sed -n '2,10p' "$0"
			exit 0
			;;
		*) echo "unknown option: $1" >&2; exit 1 ;;
	esac
done

# facade/lib is the runtime home for facade + nng libs (make nng stages nng)
export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"

echo "=== Facade golden-path demo ($APP) ==="
echo "repo: $REPO"

# --- ensure nng staged into facade/lib ---
if [ ! -f "$REPO/facade/lib/libnng.so.1" ]; then
	echo "staging nng into facade/lib..."
	make -C "$REPO" nng
fi

# --- ensure core + face + squiz + app ---
need() {
	dir="$1"; bin="$2"
	if [ ! -x "$REPO/$bin" ]; then
		echo "building $bin ..."
		make -C "$REPO/$dir" >/dev/null
	fi
}
need facade/src/com        facade/src/com/libipc.a
need facade/src/bind       facade/src/bind/libfacade-bind.so
need facade/src/face       facade/src/face/libfacade-face.so
need facade/src/squiz      facade/src/squiz/squiz
need faces/veneer          faces/veneer/veneer

if [ "$APP" = "countdown" ]; then
	need apps/countdown apps/countdown/countdown
	BP="$REPO/apps/countdown/countdown.face"
	LOGIC="$REPO/apps/countdown/countdown"
	# countdown reads blueprints from $FACADE_HOME/apps/countdown/
	FH="${FACADE_HOME:-$HOME/.facade}"
	mkdir -p "$FH/apps/countdown"
	cp "$REPO/apps/countdown/countdown.face" "$REPO/apps/countdown/countdown2.face" \
		"$FH/apps/countdown/" 2>/dev/null || true
else
	need apps/hello apps/hello/hello
	BP="$REPO/apps/hello/hello.face"
	LOGIC="$REPO/apps/hello/hello"
fi

SQUIZ="$REPO/facade/src/squiz/squiz"
FACE="$REPO/faces/veneer/veneer"

if [ ! -x "$SQUIZ" ] || [ ! -x "$FACE" ] || [ ! -x "$LOGIC" ]; then
	echo "ERROR: missing binaries (squiz/veneer/$APP)" >&2
	exit 1
fi

echo ""
echo "Running squiz + veneer + $APP for ${TIMEOUT_S}s..."
echo "  window title: Hello World - Facade demo   (or Countdown)"
echo "  try: Greet / Quit   (hello)  or  Start / Toggle View  (countdown)"
echo "  close the window or wait for timeout — clean teardown expected"
echo ""

# squiz needs absolute paths (posix_spawn)
# shellcheck disable=SC2086
timeout "$TIMEOUT_S" "$SQUIZ" \
	-f "$FACE" \
	-b "$BP" \
	-l "$LOGIC" \
	-- --blueprint "$BP" \
	|| true

echo ""
echo "=== demo finished ==="
echo "hello log:  \${FACADE_HOME:-~/.facade}/log/hello.log"
echo "next:       protocol/CALL_FOR_RFCs.md  (help shape Facade-Spec-2026)"
echo "            LETS_GET_STARTED.md        (full install)"
