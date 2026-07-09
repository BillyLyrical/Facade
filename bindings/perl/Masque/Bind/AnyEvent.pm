package Masque::Bind::AnyEvent;

use strict;
use warnings;
use AnyEvent;

sub new {
	my ($class, $bind) = @_;
	return bless { bind => $bind }, $class;
}

sub poll_watcher {
	my ($self, $cb) = @_;
	my $b = $self->{bind};
	return AnyEvent->io(
		fh   => $b->fd,
		poll => 'r',
		cb   => sub {
			$b->drain();
			$cb->() if $cb;
		},
	);
}

1;

__END__

=head1 NAME

Masque::Bind::AnyEvent - AnyEvent integration for Masque::Bind

=head1 SYNOPSIS

    use Masque::Bind;
    use Masque::Bind::AnyEvent;

    my $b = Masque::Bind->connect($uri);
    $b->hello("myapp");
    $b->register($bp, "veneer");

    my $ae = Masque::Bind::AnyEvent->new($b);
    my $w = $ae->poll_watcher(sub {
        # called when messages arrive
    });

    # integrate with your existing AnyEvent loop
    AE::cv->recv;

=cut
