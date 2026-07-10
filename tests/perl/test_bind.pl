#!/usr/bin/perl
use strict;
use warnings;
use FindBin;
use lib "$FindBin::Bin/../../bindings/perl/lib";
use Masque::Bind;

my $passed = 0;
my $failed = 0;

sub check {
    my ($name, $cond, $detail) = @_;
    if ($cond) {
        $passed++;
        print "  PASS  $name\n";
    } else {
        $failed++;
        print "  FAIL  $name  " . ($detail // "") . "\n";
    }
}

my $masque_home = $ENV{MASQUE_HOME} || "$ENV{HOME}/dev/Masque/tmp/.masque";
my $bind_sock = "$masque_home/sock/broker.sock";
my $uri = "unix://$bind_sock";

print "TestConnectFail...\n";
{
    my $b = Masque::Bind->new("unix:///nonexistent.sock");
    check("returns undef on bad uri", !defined $b);
}

print "TestConnectMasqued...\n";
my $b;
eval { $b = Masque::Bind->new($uri) };
check("connected to masqued", defined $b, $@);
unless ($b) {
    print "\n$passed passed, $failed failed\n";
    exit 1;
}

print "TestFd...\n";
check("fd is int", $b->fd() >= 0);

print "TestHello...\n";
my $rc = $b->hello("perl-test");
check("hello sent", $rc == 0);

print "TestRegister...\n";
open my $fh, '<', "$FindBin::Bin/test.masque" or die "Cannot open test.masque: $!";
my $bp = do { local $/; <$fh> };
close $fh;
chomp $bp;
$rc = $b->register($bp);
check("register sent", $rc == 0);

my @sigs;
my $got_surface = 0;

$b->on_signal("clicked", sub {
    my ($name, $type, $val) = @_;
    push @sigs, ["signal", $name, $val // ""];
    print "  >> signal: $name = " . ($val // "") . "\n";
});

$b->on_signal("typed", sub {
    my ($name, $type, $val) = @_;
    push @sigs, ["signal", $name, $val // ""];
    print "  >> signal: $name = " . ($val // "") . "\n";
});

$b->on_face_crashed(sub {
    push @sigs, ["crash", "", ""];
    print "  >> face crashed\n";
});

$b->on_disconnected(sub {
    push @sigs, ["disconnect", "", ""];
    print "  >> disconnected\n";
});

$b->on_ack(sub {
    my ($ok, $msg) = @_;
    print "  >> ack: ok=$ok msg=$msg\n";
});

check("handlers registered", 1);

print "Waiting for facade (OK_SURFACE)...\n";
for my $i (1..50) {
    eval { $b->poll(200) };
    if ($b->surface_id() != 0) {
        $got_surface = 1;
        last;
    }
}
check("OK_SURFACE received", $got_surface);

if ($got_surface) {
    print "Sending var to facade...\n";
    $rc = $b->send_var_string("label_text", "from perl");
    check("send_var_string", $rc == 0);

    print "Listening... click the button, type in entry + Enter, then wait 15s\n";
    for my $i (1..75) {
        eval { $b->poll(200) };
    }
}

print "Disconnecting...\n";
$b->disconnect();
check("disconnected", 1);

check("received signals", scalar @sigs > 0, "got " . scalar(@sigs) . " signals");

print "\n$passed passed, $failed failed\n";
exit($failed == 0 ? 0 : 1);
