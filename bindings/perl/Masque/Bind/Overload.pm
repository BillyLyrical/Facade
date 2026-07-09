package Masque::Bind::Overload;

use strict;
use warnings;
use overload
	'""'  => sub { $_[0]->{connected} ? "connected" : "disconnected" },
	'bool' => sub { $_[0]->{connected} },
	'=='   => sub { $_[0]->{fd} == $_[1]->{fd} },
	fallback => 1;

sub new {
	my ($class, $bind) = @_;
	return bless { bind => $bind, connected => 1, fd => $bind->fd }, $class;
}

sub bind      { $_[0]->{bind} }
sub connected { $_[0]->{connected} }

1;

__END__

=head1 NAME

Masque::Bind::Overload - Operator overloading for Masque::Bind

=head1 SYNOPSIS

    use Masque::Bind;
    use Masque::Bind::Overload;

    my $wrap = Masque::Bind::Overload->new($b);

    print "$wrap\n";            # "connected"
    if ($wrap) { ... }          # true while connected
    if ($wrap == $other) { ... } # compares fd

=cut
