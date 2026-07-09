#!/usr/bin/env perl
# Perl integration test: app via Masque::Bind → masqued → mock_face
# Mirrors masque/tests/facebind/ but uses the Perl Bind library

use strict;
use warnings;
use POSIX qw(:sys_wait_h);
use File::Spec;
use Cwd 'abs_path';

my $MASQUE_HOME = $ENV{HOME} . "/dev/Masque";
my $TMP_DIR     = "$ENV{HOME}/dev/tmp/masque-perl-test";
my $BIND_SOCK   = "$TMP_DIR/bind.sock";
my $FACE_SOCK   = "$TMP_DIR/face.sock";
my $DB_PATH     = "$TMP_DIR/test.db";
my $MOCK_BIN    = "$TMP_DIR/mock_face";
my $MOCK_SRC    = abs_path("$MASQUE_HOME/masque/tests/facebind/mock_face");
my $MASQUED_BIN = abs_path("$MASQUE_HOME/bin/masqued");
my $CONFIG_PATH = "$TMP_DIR/config.ini";
my $TIMEOUT     = 15;

my $RST = "\033[0m";
my $RED = "\033[31m";
my $GRN = "\033[32m";
my $YLW = "\033[33m";
my $CYN = "\033[36m";

sub log_step  { printf "${YLW}[STEP]${RST} %s\n", @_; }
sub log_ok    { printf "${GRN}[ OK ]${RST} %s\n", @_; }
sub log_fail  { printf "${RED}[FAIL]${RST} %s\n", @_; }
sub log_info  { printf "${CYN}[INF ]${RST} %s\n", @_; }

sub cleanup {
    unlink $BIND_SOCK, $FACE_SOCK, $DB_PATH, $MOCK_BIN, $CONFIG_PATH;
    unlink "$TMP_DIR/test.db-journal";
}

sub bail {
    log_fail @_;
    cleanup();
    exit 1;
}

# Global timeout
alarm $TIMEOUT;
$SIG{ALRM} = sub { bail("TIMEOUT after ${TIMEOUT}s"); };

# --- Setup ---

mkdir $TMP_DIR unless -d $TMP_DIR;
cleanup();

# Write masqued config
open my $cf, ">", $CONFIG_PATH or bail("open config: $!");
print $cf "[broker]\n";
print $cf "listen = unix://$BIND_SOCK\n";
print $cf "face_listen = unix://$FACE_SOCK\n";
print $cf "db_path = $DB_PATH\n";
close $cf;

# Symlink mock_face
if (-f $MOCK_SRC && -x $MOCK_SRC) {
    symlink $MOCK_SRC, $MOCK_BIN or bail("symlink mock_face: $!");
} else {
    bail("mock_face not found at $MOCK_SRC — run make first");
}

# --- Start masqued ---

log_step "starting masqued...";
my $masqued_pid = fork();
bail("fork: $!") unless defined $masqued_pid;

if ($masqued_pid == 0) {
    $SIG{ALRM} = 'DEFAULT';
    exec $MASQUED_BIN, "--config", $CONFIG_PATH;
    die "exec masqued: $!";
}
sleep 1;
log_info "masqued pid=$masqued_pid";

# --- Load Masque::Bind ---

my $perl_inc = "$MASQUE_HOME/bindings/perl/blib/lib:$MASQUE_HOME/bindings/perl/blib/arch";
push @INC, "$MASQUE_HOME/bindings/perl/blib/lib";
push @INC, "$MASQUE_HOME/bindings/perl/blib/arch";
eval { require Masque::Bind; 1 } or bail("load Masque::Bind: $@");

# --- Connect app ---

log_step "connecting app...";
my $b = Masque::Bind->connect("unix://$BIND_SOCK");
bail("connect failed") unless $b;
log_ok "connected to BIND";

# --- HELLO ---

my $rc = $b->hello("perl-test-app", 0);
log_info "hello rc=$rc";

for (1..5) { $b->poll(100); $b->drain(); }

# --- REGISTER ---

my $blueprint = << 'BP';
App[]
  Window[ title("perl test") width(400) height(200) ]
    Box[ orientation("vertical") ]
      Var[ bind("greeting") default("hello from perl") ]
      Label[ text("hello from perl") ]
      Box[ orientation("horizontal") ]
        Button[ text("say hi") onclick("hi") ]
        Button[ text("count up") onclick("inc") ]
BP

log_step "registering blueprint (facade=$MOCK_BIN)...";
$rc = $b->register($blueprint, $MOCK_BIN);
log_info "register rc=$rc";

# --- Wait for facade signals ---

log_step "waiting for facade signals...";
my $got_signal = 0;
my $got_var = 0;

$b->on_signal("click", sub {
    my ($name, $type, $val) = @_;
    log_info "received signal: $name";
    $got_signal = 1;
});

$b->on_var("greeting", sub {
    my ($name, $type, $val) = @_;
    log_info "received var: $name = $val";
    $got_var = 1;
});

for (1..100) {
    $b->poll(100);
    $b->drain();
    last if $got_signal && $got_var;
    select(undef, undef, undef, 0.05);
}

# --- Send test signals ---

log_step "sending test signals...";
$b->send_signal_string("hi", "hello from perl app");
$b->send_var_string("greeting", "updated by perl");
log_info "sent signal and var";

for (1..20) {
    $b->poll(100);
    $b->drain();
    select(undef, undef, undef, 0.05);
}

# --- Report ---

my $pass = 1;
if ($got_signal) {
    log_ok "received signal from facade";
} else {
    log_fail "no signal received";
    $pass = 0;
}

if ($got_var) {
    log_ok "received var update from facade";
} else {
    log_fail "no var update received";
    $pass = 0;
}

# --- Cleanup ---

$b->disconnect();
kill 'TERM', $masqued_pid;
waitpid($masqued_pid, 0);

if ($pass) {
    printf "${GRN}\n=== PASS ===${RST}\n";
} else {
    printf "${RED}\n=== FAIL ===${RST}\n";
}

alarm 0;
cleanup();
exit($pass ? 0 : 1);
