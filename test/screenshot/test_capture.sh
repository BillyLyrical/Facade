#!/bin/sh
# test_capture.sh — acme ↔ veneer screenshot capture gate
#
# Verifies the LLM look-loop read side: facade-acme {"cmd":"screenshot"}
# must return a real PNG rendered by veneer (CMD_CAPTURE_REQUEST 0x26 /
# CMD_CAPTURE_IMAGE 0x27 path). Result decides the demo tour's close copy.
#
# Usage: tools/suck -T 60 ./test/screenshot/test_capture.sh
# Temp/logs under test/screenshot/{tmp,log} (see AGENTS.md).

set -e
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$REPO"

export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"
FACED="$REPO/facade/src/broker/facaded"
ACME="$REPO/apps/facade-acme/facade-acme"
CTL="$REPO/faces/facade-ctl/facade-ctl"
FACE_BIN="$REPO/faces/veneer/veneer"

for b in "$FACED" "$ACME" "$CTL" "$FACE_BIN"; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b (run make first)" >&2; exit 1; }
done

WORK="$REPO/test/screenshot/tmp"
LOGD="$REPO/test/screenshot/log"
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
  VALUES ('veneer', '$FACE_BIN', 'veneer', 1);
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
default = veneer
EOF

PASS=0
FAIL=0
ok()  { echo "  PASS: $1"; PASS=$((PASS + 1)); }
bad() { echo "  FAIL: $1"; FAIL=$((FAIL + 1)); }

echo "=== acme ↔ veneer screenshot capture gate ==="

FACADE_HOME="$WORK" "$FACED" --config "$WORK/config" \
	>"$LOGD/facaded.log" 2>&1 &
FACED_PID=$!
trap 'kill $ACME_PID $FACED_PID 2>/dev/null || true; wait $ACME_PID $FACED_PID 2>/dev/null || true' EXIT
sleep 0.5
kill -0 "$FACED_PID" 2>/dev/null || { echo "ERROR: facaded failed (see $LOGD/facaded.log)" >&2; exit 1; }
ok "facaded running"

# Use the hello app's known-good blueprint (renders on veneer as-is).
BP="$REPO/apps/hello/hello.face"
[ -f "$BP" ] || { echo "ERROR: missing blueprint: $BP" >&2; exit 1; }

# acme: load → wait surface → set vars → screenshot → quit.
# printf %s avoids echo's \n interpretation inside JSON strings.
PNG="$WORK/capture.png"
{
	printf '%s\n' "{\"cmd\":\"load\",\"path\":\"$BP\"}"
	printf '%s\n' '{"cmd":"wait","ms":8000,"until":"surface"}'
	printf '%s\n' '{"cmd":"set","var":"message","value":"screenshot works"}'
	printf '%s\n' "{\"cmd\":\"screenshot\",\"path\":\"$PNG\"}"
	printf '%s\n' '{"cmd":"quit"}'
} | FACADE_HOME="$WORK" "$ACME" --facaded-socket "unix://$WORK/bind.sock" --name capture \
	> "$LOGD/acme.json" 2>"$LOGD/acme.err"

if grep -q '"cmd":"screenshot"' "$LOGD/acme.json" && grep '"cmd":"screenshot"' "$LOGD/acme.json" | grep -q '"ok":true'; then
	ok "acme screenshot reply ok"
else
	bad "acme screenshot (see $LOGD/acme.json)"
fi

BYTES=$(grep '"cmd":"screenshot"' "$LOGD/acme.json" | tail -1 \
	| python3 -c 'import json,sys; print(json.load(sys.stdin).get("bytes",0))' 2>/dev/null || echo 0)
if [ -s "$PNG" ] && [ "$BYTES" -gt 0 ] 2>/dev/null; then
	ok "PNG written ($BYTES bytes)"
else
	bad "PNG missing/empty (bytes=$BYTES)"
fi

if [ -s "$PNG" ] && file "$PNG" | grep -q 'PNG image data'; then
	ok "file(1) says PNG ($(file -b "$PNG" | cut -d, -f1))"
else
	bad "file(1) does not recognize PNG"
fi

echo ""
echo "=== capture gate: $PASS passed, $FAIL failed ==="
[ -s "$PNG" ] && echo "  png:  $PNG"
echo "  log:  $LOGD/acme.json"
exit $([ "$FAIL" -eq 0 ] && echo 0 || echo 1)
