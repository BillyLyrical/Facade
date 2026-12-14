#!/usr/bin/env perl
# test_bind.pl — smoke test for Facade::Bind (connect-fail path).
# Full integration needs a running facaded; this proves the XS loads
# and the public API is callable.
use strict;
use warnings;
use lib 'lib';
use Facade::Bind;

my $pass = 0;
my $fail = 0;

sub check {
    my ($name, $cond) = @_;
    if ($cond) { print "  PASS  $name\n"; $pass++ }
    else       { print "  FAIL  $name\n"; $fail++ }
}

# Connect to a missing socket must fail cleanly.
my $b = eval { Facade::Bind->new('unix:///nonexistent-facade-smoke.sock') };
check('connect to missing socket returns undef', !defined($b));
check('no fatal exception', !($@ && $@ !~ / XS /));

# error_string is callable without a connection.
my $err = eval { Facade::Bind::error_string(0) };
check('error_string(0) returns string', defined($err) && !ref($err));

print "\n$pass passed, $fail failed\n";
exit($fail ? 1 : 0);
