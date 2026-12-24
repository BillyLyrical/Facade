#!/bin/sh
# test_face_vars.sh — Phase 4 no-blank-vars countdown golden-path gate (T5)
#
# Proves countdown values survive take/release, veneer <-> flintlock
# CMD_SWITCH_FACE swaps, and multi-window toggle reload, both stopped
# (frozen non-default values) and running (advancing count).
#
# Usage: ~/bin/suck -T 120 ./test/face_vars/test_face_vars.sh
# Temp/logs under test/face_vars/{tmp,log} (see AGENTS.md).

set -e
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$REPO"

if [ -z "${DISPLAY:-}" ]; then
	echo "ERROR: no DISPLAY — veneer/flintlock are GUI faces" >&2
	exit 1
fi

for b in \
	facade/src/broker/facaded \
	faces/facade-ctl/facade-ctl \
	apps/countdown/countdown \
	faces/veneer/veneer \
	faces/flintlock/flintlock; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b (run make first)" >&2; exit 1; }
done

if [ ! -x test/face_swap/switch_face ]; then
	make -s -C test/face_swap \
		|| { echo "ERROR: cannot build test/face_swap/switch_face" >&2; exit 1; }
fi

exec python3 "$REPO/test/face_vars/test_face_vars.py"
