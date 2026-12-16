#!/bin/sh
# test_auth.sh — N3 deny-by-default auth (see facade/doc/network.md).
# Cases: wrong PSK, unshared session, remote admin refused, non-loopback no PSK.
# Layout matches test_peer.sh: test/quic/tmp/{a,b} homes.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
export LD_LIBRARY_PATH="$ROOT/facade/lib:/home/clam/dev/Facade/nng/build:${LD_LIBRARY_PATH:-}"
FACADED="$ROOT/facade/src/broker/facaded"
HELLO="$ROOT/apps/hello/hello"
FACE="$ROOT/test/lifecycle/mock_face"
A="$ROOT/test/quic/tmp/auth_a"
B="$ROOT/test/quic/tmp/auth_b"
PSK=n2-demo-psk
FAIL=0

ok()  { echo "PASS: $1"; }
bad() { echo "FAIL: $1"; FAIL=1; }

stop_all() {
	[ -f "$A/hello.pid" ] && kill "$(cat "$A/hello.pid")" 2>/dev/null || true
	[ -f "$A/facaded.pid" ] && kill "$(cat "$A/facaded.pid")" 2>/dev/null || true
	[ -f "$B/facaded.pid" ] && kill "$(cat "$B/facaded.pid")" 2>/dev/null || true
	# wait for exit so UDP 4433 frees before next case
	i=0
	while [ $i -lt 20 ]; do
		alive=0
		for f in "$A/hello.pid" "$A/facaded.pid" "$B/facaded.pid"; do
			[ -f "$f" ] || continue
			kill -0 "$(cat "$f")" 2>/dev/null && alive=1
		done
		[ "$alive" = 0 ] && break
		sleep 0.1
		i=$((i+1))
	done
	rm -f "$A/hello.pid" "$A/facaded.pid" "$B/facaded.pid"
}
trap stop_all EXIT

fresh_homes() {
	rm -rf "$A" "$B"
	mkdir -p "$A/sock" "$A/db" "$A/log" "$A/apps/hello" \
	         "$B/sock" "$B/db" "$B/log" "$B/certs" "$B/apps"
	FACADE_HOME="$B" tools/quic_certs.sh >/dev/null
	cat > "$B/mock.env" <<EOF
MOCK_LOG=$B/log/mock_face.log
MOCK_PID=$B/mock_face.pid
EOF
}

start_b() {
	# $1 = psk (empty to omit), $2 = share list, $3 = admin list
	psk="$1"; share="$2"; admin="$3"
	{
		echo "[broker]"
		echo "listen = unix://$B/sock/facaded.sock"
		echo "face_listen = unix://$B/sock/face.sock"
		echo "db_path = $B/db/facade.db"
		echo "blueprint_dir = $B/apps"
		echo "close_grace_ms = 2000"
		echo "prompt_grace_ms = 3000"
		echo "face_kill_ms = 2000"
		echo "[face]"
		echo "default = $FACE"
		echo "[transport]"
		echo "quic_listen = quic://127.0.0.1:4433"
		echo "quic_cert = $B/certs/cert.pem"
		echo "quic_key = $B/certs/key.pem"
		[ -n "$psk" ] && echo "quic_psk = $psk"
		echo "[peers]"
		[ -n "$share" ] && echo "share = $share"
		[ -n "$admin" ] && echo "admin = $admin"
	} > "$B/config"
	MOCK_ENV="$B/mock.env" MOCK_LOG="$B/log/mock_face.log" \
		FACADE_HOME="$B" "$FACADED" --config "$B/config" >"$B/log/facaded.out" 2>&1 &
	echo $! > "$B/facaded.pid"
	# wait until B is listening (or dead)
	i=0
	while [ $i -lt 30 ]; do
		grep -q "QUIC listener started" "$B/log/facaded.log" 2>/dev/null && return 0
		kill -0 "$(cat "$B/facaded.pid")" 2>/dev/null || return 1
		sleep 0.1
		i=$((i+1))
	done
	return 1
}

start_a() {
	# $1 = psk, $2 = share, $3 = peer uri (default 4433)
	psk="$1"; share="$2"; peer="${3:-quic://127.0.0.1:4433}"
	{
		echo "[broker]"
		echo "listen = unix://$A/sock/facaded.sock"
		echo "face_listen = unix://$A/sock/face.sock"
		echo "db_path = $A/db/facade.db"
		echo "blueprint_dir = $A/apps"
		echo "close_grace_ms = 2000"
		echo "prompt_grace_ms = 3000"
		echo "face_kill_ms = 2000"
		echo "[face]"
		echo "default = $FACE"
		echo "[transport]"
		[ -n "$psk" ] && echo "quic_psk = $psk"
		echo "[peers]"
		echo "peer = $peer"
		[ -n "$share" ] && echo "share = $share"
	} > "$A/config"
	cp apps/hello/hello.face "$A/apps/hello/"
	FACADE_HOME="$A" "$FACADED" --config "$A/config" >"$A/log/facaded.out" 2>&1 &
	echo $! > "$A/facaded.pid"
	i=0
	while [ $i -lt 30 ]; do
		[ -S "$A/sock/facaded.sock" ] && return 0
		kill -0 "$(cat "$A/facaded.pid")" 2>/dev/null || return 1
		sleep 0.1
		i=$((i+1))
	done
	return 1
}

wait_grep() {
	file="$1"; pat="$2"; tries="${3:-50}"
	i=0
	while [ "$i" -lt "$tries" ]; do
		grep -q "$pat" "$file" 2>/dev/null && return 0
		sleep 0.1
		i=$((i+1))
	done
	return 1
}

run_hello() {
	FACADE_HOME="$A" "$HELLO" \
		--facaded-socket "unix://$A/sock/facaded.sock" \
		--blueprint "$ROOT/apps/hello/hello.face" \
		>"$A/log/hello.out" 2>&1 &
	echo $! > "$A/hello.pid"
}

# ============================================================
# Case 1: wrong PSK → no inbound auth, no bridge
# ============================================================
echo "=== case 1: wrong PSK ==="
fresh_homes
start_b "$PSK" "*" "" || bad "case1: B failed to start"
start_a "wrong-psk" "hello" || bad "case1: A failed to start"
sleep 0.5

wait_grep "$B/log/facaded.log" "PSK mismatch" 50 || true
if grep -q "PSK mismatch" "$B/log/facaded.log" 2>/dev/null; then
	ok "wrong PSK → PSK mismatch"
else
	bad "wrong PSK → PSK mismatch (B: $(tail -5 "$B/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
fi
if ! grep -q "inbound authenticated" "$B/log/facaded.log" 2>/dev/null; then
	ok "wrong PSK → no inbound authenticated"
else
	bad "wrong PSK → unexpectedly authenticated"
fi

run_hello
sleep 1.5

if ! grep -q "share→peer" "$A/log/facaded.log" 2>/dev/null; then
	ok "wrong PSK → no share→peer on A (authed gate)"
else
	bad "wrong PSK → share→peer still taken"
fi
if ! grep -q "remote session" "$B/log/facaded.log" 2>/dev/null; then
	ok "wrong PSK → no remote session on B"
else
	bad "wrong PSK → remote session on B"
fi
# unauthenticated QUIC frames must not reach face path
if grep -q "unauthenticated handle" "$B/log/facaded.log" 2>/dev/null \
   || ! grep -q "FACE_HELLO" "$B/log/facaded.log" 2>/dev/null; then
	ok "wrong PSK → no face path on B"
else
	bad "wrong PSK → face path hit on B"
fi
stop_all

# ============================================================
# Case 2: unshared app (share list excludes hello)
# ============================================================
echo "=== case 2: unshared session ==="
fresh_homes
start_b "$PSK" "*" "" || bad "case2: B failed to start"
start_a "$PSK" "otherapp" || bad "case2: A failed to start"
# wait for peer auth (matching PSK) so we isolate share filtering
wait_grep "$B/log/facaded.log" "inbound authenticated" 50 || true
run_hello
sleep 1.5

if ! grep -q "share→peer" "$A/log/facaded.log" 2>/dev/null; then
	ok "unshared → no share→peer on A"
else
	bad "unshared → share→peer taken"
fi
if grep -q "SPAWN: launching FACE" "$A/log/facaded.log" 2>/dev/null; then
	ok "unshared → local face spawned on A"
else
	bad "unshared → expected local spawn on A (A: $(tail -12 "$A/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
fi
if ! grep -q "remote session" "$B/log/facaded.log" 2>/dev/null; then
	ok "unshared → no remote session on B"
else
	bad "unshared → remote session on B"
fi
stop_all

# ============================================================
# Case 2b: empty share on B rejects inbound NEW_SURFACE
# ============================================================
echo "=== case 2b: B empty share rejects NEW_SURFACE ==="
fresh_homes
start_b "$PSK" "" "" || bad "case2b: B failed to start"
start_a "$PSK" "*" || bad "case2b: A failed to start"
wait_grep "$B/log/facaded.log" "inbound authenticated" 50 || true
run_hello
# A takes share path (share=*), sends NEW_SURFACE; B must reject
wait_grep "$A/log/facaded.log" "share→peer" 50 || true
sleep 0.5

if grep -q "share→peer" "$A/log/facaded.log" 2>/dev/null; then
	ok "B empty share → A still share→peer (A-side filter)"
else
	bad "B empty share → A share→peer expected with share=* (A: $(tail -12 "$A/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
fi
if grep -q "share list empty" "$B/log/facaded.log" 2>/dev/null; then
	ok "B empty share → NEW_SURFACE rejected"
else
	bad "B empty share → NEW_SURFACE reject log missing (B: $(tail -12 "$B/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
fi
if ! grep -q "remote session" "$B/log/facaded.log" 2>/dev/null; then
	ok "B empty share → no remote session"
else
	bad "B empty share → remote session created"
fi
stop_all

# ============================================================
# Case 3: remote admin refused by default (empty admin list)
# ============================================================
echo "=== case 3: remote admin refused ==="
fresh_homes
start_b "$PSK" "*" "" || bad "case3: B failed to start"

# nng-framed bind client (raw AF_UNIX speaks a different protocol)
make -C "$ROOT/test/quic" admin_probe >/dev/null
"$ROOT/test/quic/admin_probe" "unix://$B/sock/facaded.sock" \
	>"$A/log/admin_probe.out" 2>&1 || true

wait_grep "$B/log/facaded.log" "admin rejected" 30 || true
if grep -q "admin rejected" "$B/log/facaded.log" 2>/dev/null; then
	ok "empty admin list → HELLO admin rejected"
else
	bad "empty admin list → admin rejected missing (B: $(tail -12 "$B/log/facaded.log" 2>/dev/null | tr '\n' '|')) probe=$(cat "$A/log/admin_probe.out" 2>/dev/null | tr '\n' '|')"
fi
if grep -q "admin=0" "$B/log/facaded.log" 2>/dev/null; then
	ok "empty admin list → session admin=0"
else
	bad "empty admin list → admin=0 log missing"
fi
if grep -q "ADMIN: rejected" "$B/log/facaded.log" 2>/dev/null \
   || grep -q "not admin" "$B/log/facaded.log" 2>/dev/null; then
	ok "admin cmd from non-admin rejected"
else
	bad "admin cmd rejection missing (B: $(tail -12 "$B/log/facaded.log" 2>/dev/null | tr '\n' '|')) probe=$(cat "$A/log/admin_probe.out" 2>/dev/null | tr '\n' '|')"
fi
stop_all

# ============================================================
# Case 4: non-loopback quic_listen without PSK → refuse start
# ============================================================
echo "=== case 4: non-loopback listen without PSK ==="
fresh_homes
cat > "$B/config" <<EOF
[broker]
listen = unix://$B/sock/facaded.sock
face_listen = unix://$B/sock/face.sock
db_path = $B/db/facade.db
blueprint_dir = $B/apps
[face]
default = $FACE
[transport]
quic_listen = quic://0.0.0.0:4433
quic_cert = $B/certs/cert.pem
quic_key = $B/certs/key.pem
[peers]
share = *
EOF
FACADE_HOME="$B" "$FACADED" --config "$B/config" >"$B/log/refuse.out" 2>&1 &
REFUSE_PID=$!
# wait for exit (refuse is fast once store opens)
i=0
while [ $i -lt 40 ]; do
	kill -0 "$REFUSE_PID" 2>/dev/null || break
	sleep 0.1
	i=$((i+1))
done
if kill -0 "$REFUSE_PID" 2>/dev/null; then
	bad "non-loopback no-PSK → facaded still running"
	kill "$REFUSE_PID" 2>/dev/null || true
else
	wait "$REFUSE_PID" 2>/dev/null || true
	ok "non-loopback no-PSK → facaded refused start"
fi
if grep -q "without quic_psk" "$B/log/facaded.log" 2>/dev/null \
   || grep -q "without quic_psk" "$B/log/refuse.out" 2>/dev/null; then
	ok "non-loopback no-PSK → refuse log present"
else
	bad "non-loopback no-PSK → refuse log missing ($(cat "$B/log/facaded.log" "$B/log/refuse.out" 2>/dev/null | tr '\n' '|'))"
fi

# control: loopback + no PSK still starts (peer HELLO later denied in peer.c)
cat > "$B/config" <<EOF
[broker]
listen = unix://$B/sock/facaded.sock
face_listen = unix://$B/sock/face.sock
db_path = $B/db/facade.db
blueprint_dir = $B/apps
[face]
default = $FACE
[transport]
quic_listen = quic://127.0.0.1:4433
quic_cert = $B/certs/cert.pem
quic_key = $B/certs/key.pem
[peers]
share = *
EOF
FACADE_HOME="$B" "$FACADED" --config "$B/config" >"$B/log/loop.out" 2>&1 &
LOOP_PID=$!
i=0
while [ $i -lt 30 ]; do
	grep -q "QUIC listener started" "$B/log/facaded.log" 2>/dev/null && break
	kill -0 "$LOOP_PID" 2>/dev/null || break
	sleep 0.1
	i=$((i+1))
done
if kill -0 "$LOOP_PID" 2>/dev/null; then
	ok "loopback no-PSK → listener starts (HELLO still denied)"
	kill "$LOOP_PID" 2>/dev/null || true
else
	bad "loopback no-PSK → should still start ($(cat "$B/log/loop.out" 2>/dev/null | tr '\n' '|'))"
fi

echo "--- auth probe ---"
cat "$A/log/admin_probe.out" 2>/dev/null || true
echo "--- case logs ---"
grep -E 'PEER|QUIC|admin|share|PSK|refuse|SPAWN|remote' "$B/log/facaded.log" 2>/dev/null | tail -30 || true

if [ "$FAIL" -eq 0 ]; then
	echo "N3 AUTH: ALL PASS"
	exit 0
fi
echo "N3 AUTH: FAILED"
exit 1
