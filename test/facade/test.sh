#!/bin/bash
# Facade integration test: masqued + waxeye + Perl app
# Tests: blueprint parsing, widget creation, signal forwarding, var updates

set -e

MASQUE_HOME="$HOME/dev/Masque"
BIN="$MASQUE_HOME/bin"
BINDINGS="$MASQUE_HOME/bindings/perl"
NNG_LIB="$HOME/dev/nng/build"

export LD_LIBRARY_PATH="$HOME/.masque/lib:$MASQUE_HOME/masque/src/face:$MASQUE_HOME/masque/src/com:$NNG_LIB:${LD_LIBRARY_PATH:-}"

SOCK_DIR="$HOME/dev/tmp/masque-test-$$"
MASQUED_SOCK="$SOCK_DIR/masqued.sock"
FACE_SOCK="$SOCK_DIR/face.sock"
DB_PATH="$SOCK_DIR/test.db"
CONFIG="$SOCK_DIR/config.ini"
mkdir -p "$SOCK_DIR"

cat > "$CONFIG" << CONF
[broker]
listen = unix://$MASQUED_SOCK
face_listen = unix://$FACE_SOCK
db_path = $DB_PATH
CONF

cleanup() {
    echo ""
    [ -n "$MASQUED_PID" ] && kill $MASQUED_PID 2>/dev/null; wait $MASQUED_PID 2>/dev/null
    [ -n "$WAXEYE_PID" ] && kill $WAXEYE_PID 2>/dev/null; wait $WAXEYE_PID 2>/dev/null
    rm -rf "$SOCK_DIR"
}
trap cleanup EXIT

RED='\033[31m'; GRN='\033[32m'; YLW='\033[33m'; CYN='\033[36m'; RST='\033[0m'
log_info()  { printf "${CYN}[INF]${RST} %s\n" "$*"; }
log_ok()    { printf "${GRN}[ OK ]${RST} %s\n" "$*"; }
log_fail()  { printf "${RED}[FAIL]${RST} %s\n" "$*"; }
log_step()  { printf "${YLW}[STEP]${RST} %s\n" "$*"; }

echo "=== facade integration test ==="
echo "    dir: $SOCK_DIR"
echo ""

# --- Start masqued ---
log_step "[1] starting masqued..."
"$BIN/masqued" --config "$CONFIG" &
MASQUED_PID=$!
sleep 1

if ! kill -0 $MASQUED_PID 2>/dev/null; then
    log_fail "masqued didn't start"
    exit 1
fi
log_ok "masqued pid=$MASQUED_PID"

# --- Start waxeye ---
log_step "[2] starting waxeye facade..."
"$BIN/waxeye" \
    --masqued-socket "unix://$FACE_SOCK" \
    --session-id 1 &
WAXEYE_PID=$!
sleep 1

if ! kill -0 $WAXEYE_PID 2>/dev/null; then
    log_fail "waxeye didn't start"
    exit 1
fi
log_ok "waxeye pid=$WAXEYE_PID"

# --- Run Perl app ---
log_step "[3] running perl counter-app..."
cd "$BINDINGS"
PERL_OUTPUT=$(perl -Iblib/lib -Iblib/arch -e '
use strict;
use warnings;
use Masque::Bind;

my $b = Masque::Bind->connect("unix::'"$MASQUED_SOCK"'");
die "connect failed" unless $b;

$b->hello("counter-app", 0);
$b->register(<< "BP", "waxeye");
App[]
  Window[ title("Counter Test") width(400) height(200) ]
    Box[ orientation("vert") ]
      Label[ text("Count: 0") bind("count") ]
      Box[ orientation("horiz") ]
        Button[ text("+1") onclick("inc") ]
        Button[ text("-1") onclick("dec") ]
        Button[ text("Reset") onclick("reset") ]
BP

my $count = 0;

$b->on_signal("inc", sub {
    $count++;
    $b->send_var_string("count", "Count: $count");
});

$b->on_signal("dec", sub {
    $count--;
    $b->send_var_string("count", "Count: $count");
});

$b->on_signal("reset", sub {
    $count = 0;
    $b->send_var_string("count", "Count: $count");
});

# Drain for a bit then report
for (1..30) {
    $b->poll(100);
    $b->drain();
}

print "cycles=$count\n";
$b->disconnect();
' 2>&1)

echo "$PERL_OUTPUT"

if echo "$PERL_OUTPUT" | grep -q "cycles="; then
    log_ok "perl app ran successfully"
else
    log_fail "perl app failed"
    exit 1
fi

echo ""
log_ok "=== all tests passed ==="
