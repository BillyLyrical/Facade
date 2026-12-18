#!/bin/sh
# run.sh — Demonstrator sandbox: facaded + faces + the tour guide
#
# The tour window appears on your DISPLAY. Click Next to advance scenes;
# the JSON traffic is echoed to this terminal. Everything runs from the
# code tree — no install, sandbox FACADE_HOME under test/demonstrator/tmp.
#
# Usage:
#   apps/demonstrator/run.sh                # veneer face (default)
#   apps/demonstrator/run.sh --face flint   # FLTK face
#
# Requires: system deps + sibling nng (see INSTALL).

set -e
REPO="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO"

FACE_TYPE=veneer
while [ $# -gt 0 ]; do
	case "$1" in
		--face)     FACE_TYPE="${2:-veneer}"; shift 2 ;;
		-h|--help)  sed -n '2,15p' "$0"; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 1 ;;
	esac
done

[ -n "$DISPLAY" ] || { echo "ERROR: DISPLAY is not set — the tour shows real windows" >&2; exit 1; }

export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"
FACED="$REPO/facade/src/broker/facaded"
case "$FACE_TYPE" in
	veneer) FACE_BIN="$REPO/faces/veneer/veneer" ;;
	flint)  FACE_BIN="$REPO/faces/flint/flint" ;;
	*) echo "unknown face: $FACE_TYPE (use veneer|flint)" >&2; exit 1 ;;
esac
CTL="$REPO/faces/facade-ctl/facade-ctl"

for b in "$FACED" "$FACE_BIN" "$CTL"; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b (run make first)" >&2; exit 1; }
done
ls "$REPO"/bindings/python/_facade_bind*.so >/dev/null 2>&1 || \
	{ echo "ERROR: python binding not built (make -C bindings/python)" >&2; exit 1; }

WORK="$REPO/test/demonstrator/tmp"
LOGD="$REPO/test/demonstrator/log"
rm -rf "$WORK" "$LOGD"
mkdir -p "$WORK" "$LOGD"

DB="$WORK/faces.db"
sqlite3 "$DB" <<SQL
CREATE TABLE faces (
  id TEXT PRIMARY KEY, path TEXT NOT NULL, name TEXT,
  capabilities_widget BLOB, capabilities_props BLOB,
  is_default INTEGER DEFAULT 0,
  created_at TEXT DEFAULT (datetime('now'))
);
INSERT INTO faces (id, path, name, is_default)
  VALUES ('$FACE_TYPE', '$FACE_BIN', '$FACE_TYPE', 1);
INSERT INTO faces (id, path, name, is_default)
  VALUES ('facade-ctl', '$CTL', 'facade-ctl', 0);
SQL

cat > "$WORK/config" <<EOF
[broker]
listen = unix://$WORK/bind.sock
face_listen = unix://$WORK/face.sock
db_path = $DB
close_grace_ms = 1000
prompt_grace_ms = 3000
face_kill_ms = 1500
[face]
default = $FACE_TYPE
EOF

echo "=== Facade tour ==="
echo "  face:    $FACE_TYPE"
echo "  workdir: $WORK"
echo ""

FACADE_HOME="$WORK" "$FACED" --config "$WORK/config" \
	>"$LOGD/facaded.log" 2>&1 &
FACED_PID=$!
trap 'kill $FACED_PID 2>/dev/null || true; wait $FACED_PID 2>/dev/null || true' EXIT
sleep 0.5
kill -0 "$FACED_PID" 2>/dev/null || { echo "ERROR: facaded failed (see $LOGD/facaded.log)" >&2; exit 1; }

FACADE_HOME="$WORK" python3 "$REPO/apps/demonstrator/demonstrator.py"
