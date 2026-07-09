package Masque::Bind;

use strict;
use warnings;
use XSLoader;

our $VERSION = '0.01';

XSLoader::load(__PACKAGE__, $VERSION);

1;

__END__

=head1 NAME

Masque::Bind - Perl bindings for libmasque-bind.so

=head1 SYNOPSIS

    use Masque::Bind;

    my $b = Masque::Bind->connect("unix:///home/user/.masque/sock/bind.sock");
    $b->hello("myapp", 0);
    $b->register("App[]\n  Window[ title(\"hi\") ]\n  Label[ text(\"hello\") ]", "veneer");

    $b->on_var("counter", sub {
        my ($name, $type, $val) = @_;
        print "var $name = $val\n";
    });

    $b->on_face_crashed(sub {
        print "face crashed!\n";
    });

    while (1) {
        $b->poll(100);
        $b->drain();
    }

    $b->disconnect();

=head1 TIE INTERFACE

    use Masque::Bind::Tie;

    tie my $counter, 'Masque::Bind::Tie::Scalar', $b, 'counter', 'int';
    $counter = 42;  # sends var_int to facade

    tie my %vars, 'Masque::Bind::Tie::Hash', $b;
    $vars{counter} = 10;  # auto-detects type, sends var_int

See L<Masque::Bind::Tie> for details.

=head1 DESCRIPTION

Perl interface to the Masque IPC framework. Apps link against libmasque-bind.so
to communicate with masqued and facades.

=head1 METHODS

=over 4

=item connect($uri)

Connect to masqued's BIND socket. Returns a Masque::Bind object.

=item disconnect()

Disconnect from masqued.

=item hello($app_name, $is_admin=0)

Send HELLO to masqued. Must be called before register().

=item register($bp, $facade=undef)

Register a blueprint (text or name) and optional facade preference.

=item on_signal($name, \&cb)

Register callback for a named signal from the facade.

=item on_var($name, \&cb)

Register callback for a named variable update.

=item on_var_all(\&cb)

Register callback for all variable updates.

=item on_face_crashed(\&cb)

Register callback for face crash notification.

=item send_signal_string($name, $val)

=item send_signal_int($name, $val)

=item send_signal_none($name)

Send a signal to the facade.

=item send_var_string($name, $val)

=item send_var_int($name, $val)

=item send_var_bool($name, $val)

Send a variable update to the facade.

=item poll($timeout_ms=100)

Poll for events. Returns >0 if events occurred.

=item drain()

Process all pending messages. Returns number of messages processed.

=item fd()

Return the underlying file descriptor.

=item error_string($err)

Return human-readable error string for an error code.

=back

=head1 AUTHOR

Masque Team

=cut
