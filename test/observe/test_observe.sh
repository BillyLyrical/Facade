#!/bin/sh
# test_observe — multi-viewer OBSERVE (mode 3) against live facaded + hello + veneer
# Requires: facaded running (systemctl --user), hello + veneer installed.
set -e

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TMP="$ROOT/test/observe/tmp"
LOG="$ROOT/test/observe/log"
mkdir -p "$TMP" "$LOG"
: > "$LOG/test_observe.log"

export PATH="$HOME/bin:$PATH"
export FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
export LD_LIBRARY_PATH="$FACADE_HOME/lib:${LD_LIBRARY_PATH:-}"
export DISPLAY="${DISPLAY:-localhost:11.0}"

pass=0
fail=0
ok()  { pass=$((pass+1)); echo "PASS: $1" | tee -a "$LOG/test_observe.log"; }
bad() { fail=$((fail+1)); echo "FAIL: $1" | tee -a "$LOG/test_observe.log"; }

ctl() { timeout 15 facade-ctl; }

# --- ensure an app session ---
SID=$(facade-ctl sessions 2>/dev/null | python3 -c 'import sys,json;d=json.load(sys.stdin);print(d["sessions"][0]["id"] if d.get("count") else "")' 2>/dev/null || true)
if [ -z "$SID" ]; then
	hello >"$TMP/hello.out" 2>&1 &
	sleep 3
	SID=$(facade-ctl sessions 2>/dev/null | python3 -c 'import sys,json;d=json.load(sys.stdin);print(d["sessions"][0]["id"] if d.get("count") else "")' 2>/dev/null || true)
fi
if [ -z "$SID" ]; then
	bad "no session (hello/facaded not up)"
	echo "result: $pass pass, $fail fail"
	exit 1
fi
echo "session=$SID" | tee -a "$LOG/test_observe.log"

# --- observe → tree → release ---
OUT=$(mktemp "$TMP/obs.XXXXXX")
{
	echo "{\"cmd\":\"observe\",\"session\":$SID}"
	echo '{"cmd":"tree"}'
	echo '{"cmd":"state"}'
	echo '{"cmd":"set","var":"message","value":"x"}'
	echo '{"cmd":"release"}'
	echo '{"cmd":"quit"}'
} | ctl >"$OUT" 2>&1 || true

grep -q '"cmd":"observe","session"' "$OUT" && grep -q '"ok":true' "$OUT" \
	&& grep -q '"observing":true' "$OUT" \
	&& ok "observe attaches and reports tree" \
	|| bad "observe failed: $(cat "$OUT")"

grep -q '"cmd":"tree"' "$OUT" && grep -q '"widget":"Window"' "$OUT" \
	&& ok "observe tree dump" \
	|| bad "tree dump missing"

grep -q '"cmd":"set"' "$OUT" && grep -q 'not seated' "$OUT" \
	&& ok "set refused while observing" \
	|| bad "set not refused while observing"

grep -q '"mode":"observe"' "$OUT" \
	&& ok "release detaches observer" \
	|| bad "observer release missing"

# seat must still be up
sleep 1
AFTER=$(facade-ctl sessions)
echo "$AFTER" | grep -q "\"id\":$SID" && echo "$AFTER" | grep -q RUNNING \
	&& ok "seat still RUNNING after observe/release" \
	|| bad "seat not RUNNING after observe: $AFTER"

# dual observers
OUTA=$(mktemp "$TMP/obsA.XXXXXX")
OUTB=$(mktemp "$TMP/obsB.XXXXXX")
{
	echo "{\"cmd\":\"observe\",\"session\":$SID}"
	sleep 3
	echo '{"cmd":"release"}'
	echo '{"cmd":"quit"}'
} | ctl >"$OUTA" 2>&1 &
PA=$!
sleep 1
{
	echo "{\"cmd\":\"observe\",\"session\":$SID}"
	echo '{"cmd":"release"}'
	echo '{"cmd":"quit"}'
} | ctl >"$OUTB" 2>&1
wait $PA 2>/dev/null || true

grep -q '"ok":true' "$OUTA" && grep -q '"ok":true' "$OUTB" \
	&& ok "two concurrent observers" \
	|| bad "dual observe failed A=$(cat "$OUTA") B=$(cat "$OUTB")"

sleep 1
AFTER=$(facade-ctl sessions)
echo "$AFTER" | grep -q RUNNING \
	&& ok "seat RUNNING after dual observe" \
	|| bad "seat not RUNNING after dual: $AFTER"

echo "result: $pass pass, $fail fail" | tee -a "$LOG/test_observe.log"
[ "$fail" -eq 0 ]
