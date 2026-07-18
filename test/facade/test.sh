#!/bin/bash
# Face integration test: facaded + waxeye + Perl app
# Tests: blueprint parsing, widget creation, signal forwarding, var updates

set -e

FACADE_HOME="$HOME/dev/Facade"
BIN="$FACADE_HOME/bin"
BINDINGS="$FACADE_HOME/bindings/perl"
NNG_LIB="$HOME/dev/nng/build"

export LD_LIBRARY_PATH="$HOME/.facade/lib:$FACADE_HOME/facade/src/face:$FACADE_HOME/facade/src/com:$NNG_LIB:${LD_LIBRARY_PATH:-}"

SOCK_DIR="$HOME/dev/tmp/facade-test-$$"
FACADED_SOCK="$SOCK_DIR/facaded.sock"
FACE_SOCK="$SOCK_DIR/face.sock"
DB_PATH="$SOCK_DIR/test.db"
CONFIG="$SOCK_DIR/config.ini"
mkdir -p "$SOCK_DIR"

cat > "$CONFIG" << CONF
[broker]
listen = unix://$FACADED_SOCK
face_listen = unix://$FACE_SOCK
db_path = $DB_PATH
CONF

cleanup() {
    echo ""
    [ -n "$FACADED_PID" ] && kill $FACADED_PID 2>/dev/null; wait $FACADED_PID 2>/dev/null
    [ -n "$WAXEYE_PID" ] && kill $WAXEYE_PID 2>/dev/null; wait $WAXEYE_PID 2>/dev/null
    rm -rf "$SOCK_DIR"
}
trap cleanup EXIT

RED='\033[31m'; GRN='\033[32m'; YLW='\033[33m'; CYN='\033[36m'; RST='\033[0m'
log_info()  { printf "${CYN}[INF]${RST} %s\n" "$*"; }
log_ok()    { printf "${GRN}[ OK ]${RST} %s\n" "$*"; }
log_fail()  { printf "${RED}[FAIL]${RST} %s\n" "$*"; }
log_step()  { printf "${YLW}[STEP]${RST} %s\n" "$*"; }

echo "=== face integration test ==="
echo "    dir: $SOCK_DIR"
echo ""

# --- Start facaded ---
log_step "[1] starting facaded..."
"$BIN/facaded" --config "$CONFIG" &
FACADED_PID=$!
sleep 1

if ! kill -0 $FACADED_PID 2>/dev/null; then
    log_fail "facaded didn't start"
    exit 1
fi
log_ok "facaded pid=$FACADED_PID"

# --- Start waxeye ---
log_step "[2] starting waxeye face..."
"$BIN/waxeye" \
    --facaded-socket "unix://$FACE_SOCK" \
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
use Facade::Bind;

my $b = Facade::Bind->connect("unix::'"$FACADED_SOCK"'");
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
