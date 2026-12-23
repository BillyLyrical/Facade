#!/bin/sh
# test_face_swap.sh — veneer ↔ flint swap gate (+ dandy smoke)
#
# Proves the local face-swap path end-to-end: the same CMD_SWITCH_FACE
# visage's Try button sends (switch_face one-shot admin driver) must
# move a live session between renderer faces while the app keeps
# running, session id unchanged. Sequence:
#
#   veneer → flint → veneer → dandy → veneer
#
# Effect is asserted from `facade-ctl sessions` values, not from the
# driver's send status. See plan.md for layering and gotchas.
#
# Usage: ~/bin/suck -T 90 ./test/face_swap/test_face_swap.sh
# Temp/logs under test/face_swap/{tmp,log} (see AGENTS.md).

set -e
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$REPO"

if [ -z "${DISPLAY:-}" ]; then
	echo "ERROR: no DISPLAY — veneer/flint are GUI faces" >&2
	exit 1
fi

export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"
export DANDY_NO_BROWSER=1   # spawned faces inherit env (posix_spawn environ)

FACED="$REPO/facade/src/broker/facaded"
ACME="$REPO/apps/facade-acme/facade-acme"
CTL="$REPO/faces/facade-ctl/facade-ctl"
SWITCH="$REPO/test/face_swap/switch_face"
VEN="$REPO/faces/veneer/veneer"
FLINT="$REPO/faces/flint/flint"
# dandy is out-of-tree (sibling faces/); smoke is optional if absent.
DANDY="${DANDY:-$REPO/../faces/dandy/dandy}"

for b in "$FACED" "$ACME" "$CTL" "$VEN" "$FLINT"; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b (run make first)" >&2; exit 1; }
done
HAVE_DANDY=0
if [ -x "$DANDY" ]; then
	HAVE_DANDY=1
else
	echo "NOTE: dandy not at $DANDY — skipping dandy smoke steps"
fi
[ -x "$SWITCH" ] || make -s -C "$REPO/test/face_swap" \
	|| { echo "ERROR: cannot build switch_face" >&2; exit 1; }

WORK="$REPO/test/face_swap/tmp"
LOGD="$REPO/test/face_swap/log"
rm -rf "$WORK" "$LOGD"
mkdir -p "$WORK" "$LOGD"

# ── faces database: every swap target needs a registered path ────

DB="$WORK/faces.db"
sqlite3 "$DB" <<SQL
CREATE TABLE faces (
  id TEXT PRIMARY KEY, path TEXT NOT NULL, name TEXT,
  capabilities_widget BLOB, capabilities_props BLOB,
  is_default INTEGER DEFAULT 0,
  created_at TEXT DEFAULT (datetime('now'))
);
INSERT INTO faces (id, path, name, is_default)
  VALUES ('veneer', '$VEN', 'veneer', 1);
INSERT INTO faces (id, path, name, is_default)
  VALUES ('flint', '$FLINT', 'flint', 0);
INSERT INTO faces (id, path, name, is_default)
  VALUES ('facade-ctl', '$CTL', 'facade-ctl', 0);
SQL
if [ "$HAVE_DANDY" = 1 ]; then
	sqlite3 "$DB" "INSERT INTO faces (id, path, name, is_default) VALUES ('dandy', '$DANDY', 'dandy', 0);"
fi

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
[prefs]
admin = switch-face
EOF

# ── helpers: observe values, never guess ────────────────────────

PASS=0
FAIL=0
ok()  { echo "  PASS: $1"; PASS=$((PASS + 1)); }
bad() { echo "  FAIL: $1"; FAIL=$((FAIL + 1)); }
step() { echo ""; echo "── $1 ──"; }

# sessions_json — one sessions report (last JSON line only)
sessions_json() {
	printf '%s\n' '{"cmd":"sessions"}' \
		| FACADE_HOME="$WORK" timeout 10 "$CTL" \
		  --facaded-socket "unix://$WORK/face.sock" 2>/dev/null \
		| tail -1 || true
}

# sess <python expr over d> — extract from a sessions JSON on stdin
sess() {
	python3 -c "import json,sys
d = json.load(sys.stdin)
print($1)" 2>/dev/null || true
}

# wait_face <face> <state> — poll until the session settles; echoes JSON
wait_face() {
	_wf_face=$1 _wf_state=$2 _wf_i=0 _wf_json=
	while [ $_wf_i -lt 24 ]; do
		_wf_json=$(sessions_json)
		_wf_f=$(printf '%s' "$_wf_json" | sess 'd["sessions"][0]["surfaces"][0]["face"]')
		_wf_s=$(printf '%s' "$_wf_json" | sess 'd["sessions"][0]["surfaces"][0]["state"]')
		if [ "$_wf_f" = "$_wf_face" ] && [ "$_wf_s" = "$_wf_state" ]; then
			printf '%s\n' "$_wf_json"
			return 0
		fi
		sleep 0.5
		_wf_i=$((_wf_i + 1))
	done
	printf '%s\n' "$_wf_json"
	return 1
}

# app_intact — acme alive and on the same session id (never restarted)
app_intact() {
	kill -0 "$ACME_PID" 2>/dev/null || return 1
	[ "$(sessions_json | sess 'd["sessions"][0]["id"]')" = "$SID" ]
}

# http_status <port> — best-effort GET / for the dandy smoke
http_status() {
	python3 -c "import urllib.request
try:
	print(urllib.request.urlopen('http://127.0.0.1:$1/', timeout=3).status)
except Exception:
	print(0)" 2>/dev/null || echo 0
}

# do_swap <face> — drive CMD_SWITCH_FACE and settle on RUNNING
do_swap() {
	if "$SWITCH" "unix://$WORK/bind.sock" "$1" \
			>>"$LOGD/switch_face.log" 2>&1; then
		ok "switch_face sent ($1)"
	else
		bad "switch_face send ($1 — see $LOGD/switch_face.log)"
	fi
	if JSON=$(wait_face "$1" RUNNING); then
		printf '%s\n' "$JSON" > "$LOGD/sessions_$1.json"
		ok "$1 rendering (RUNNING)"
	else
		printf '%s\n' "$JSON" > "$LOGD/sessions_$1.json"
		bad "$1 did not reach RUNNING (see $LOGD/sessions_$1.json)"
	fi
	if app_intact; then
		ok "app untouched (session $SID, acme alive)"
	else
		bad "app session changed after swap to $1"
	fi
}

# ── start facaded ──────────────────────────────────────────────

echo "=== face-swap gate: veneer ↔ flint (+ dandy smoke) ==="
echo "  workdir: $WORK"

FACADE_HOME="$WORK" "$FACED" --config "$WORK/config" \
	>"$LOGD/facaded.log" 2>&1 &
FACED_PID=$!
# TERM, then KILL after a beat — never wait unbounded on a wedged child.
# suck merges stderr into its pipe: no background job may inherit the
# script's stdout/stderr or the run never EOFs.
cleanup() {
	printf '%s\n' '{"cmd":"quit"}' >&3 2>/dev/null || true
	exec 3>&- 2>/dev/null || true
	kill $ACME_PID $FACED_PID 2>/dev/null || true
	sleep 0.3
	kill -9 $ACME_PID $FACED_PID 2>/dev/null || true
	wait $ACME_PID $FACED_PID 2>/dev/null || true
}
trap cleanup EXIT
sleep 0.5
if ! kill -0 "$FACED_PID" 2>/dev/null; then
	echo "ERROR: facaded failed to start (see $LOGD/facaded.log)" >&2
	exit 1
fi
ok "facaded running (pid $FACED_PID)"

# ── acme: load hello.face and hold the session open ────────────
# The swap gate claims nothing about state — that is T5. The app is
# here to prove swap is face-side only: one session, never restarted.
# acme's stdin is a FIFO this script owns (fd 3): commands in, a quit
# at the end out — no orphaned keep-alive, nothing left on our fds.

step "acme loads hello.face on veneer"

BP="$REPO/apps/hello/hello.face"
[ -f "$BP" ] || { echo "ERROR: missing blueprint: $BP" >&2; exit 1; }
mkfifo "$WORK/acme.in"
FACADE_HOME="$WORK" "$ACME" --facaded-socket "unix://$WORK/bind.sock" --name swap \
	< "$WORK/acme.in" > "$LOGD/acme.json" 2>>"$LOGD/acme.err" &
ACME_PID=$!
sleep 0.2
kill -0 "$ACME_PID" 2>/dev/null \
	|| { echo "ERROR: acme failed to start (see $LOGD/acme.err)" >&2; exit 1; }
exec 3> "$WORK/acme.in"
printf '%s\n' "{\"cmd\":\"load\",\"path\":\"$BP\"}" >&3
# acme's wait always pumps the full window (cmd_wait in facade-acme.c),
# so the reply lands at ms — 3s covers the face spawn race, and the
# poll below has slack over that.
printf '%s\n' '{"cmd":"wait","ms":3000,"until":"surface"}' >&3

if JSON=$(wait_face veneer RUNNING); then
	printf '%s\n' "$JSON" > "$LOGD/sessions_veneer.json"
	SID=$(printf '%s' "$JSON" | sess 'd["sessions"][0]["id"]')
	ok "veneer rendering (RUNNING), session $SID"
else
	SID=$(printf '%s' "$(sessions_json)" | sess 'd["sessions"][0]["id"]')
	bad "veneer did not reach RUNNING (see $LOGD/acme.json)"
fi

for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16; do
	grep -q '"cmd":"wait"' "$LOGD/acme.json" 2>/dev/null && break
	sleep 0.5
done
if grep -q '"cmd":"wait"' "$LOGD/acme.json" 2>/dev/null \
		&& grep '"cmd":"wait"' "$LOGD/acme.json" | grep -q '"surfaces":[1-9]'; then
	ok "acme load + surface ready"
else
	bad "acme load (acme.json follows)"
	sed 's/^/    /' "$LOGD/acme.json" 2>/dev/null || true
fi

# ── the swaps ──────────────────────────────────────────────────

step "swap veneer → flint"
do_swap flint

step "swap flint → veneer"
do_swap veneer

if [ "$HAVE_DANDY" = 1 ]; then
	step "swap veneer → dandy (smoke)"
	do_swap dandy
	PORT=$((8079 + SID))
	CODE=$(http_status "$PORT")
	if [ "$CODE" = "200" ]; then
		ok "dandy serves HTTP 200 on port $PORT"
	else
		bad "dandy HTTP on port $PORT (got $CODE)"
	fi

	step "swap dandy → veneer"
	do_swap veneer
fi

# ── summary ────────────────────────────────────────────────────

echo ""
echo "=== face-swap gate: $PASS passed, $FAIL failed ==="
echo "  log:  $LOGD (facaded.log, acme.json, sessions_*.json, switch_face.log)"
exit $([ "$FAIL" -eq 0 ] && echo 0 || echo 1)
