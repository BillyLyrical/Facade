#!/bin/sh
# demo_golden.sh — Facade golden-path demo: facaded + face + acme + ctl + FACE_SWAP
#
# Demonstrates the LLM UI tools story:
#   1. facade-acme registers an app and loads a blueprint  (app-side)
#   2. Broker spawns a face that renders the widget tree   (face-side)
#   3. facade-ctl takes the seat, inspects the tree,
#      drives vars/signals, then releases                  (LLM tool)
#   4. Previous face is restored with updated state        (FACE_SWAP replay)
#
# Usage:
#   tools/demo_golden.sh                # veneer face (default)
#   tools/demo_golden.sh --face flintlock   # FLTK face
#   tools/demo_golden.sh --face mock    # mock_face (headless / CI)
#   tools/demo_golden.sh --timeout 30   # auto-exit after N seconds
#
# Requires: system deps + sibling nng (see INSTALL).
# Temp/logs live under test/golden/ (see AGENTS.md).

set -e
REPO="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO"

FACE_TYPE=veneer
TIMEOUT_S=15
while [ $# -gt 0 ]; do
	case "$1" in
		--face)     FACE_TYPE="${2:-veneer}"; shift 2 ;;
		--timeout)  TIMEOUT_S="${2:-15}"; shift 2 ;;
		-h|--help)  sed -n '2,20p' "$0"; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 1 ;;
	esac
done

export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"
FACED="$REPO/facade/src/broker/facaded"
ACME="$REPO/apps/facade-acme/facade-acme"
CTL="$REPO/faces/facade-ctl/facade-ctl"

for b in "$FACED" "$ACME" "$CTL"; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b (run make first)" >&2; exit 1; }
done

case "$FACE_TYPE" in
	veneer) FACE_BIN="$REPO/faces/veneer/veneer" ;;
	flintlock)  FACE_BIN="$REPO/faces/flintlock/flintlock" ;;
	mock)   FACE_BIN="$REPO/test/lifecycle/mock_face" ;;
	*) echo "unknown face: $FACE_TYPE (use veneer|flintlock|mock)" >&2; exit 1 ;;
esac
[ -x "$FACE_BIN" ] || { echo "ERROR: face binary: $FACE_BIN" >&2; exit 1; }

# ── work dirs ──────────────────────────────────────────────────

WORK="$REPO/test/golden/tmp"
LOGD="$REPO/test/golden/log"
rm -rf "$WORK" "$LOGD"
mkdir -p "$WORK" "$LOGD"

# ── faces database ─────────────────────────────────────────────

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

# ── broker config ──────────────────────────────────────────────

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

# ── blueprint (loaded by acme) ─────────────────────────────────

cat > "$WORK/demo.face" <<'EOF'
Window[
  title("Facade Golden Path")
  width(480)
  height(240)
  Box[
    Title[ text(Var[bind("title") default("waiting for title...")]) ]
    Label[ text(Var[bind("msg") default("waiting for msg...")]) ]
    Button[ text("Greet") onclick("go") ]
  ]
]
EOF

# ── helpers ────────────────────────────────────────────────────

PASS=0
FAIL=0
ok()  { echo "  PASS: $1"; PASS=$((PASS + 1)); }
bad() { echo "  FAIL: $1"; FAIL=$((FAIL + 1)); }
chk() { if [ "$1" = "$2" ]; then ok "$3"; else bad "$3 (want=$1 got=$2)"; fi; }

step() { echo ""; echo "── $1 ──"; }

# ── start facaded ──────────────────────────────────────────────

echo "=== Facade golden-path demo ==="
echo "  face:    $FACE_TYPE ($FACE_BIN)"
echo "  broker:  facaded"
echo "  workdir: $WORK"
echo ""

FACADE_HOME="$WORK" "$FACED" --config "$WORK/config" \
	>"$LOGD/facaded.log" 2>&1 &
FACED_PID=$!
trap 'kill $ACME_PID $FACED_PID 2>/dev/null || true; wait $ACME_PID $FACED_PID 2>/dev/null || true' EXIT
sleep 0.5

if ! kill -0 "$FACED_PID" 2>/dev/null; then
	echo "ERROR: facaded failed to start (see $LOGD/facaded.log)" >&2
	exit 1
fi
ok "facaded running (pid $FACED_PID)"

# ── step 1: acme loads blueprint (kept alive for ctl) ──────────

step "Step 1: facade-acme loads the blueprint"

# acme must stay alive while ctl drives — it owns the app session.
# Pipe commands in; sleep keeps stdin open so acme doesn't QUIT.
# printf %s avoids echo's \n interpretation which splits JSON strings.
BP_JSON=$(python3 -c "import json; print(json.dumps(open('$WORK/demo.face').read()))")
{
	printf '%s\n' "{\"cmd\":\"load\",\"bp\":$BP_JSON}"
	printf '%s\n' '{"cmd":"wait","ms":8000,"until":"surface"}'
	sleep "$TIMEOUT_S"
} | FACADE_HOME="$WORK" "$ACME" --facaded-socket "unix://$WORK/bind.sock" --name golden \
	> "$LOGD/acme.json" 2>"$LOGD/acme.err" &
ACME_PID=$!

# Give acme time to process load + wait (wait takes up to 8s).
for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
	grep -q '"cmd":"wait"' "$LOGD/acme.json" 2>/dev/null && break
	sleep 0.5
done

if grep -q '"surfaces":[1-9]' "$LOGD/acme.json"; then
	ok "acme load + surface ready"
else
	bad "acme load (see $LOGD/acme.json)"
fi

# ── step 2: ctl sessions — face is rendering ───────────────────

step "Step 2: facade-ctl — face is rendering"
SESS_OUT=$(printf '%s\n' '{"cmd":"sessions"}' \
	| FACADE_HOME="$WORK" timeout "$TIMEOUT_S" "$CTL" \
	  --facaded-socket "unix://$WORK/face.sock" \
	  2>"$LOGD/ctl_sessions.err" || true)
echo "$SESS_OUT" > "$LOGD/ctl_sessions.json"
SID=$(printf '%s' "$SESS_OUT" | tail -1 | python3 -c 'import json,sys; d=json.load(sys.stdin); print(d["sessions"][0]["id"] if d.get("count",0)>0 else "")' 2>/dev/null || true)
if [ -n "$SID" ]; then
	ok "session $SID running on $FACE_TYPE"
else
	bad "no session (out: $SESS_OUT)"
fi

# ── step 3: ctl take + drive + release (FACE_SWAP) ─────────────

if [ -z "$SID" ]; then
	step "Step 3: facade-ctl — SKIPPED (no session)"
else

step "Step 3: facade-ctl — take, drive vars/signals, release"

CTL_OUT=$(printf '%s\n' \
	"{\"cmd\":\"take\",\"session\":$SID}" \
	'{"cmd":"tree"}' \
	'{"cmd":"vars"}' \
	'{"cmd":"set","var":"title","value":"driven-by-ctl"}' \
	'{"cmd":"set","var":"msg","value":"hello from the LLM"}' \
	'{"cmd":"signal","name":"go"}' \
	'{"cmd":"wait","ms":300}' \
	'{"cmd":"release"}' \
	| FACADE_HOME="$WORK" timeout "$TIMEOUT_S" "$CTL" \
	  --facaded-socket "unix://$WORK/face.sock" \
	  2>"$LOGD/ctl_drive.err" || true)
echo "$CTL_OUT" > "$LOGD/ctl_drive.json"

if printf '%s' "$CTL_OUT" | grep '"cmd":"take"' | grep -q '"ok":true'; then
	ok "ctl take (seat seized from $FACE_TYPE)"
else
	bad "ctl take (out: $CTL_OUT)"
fi

if printf '%s' "$CTL_OUT" | grep '"cmd":"tree"' | grep -q '"ok":true'; then
	ok "ctl tree (widget tree inspected)"
else
	bad "ctl tree"
fi

if printf '%s' "$CTL_OUT" | grep '"cmd":"set"' | grep -q '"ok":true'; then
	ok "ctl set vars (title, msg)"
else
	bad "ctl set vars"
fi

if printf '%s' "$CTL_OUT" | grep '"cmd":"signal"' | grep -q '"ok":true'; then
	ok "ctl signal (go)"
else
	bad "ctl signal"
fi

if printf '%s' "$CTL_OUT" | grep '"cmd":"release"' | grep -q '"ok":true'; then
	ok "ctl release (seat returned to $FACE_TYPE)"
else
	bad "ctl release"
fi

fi # end SID guard

# ── step 4: verify FACE_SWAP — previous face restored ──────────

step "Step 4: FACE_SWAP — previous face restored with updated state"
SESS2_OUT=$(printf '%s\n' '{"cmd":"sessions"}' \
	| FACADE_HOME="$WORK" timeout "$TIMEOUT_S" "$CTL" \
	  --facaded-socket "unix://$WORK/face.sock" \
	  2>"$LOGD/ctl_sessions2.err" || true)
echo "$SESS2_OUT" > "$LOGD/ctl_sessions2.json"
FACE2=$(printf '%s' "$SESS2_OUT" | tail -1 | python3 -c 'import json,sys; d=json.load(sys.stdin); print(d["sessions"][0]["surfaces"][0]["face"] if d.get("count",0)>0 else "")' 2>/dev/null || true)
STATE2=$(printf '%s' "$SESS2_OUT" | tail -1 | python3 -c 'import json,sys; d=json.load(sys.stdin); print(d["sessions"][0]["surfaces"][0]["state"] if d.get("count",0)>0 else "")' 2>/dev/null || true)
chk "$FACE_TYPE" "$FACE2" "face restored to $FACE_TYPE"

# Surface may be REPLACING (face respawning) — poll for RUNNING.
for _ in 1 2 3 4 5 6 7 8 9 10; do
	STATE2=$(printf '%s' "$SESS2_OUT" | tail -1 | python3 -c 'import json,sys; d=json.load(sys.stdin); print(d["sessions"][0]["surfaces"][0]["state"] if d.get("count",0)>0 else "")' 2>/dev/null || true)
	[ "$STATE2" = "RUNNING" ] && break
	sleep 0.5
	SESS2_OUT=$(printf '%s\n' '{"cmd":"sessions"}' \
		| FACADE_HOME="$WORK" timeout "$TIMEOUT_S" "$CTL" \
		  --facaded-socket "unix://$WORK/face.sock" \
		  2>/dev/null || true)
done
chk "RUNNING" "$STATE2" "surface state RUNNING"

# ── summary ────────────────────────────────────────────────────

echo ""
echo "=== Golden-path result: $PASS passed, $FAIL failed ==="
echo ""
echo "  acme log:   $LOGD/acme.json"
echo "  ctl log:    $LOGD/ctl_drive.json"
echo "  broker log: $LOGD/facaded.log"

exit $([ "$FAIL" -eq 0 ] && echo 0 || echo 1)
