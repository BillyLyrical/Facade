#!/bin/sh
# test_peer.sh — N2 two-broker peer e2e (see facade/doc/network.md).
# A dials B over QUIC; hello on A; mock_face should spawn on B.
# Layout: test/quic/tmp/{a,b} homes; logs under each home's log/.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
export LD_LIBRARY_PATH="$ROOT/facade/lib:/home/clam/dev/Facade/nng/build:${LD_LIBRARY_PATH:-}"
FACADED="$ROOT/facade/src/broker/facaded"
HELLO="$ROOT/apps/hello/hello"
FACE="$ROOT/test/lifecycle/mock_face"
A="$ROOT/test/quic/tmp/a"
B="$ROOT/test/quic/tmp/b"
PSK=n2-demo-psk
FAIL=0

ok()  { echo "PASS: $1"; }
bad() { echo "FAIL: $1"; FAIL=1; }

stop_all() {
	[ -f "$A/hello.pid" ] && kill "$(cat "$A/hello.pid")" 2>/dev/null || true
	[ -f "$A/facaded.pid" ] && kill "$(cat "$A/facaded.pid")" 2>/dev/null || true
	[ -f "$B/facaded.pid" ] && kill "$(cat "$B/facaded.pid")" 2>/dev/null || true
	sleep 0.3
	rm -f "$A/hello.pid" "$A/facaded.pid" "$B/facaded.pid"
}
trap stop_all EXIT

# --- homes ---
rm -rf "$A" "$B"
mkdir -p "$A/sock" "$A/db" "$A/log" "$A/apps/hello" \
         "$B/sock" "$B/db" "$B/log" "$B/certs" "$B/apps"
FACADE_HOME="$B" tools/quic_certs.sh >/dev/null
cat > "$B/mock.env" <<EOF
MOCK_LOG=$B/log/mock_face.log
MOCK_PID=$B/mock_face.pid
MOCK_PEER_ECHO=1
EOF
cat > "$B/config" <<EOF
[broker]
listen = unix://$B/sock/facaded.sock
face_listen = unix://$B/sock/face.sock
db_path = $B/db/facade.db
blueprint_dir = $B/apps
close_grace_ms = 2000
prompt_grace_ms = 3000
face_kill_ms = 2000
[face]
default = $FACE
[transport]
quic_listen = quic://127.0.0.1:4433
quic_cert = $B/certs/cert.pem
quic_key = $B/certs/key.pem
quic_psk = $PSK
[peers]
share = *
EOF
cat > "$A/config" <<EOF
[broker]
listen = unix://$A/sock/facaded.sock
face_listen = unix://$A/sock/face.sock
db_path = $A/db/facade.db
blueprint_dir = $A/apps
close_grace_ms = 2000
prompt_grace_ms = 3000
face_kill_ms = 2000
[face]
default = $FACE
[transport]
quic_psk = $PSK
[peers]
peer = quic://127.0.0.1:4433
share = hello
EOF
cp apps/hello/hello.face "$A/apps/hello/"

# --- start B then A ---
MOCK_ENV="$B/mock.env" MOCK_LOG="$B/log/mock_face.log" \
	FACADE_HOME="$B" "$FACADED" --config "$B/config" >"$B/log/facaded.out" 2>&1 &
echo $! > "$B/facaded.pid"
sleep 0.6

FACADE_HOME="$A" "$FACADED" --config "$A/config" >"$A/log/facaded.out" 2>&1 &
echo $! > "$A/facaded.pid"

# wait peer auth (max ~5s)
i=0
while [ $i -lt 50 ]; do
	if grep -q "PEER: inbound authenticated" "$B/log/facaded.log" 2>/dev/null \
	   && grep -q "OK_HELLO" "$A/log/facaded.log" 2>/dev/null; then
		break
	fi
	sleep 0.1
	i=$((i+1))
done
if grep -q "OK_HELLO" "$A/log/facaded.log" 2>/dev/null; then
	ok "peer HELLO/OK_HELLO"
else
	bad "peer HELLO/OK_HELLO (A log: $(tail -5 "$A/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
fi

# --- hello on A ---
FACADE_HOME="$A" "$HELLO" \
	--facaded-socket "unix://$A/sock/facaded.sock" \
	--blueprint "$ROOT/apps/hello/hello.face" \
	>"$A/log/hello.out" 2>&1 &
echo $! > "$A/hello.pid"

# wait for OK_SURFACE / face on B (max ~8s)
i=0
while [ $i -lt 80 ]; do
	if grep -q "OK_SURFACE" "$A/log/facaded.log" 2>/dev/null \
	   && grep -q "FACE_HELLO" "$B/log/facaded.log" 2>/dev/null; then
		break
	fi
	sleep 0.1
	i=$((i+1))
done

# Wait for hello to see OK_SURFACE (SM logs uri=peer:// in A facaded.log).
# Also wait for var+signal to cross the peer (hello push → mock on_var;
# mock PEER_ECHO greet → hello on_signal).
i=0
while [ $i -lt 50 ]; do
	got_uri=0; got_var=0; got_sig=0
	grep -q "uri='peer://" "$A/log/facaded.log" 2>/dev/null && got_uri=1
	grep -q "mock_face: VAR" "$B/log/mock_face.log" 2>/dev/null && got_var=1
	grep -q "hello: greet click" "$A/log/hello.log" 2>/dev/null && got_sig=1
	[ "$got_uri" = 1 ] && [ "$got_var" = 1 ] && [ "$got_sig" = 1 ] && break
	sleep 0.1
	i=$((i+1))
done

# --- assertions ---
if grep -q "share→peer" "$A/log/facaded.log" 2>/dev/null; then
	ok "A share→peer (role=1)"
else
	bad "A share→peer"
fi

if grep -q "OK_SURFACE" "$A/log/facaded.log" 2>/dev/null; then
	ok "A OK_SURFACE"
else
	bad "A OK_SURFACE"
fi

# bind.so has its own log state — bind: OK_SURFACE never reaches hello.log.
# Assert the broker-side proof instead: SM carries uri=peer:// (stub face_uri).
if grep -q "uri='peer://" "$A/log/facaded.log" 2>/dev/null; then
	ok "A OK_SURFACE uri=peer://"
else
	bad "A OK_SURFACE uri=peer:// (A log: $(tail -5 "$A/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
fi

if grep -q "remote session" "$B/log/facaded.log" 2>/dev/null; then
	ok "B remote session (role=2)"
else
	bad "B remote session"
fi

if grep -q "delivered peer tree" "$B/log/facaded.log" 2>/dev/null; then
	ok "B delivered peer tree to face"
else
	bad "B delivered peer tree"
fi

if grep -q "FACE_HELLO" "$B/log/facaded.log" 2>/dev/null; then
	ok "B FACE_HELLO (local mock_face)"
else
	bad "B FACE_HELLO"
fi

if grep -q "FACE_READY" "$B/log/facaded.log" 2>/dev/null \
   || grep -q "→ peer (remote app)" "$B/log/facaded.log" 2>/dev/null; then
	ok "B FACE_READY → peer"
else
	bad "B FACE_READY → peer"
fi

# var: hello push_message → peer → B mock_face on_var (tree binds "message")
if grep -q "mock_face: VAR" "$B/log/mock_face.log" 2>/dev/null; then
	ok "var round-trip hello → peer → mock_face"
else
	bad "var round-trip (mock log: $(tail -5 "$B/log/mock_face.log" 2>/dev/null | tr '\n' '|'))"
fi

# signal: mock_face PEER_ECHO greet → peer → hello on_signal
if grep -q "hello: greet click" "$A/log/hello.log" 2>/dev/null; then
	ok "signal round-trip mock_face → peer → hello"
else
	bad "signal round-trip (hello.log: $(tail -5 "$A/log/hello.log" 2>/dev/null | tr '\n' '|'))"
fi

# local face must NOT spawn on A when peer is up
if grep -q "share→peer" "$A/log/facaded.log" 2>/dev/null \
   && ! grep -q "SPAWN: launching FACE" "$A/log/facaded.log" 2>/dev/null; then
	ok "A did not spawn local face"
else
	# spawn log only if role=0 path taken
	if grep -q "SPAWN: launching FACE" "$A/log/facaded.log" 2>/dev/null; then
		bad "A spawned local face (share path missed)"
	else
		ok "A did not spawn local face"
	fi
fi

echo "--- A hello ---"
grep -E 'OK_SURFACE|uri=|greet|message|push' "$A/log/hello.log" 2>/dev/null | tail -20 || true
echo "--- A peer/session ---"
grep -E 'PEER|share|OK_SURFACE|REGISTER|FACE_READY|SPAWN|VAR|SIGNAL' "$A/log/facaded.log" | tail -30 || true
echo "--- B peer/session ---"
grep -E 'PEER|remote|FACE|tree|SPAWN|SM:|VAR|SIGNAL' "$B/log/facaded.log" | tail -30 || true
echo "--- mock_face ---"
tail -30 "$B/log/mock_face.log" 2>/dev/null || true

if [ "$FAIL" -eq 0 ]; then
	echo "N2 E2E: ALL PASS"
	exit 0
fi
echo "N2 E2E: FAILED"
exit 1
