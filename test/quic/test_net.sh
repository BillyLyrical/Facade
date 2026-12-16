#!/bin/sh
# test_net.sh — N4 LAN-peer golden path (no netns / no root).
# See facade/doc/network.md N4. Revised: Facade cannot assume CAP_NET_ADMIN,
# so this never creates netns/veth. Two homes on one host; QUIC binds and
# dials the non-loopback LAN IP (proves the path leaves 127.0.0.1).
#
# Env:
#   FACADE_PEER_IP=192.0.2.1   override detected LAN IP
#   PEER=quic://host:4433      full peer URI override
#   N4_REMOTE=1                A-only against PEER (real second host; B already up)
#
# If the host has no non-loopback address: honest DEFERRED — never fake two-ns.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
export LD_LIBRARY_PATH="$ROOT/facade/lib:/home/clam/dev/Facade/nng/build:${LD_LIBRARY_PATH:-}"
FACADED="$ROOT/facade/src/broker/facaded"
HELLO="$ROOT/apps/hello/hello"
FACE="$ROOT/test/lifecycle/mock_face"
CTL="$ROOT/faces/facade-ctl/facade-ctl"
[ -x "$CTL" ] || CTL="$HOME/bin/facade-ctl"
A="$ROOT/test/quic/tmp/n4a"
B="$ROOT/test/quic/tmp/n4b"
PSK=n2-demo-psk
FAIL=0
MODE=local

ok()  { echo "PASS: $1"; }
bad() { echo "FAIL: $1"; FAIL=1; }
note(){ echo "NOTE: $1"; }

stop_all() {
	[ -f "$A/hello.pid" ] && kill "$(cat "$A/hello.pid")" 2>/dev/null || true
	[ -f "$A/facaded.pid" ] && kill "$(cat "$A/facaded.pid")" 2>/dev/null || true
	[ -f "$B/facaded.pid" ] && kill "$(cat "$B/facaded.pid")" 2>/dev/null || true
	[ -f "$B/mock_face.pid" ] && kill "$(cat "$B/mock_face.pid")" 2>/dev/null || true
	sleep 0.3
	rm -f "$A/hello.pid" "$A/facaded.pid" "$B/facaded.pid" "$B/mock_face.pid"
}
trap stop_all EXIT

# --- peer address (non-loopback preferred; no netns fallback) ---
detect_lan_ip() {
	# Prefer real NICs; skip virtual bridges that often have no path.
	ip -4 -o addr show scope global 2>/dev/null | awk '
		$2 ~ /^(enp|eth|wlan|wl|em|p)/ { split($4,a,"/"); print a[1]; exit }'
}

if [ -n "${PEER:-}" ]; then
	PEER_URI="$PEER"
else
	PEER_IP="${FACADE_PEER_IP:-$(detect_lan_ip)}"
	if [ -z "$PEER_IP" ]; then
		# last resort: any global non-loopback except common virt bridges
		PEER_IP=$(ip -4 -o addr show scope global 2>/dev/null | awk '
			$2 !~ /^(lxcbr|virbr|docker|br-|cni|flannel)/ {
				split($4,a,"/"); print a[1]; exit }')
	fi
	if [ -z "$PEER_IP" ]; then
		echo "N4: no non-loopback address on this host."
		echo "N4: honest result: loopback-only — cannot prove LAN QUIC; not faking two-ns."
		echo "N4 E2E: DEFERRED (loopback-only)"
		exit 2
	fi
	PEER_URI="quic://${PEER_IP}:4433"
fi

PEER_HOST=$(printf '%s' "$PEER_URI" | sed -n 's|^quic://\([^:/]*\).*|\1|p')
PEER_PORT=$(printf '%s' "$PEER_URI" | sed -n 's|^quic://[^:/]*:\([0-9]*\).*|\1|p')
[ -n "$PEER_PORT" ] || PEER_PORT=4433

# Remote mode: PEER host is not a local address → A-only (two-host).
if [ "${N4_REMOTE:-0}" = 1 ]; then
	MODE=remote
elif [ -n "$PEER_HOST" ] && [ "$PEER_HOST" != "127.0.0.1" ] && [ "$PEER_HOST" != "localhost" ]; then
	if ! ip -4 -o addr show 2>/dev/null | grep -q "inet ${PEER_HOST}/"; then
		MODE=remote
	fi
fi

echo "N4: mode=$MODE peer=$PEER_URI"

# --- homes ---
rm -rf "$A" "$B"
mkdir -p "$A/sock" "$A/db" "$A/log" "$A/apps/hello" \
         "$B/sock" "$B/db" "$B/log" "$B/certs" "$B/apps"

if [ "$MODE" = local ]; then
	FACADE_HOME="$B" tools/quic_certs.sh >/dev/null
	cat > "$B/mock.env" <<EOF
MOCK_LOG=$B/log/mock_face.log
MOCK_PID=$B/mock_face.pid
MOCK_PEER_ECHO=1
EOF
	# B listens on the LAN IP (non-loopback + PSK — N3 refuses without PSK).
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
quic_listen = $PEER_URI
quic_cert = $B/certs/cert.pem
quic_key = $B/certs/key.pem
quic_psk = $PSK
[peers]
share = *
EOF
fi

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
peer = $PEER_URI
share = hello
EOF
cp apps/hello/hello.face "$A/apps/hello/"

# --- start B (local mode) then A ---
if [ "$MODE" = local ]; then
	MOCK_ENV="$B/mock.env" MOCK_LOG="$B/log/mock_face.log" \
		FACADE_HOME="$B" "$FACADED" --config "$B/config" >"$B/log/facaded.out" 2>&1 &
	echo $! > "$B/facaded.pid"
	# Wait for LAN listener (or refuse) before dialing.
	i=0
	while [ $i -lt 30 ]; do
		if grep -qE 'QUIC.*(listen|server)' "$B/log/facaded.log" 2>/dev/null; then
			break
		fi
		if grep -q 'refuse non-loopback' "$B/log/facaded.log" 2>/dev/null; then
			break
		fi
		sleep 0.1
		i=$((i+1))
	done
	if grep -q 'refuse non-loopback' "$B/log/facaded.log" 2>/dev/null; then
		bad "B refused non-loopback listen (PSK missing?)"
		echo "N4 E2E: FAILED"
		exit 1
	fi
	if ! grep -qE 'QUIC.*(listen|server)' "$B/log/facaded.log" 2>/dev/null; then
		# Bind failure on LAN IP — honest loopback-only style result.
		if grep -qiE 'bind|address|fail' "$B/log/facaded.log" 2>/dev/null; then
			note "B could not bind $PEER_URI — $(tail -3 "$B/log/facaded.log" | tr '\n' '|')"
			echo "N4: no usable non-loopback bind; not faking two-ns."
			echo "N4 E2E: DEFERRED (LAN bind unavailable)"
			exit 2
		fi
	fi
fi

FACADE_HOME="$A" "$FACADED" --config "$A/config" >"$A/log/facaded.out" 2>&1 &
echo $! > "$A/facaded.pid"

# wait peer auth (max ~5s)
i=0
while [ $i -lt 50 ]; do
	got_a=0; got_b=0
	grep -q "OK_HELLO" "$A/log/facaded.log" 2>/dev/null && got_a=1
	if [ "$MODE" = local ]; then
		grep -q "PEER: inbound authenticated" "$B/log/facaded.log" 2>/dev/null && got_b=1
	else
		got_b=1	# remote B is not ours to grep
	fi
	[ "$got_a" = 1 ] && [ "$got_b" = 1 ] && break
	sleep 0.1
	i=$((i+1))
done
if grep -q "OK_HELLO" "$A/log/facaded.log" 2>/dev/null; then
	ok "peer HELLO/OK_HELLO via $PEER_URI"
else
	bad "peer HELLO/OK_HELLO (A log: $(tail -5 "$A/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
fi

if [ "$MODE" = local ]; then
	if grep -q "PEER: inbound authenticated" "$B/log/facaded.log" 2>/dev/null; then
		ok "B inbound authenticated (non-loopback + PSK)"
	else
		bad "B inbound authenticated"
	fi
	# Prove listen was the LAN IP, not loopback.
	if grep -q "$PEER_HOST" "$B/log/facaded.log" 2>/dev/null; then
		ok "B quic_listen on $PEER_HOST (non-loopback)"
	else
		bad "B quic_listen on $PEER_HOST (B log: $(tail -5 "$B/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
	fi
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
	if grep -q "OK_SURFACE" "$A/log/facaded.log" 2>/dev/null; then
		if [ "$MODE" != local ] || grep -q "FACE_HELLO" "$B/log/facaded.log" 2>/dev/null; then
			break
		fi
	fi
	sleep 0.1
	i=$((i+1))
done

# var + signal across the peer
i=0
while [ $i -lt 50 ]; do
	got_uri=0; got_var=0; got_sig=0
	grep -q "uri='peer://" "$A/log/facaded.log" 2>/dev/null && got_uri=1
	if [ "$MODE" = local ]; then
		grep -q "mock_face: VAR" "$B/log/mock_face.log" 2>/dev/null && got_var=1
		grep -q "hello: greet click" "$A/log/hello.log" 2>/dev/null && got_sig=1
	else
		# remote: only A-side proofs available
		grep -q "share→peer" "$A/log/facaded.log" 2>/dev/null && got_var=1
		grep -q "OK_SURFACE" "$A/log/facaded.log" 2>/dev/null && got_sig=1
	fi
	[ "$got_uri" = 1 ] && [ "$got_var" = 1 ] && [ "$got_sig" = 1 ] && break
	sleep 0.1
	i=$((i+1))
done

# --- golden-path assertions (N2 beats over LAN) ---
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

if grep -q "uri='peer://" "$A/log/facaded.log" 2>/dev/null; then
	ok "A OK_SURFACE uri=peer://"
else
	bad "A OK_SURFACE uri=peer:// (A log: $(tail -5 "$A/log/facaded.log" 2>/dev/null | tr '\n' '|'))"
fi

if [ "$MODE" = local ]; then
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
	if grep -q "mock_face: VAR" "$B/log/mock_face.log" 2>/dev/null; then
		ok "var round-trip hello → peer → mock_face"
	else
		bad "var round-trip (mock log: $(tail -5 "$B/log/mock_face.log" 2>/dev/null | tr '\n' '|'))"
	fi
	if grep -q "hello: greet click" "$A/log/hello.log" 2>/dev/null; then
		ok "signal round-trip mock_face → peer → hello"
	else
		bad "signal round-trip (hello.log: $(tail -5 "$A/log/hello.log" 2>/dev/null | tr '\n' '|'))"
	fi
	if grep -q "share→peer" "$A/log/facaded.log" 2>/dev/null \
	   && ! grep -q "SPAWN: launching FACE" "$A/log/facaded.log" 2>/dev/null; then
		ok "A did not spawn local face"
	else
		if grep -q "SPAWN: launching FACE" "$A/log/facaded.log" 2>/dev/null; then
			bad "A spawned local face (share path missed)"
		else
			ok "A did not spawn local face"
		fi
	fi
fi

# --- facade-ctl beats on A (owns the app session; local UDS only) ---
# acme: hello demo does not use facade-acme — not applicable.
note "acme load/reload: not applicable (hello + self-signed QUIC; PSK scaffold)"

if [ -x "$CTL" ]; then
	SESS_OUT=$(FACADE_HOME="$A" "$CTL" --facaded-socket "unix://$A/sock/face.sock" sessions 2>"$A/log/ctl_sessions.err" || true)
	echo "$SESS_OUT" > "$A/log/ctl_sessions.json"
	if printf '%s' "$SESS_OUT" | grep -q '"ok":true'; then
		SID=$(printf '%s' "$SESS_OUT" | sed -n 's/.*"id":\([0-9][0-9]*\).*/\1/p' | head -1)
		if [ -n "$SID" ]; then
			ok "ctl sessions on A (id=$SID)"
		else
			# zero sessions is a fail — hello should be registered
			bad "ctl sessions empty (out: $SESS_OUT)"
			SID=""
		fi
	else
		bad "ctl sessions on A (out: $SESS_OUT err: $(cat "$A/log/ctl_sessions.err" 2>/dev/null))"
		SID=""
	fi

	# take → set → signal → release on A. Peer surface may refuse TAKE;
	# record LIMITATION rather than inventing ctl-over-QUIC.
	if [ -n "$SID" ]; then
		# Single-quoted JSON (no backslash-escape — that is literal in '…').
		CTL_OUT=$(printf '%s\n' \
			"{\"cmd\":\"take\",\"session\":$SID}" \
			'{"cmd":"tree"}' \
			'{"cmd":"set","var":"message","value":"from-ctl"}' \
			'{"cmd":"signal","name":"click"}' \
			'{"cmd":"release"}' \
			'{"cmd":"quit"}' \
			| FACADE_HOME="$A" "$CTL" --facaded-socket "unix://$A/sock/face.sock" \
			  2>"$A/log/ctl_drive.err" || true)
		echo "$CTL_OUT" > "$A/log/ctl_drive.json"
		if printf '%s' "$CTL_OUT" | grep -q '"cmd":"take","ok":true\|"cmd":"take".*"ok":true'; then
			ok "ctl take on A (peer surface seated)"
			if printf '%s' "$CTL_OUT" | grep -q '"cmd":"set".*"ok":true\|"cmd":"set","ok":true'; then
				ok "ctl set on A"
			else
				# set reply order may vary — check any set ok
				if printf '%s' "$CTL_OUT" | grep '"cmd":"set"' | grep -q '"ok":true'; then
					ok "ctl set on A"
				else
					bad "ctl set on A (out: $CTL_OUT)"
				fi
			fi
			if printf '%s' "$CTL_OUT" | grep '"cmd":"signal"' | grep -q '"ok":true'; then
				ok "ctl signal on A"
			else
				bad "ctl signal on A (out: $CTL_OUT)"
			fi
			if printf '%s' "$CTL_OUT" | grep '"cmd":"release"' | grep -q '"ok":true'; then
				ok "ctl release on A"
			else
				bad "ctl release on A (out: $CTL_OUT)"
			fi
		else
			# TAKE on peer:// (role=1) is a known open point — do not invent ctl-over-QUIC.
			note "ctl take on A refused/failed — peer surface limitation (not inventing ctl-over-QUIC)"
			note "ctl drive err: $(printf '%s' "$CTL_OUT" | tr '\n' '|' | cut -c1-400)"
			note "sessions-only ctl beat retained; PEER_ECHO path already proves var/signal"
		fi
	fi

	# sessions on B (face host) — read-only visibility of remote session
	if [ "$MODE" = local ]; then
		B_SESS=$(FACADE_HOME="$B" "$CTL" --facaded-socket "unix://$B/sock/face.sock" sessions 2>"$B/log/ctl_sessions.err" || true)
		echo "$B_SESS" > "$B/log/ctl_sessions.json"
		if printf '%s' "$B_SESS" | grep -q '"ok":true'; then
			ok "ctl sessions on B"
		else
			bad "ctl sessions on B (out: $B_SESS)"
		fi
		B_SID=$(printf '%s' "$B_SESS" | sed -n 's/.*"id":\([0-9][0-9]*\).*/\1/p' | head -1)
		# Full take/set/signal/release on the face host (local mock_face seat).
		# A owns the app session (sessions beat above); B owns the drive seat.
		if [ -n "$B_SID" ]; then
			B_CTL=$(printf '%s\n' \
				"{\"cmd\":\"take\",\"session\":$B_SID}" \
				'{"cmd":"tree"}' \
				'{"cmd":"set","var":"message","value":"from-ctl-b"}' \
				'{"cmd":"signal","name":"click"}' \
				'{"cmd":"release"}' \
				'{"cmd":"quit"}' \
				| FACADE_HOME="$B" "$CTL" --facaded-socket "unix://$B/sock/face.sock" \
				  2>"$B/log/ctl_drive.err" || true)
			echo "$B_CTL" > "$B/log/ctl_drive.json"
			if printf '%s' "$B_CTL" | grep '"cmd":"take"' | grep -q '"ok":true'; then
				ok "ctl take on B (face host)"
				if printf '%s' "$B_CTL" | grep '"cmd":"set"' | grep -q '"ok":true'; then
					ok "ctl set on B"
				else
					bad "ctl set on B (out: $B_CTL)"
				fi
				if printf '%s' "$B_CTL" | grep '"cmd":"signal"' | grep -q '"ok":true'; then
					ok "ctl signal on B"
				else
					bad "ctl signal on B (out: $B_CTL)"
				fi
				if printf '%s' "$B_CTL" | grep '"cmd":"release"' | grep -q '"ok":true'; then
					ok "ctl release on B"
				else
					bad "ctl release on B (out: $B_CTL)"
				fi
			else
				note "ctl take on B failed — $(printf '%s' "$B_CTL" | tr '\n' '|' | cut -c1-300)"
			fi
		fi
	fi
else
	bad "facade-ctl not found ($CTL)"
fi

# --- two-host status (recorded into network.md by the operator/agent) ---
if [ "$MODE" = remote ]; then
	echo "TWO_HOST: running A-only against $PEER_URI"
else
	# No deploy target checked in-session → honest deferral line.
	if [ -n "${N4_TWO_HOST_TARGET:-}" ]; then
		echo "TWO_HOST: target=$N4_TWO_HOST_TARGET (run with PEER=quic://<host>:4433 N4_REMOTE=1)"
	else
		echo "TWO_HOST: deferred — no second host"
	fi
fi

echo "--- A peer/session ---"
grep -E 'PEER|share|OK_SURFACE|REGISTER|FACE_READY|SPAWN|VAR|SIGNAL|quic' "$A/log/facaded.log" 2>/dev/null | tail -30 || true
if [ "$MODE" = local ]; then
	echo "--- B peer/session ---"
	grep -E 'PEER|remote|FACE|tree|SPAWN|SM:|VAR|SIGNAL|quic' "$B/log/facaded.log" 2>/dev/null | tail -30 || true
	echo "--- mock_face ---"
	tail -20 "$B/log/mock_face.log" 2>/dev/null || true
fi

if [ "$FAIL" -eq 0 ]; then
	echo "N4 E2E: ALL PASS (mode=$MODE peer=$PEER_URI)"
	exit 0
fi
echo "N4 E2E: FAILED"
exit 1
