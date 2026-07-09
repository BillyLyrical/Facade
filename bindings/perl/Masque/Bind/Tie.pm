package Masque::Bind::Tie;

use strict;
use warnings;
use Carp;

# Scalar tie: tie my $var, 'Masque::Bind::Tie::Scalar', $bind, $name, $type;
# $var = 42;           # sends var update
# print $var;          # returns last known value

package Masque::Bind::Tie::Scalar;

use Carp;
sub TIEARRAY  { Carp::croak "not an array" }
sub TIE_HASH  { Carp::croak "not a hash" }

sub TIE_SCALAR {
	my ($class, $bind, $name, $type) = @_;
	bless {
		bind => $bind,
		name => $name,
		type => $type // 'string',
		val  => undef,
	}, $class;
}

sub FETCH {
	my ($self) = @_;
	return $self->{val};
}

sub STORE {
	my ($self, $val) = @_;
	$self->{val} = $val;
	my $b = $self->{bind};
	my $n = $self->{name};
	my $t = $self->{type};

	if ($t eq 'int') {
		$b->send_var_int($n, int($val));
	} elsif ($t eq 'float') {
		$b->send_var_string($n, "$val");
	} elsif ($t eq 'bool') {
		$b->send_var_bool($n, $val ? 1 : 0);
	} else {
		$b->send_var_string($n, "$val");
	}
}

sub UNTIE {
	my ($self) = @_;
	$self->{bind} = undef;
}

# Hash tie: tie my %vars, 'Masque::Bind::Tie::Hash', $bind;
# $vars{counter} = 42;     # sends var_int
# $vars{name} = "hello";   # sends var_string
# delete $vars{counter};   # no-op (vars are fire-and-forget)

package Masque::Bind::Tie::Hash;

use Carp;
sub TIE_ARRAY  { Carp::croak "not an array" }
sub TIE_SCALAR { Carp::croak "not a scalar" }

sub TIE_HASH {
	my ($class, $bind) = @_;
	bless {
		bind => $bind,
		vals => {},
	}, $class;
}

sub FETCH {
	my ($self, $key) = @_;
	return $self->{vals}{$key};
}

sub STORE {
	my ($self, $key, $val) = @_;
	$self->{vals}{$key} = $val;

	my $b = $self->{bind};
	if ($val =~ /^-?\d+$/) {
		$b->send_var_int($key, int($val));
	} elsif ($val eq '1' || $val eq '0') {
		$b->send_var_bool($key, int($val));
	} else {
		$b->send_var_string($key, "$val");
	}
}

sub DELETE {
	my ($self, $key) = @_;
	delete $self->{vals}{$key};
}

sub EXISTS {
	my ($self, $key) = @_;
	return exists $self->{vals}{$key};
}

sub FIRSTKEY {
	my ($self) = @_;
	my $a = scalar keys %{$self->{vals}};
	return each %{$self->{vals}};
}

sub NEXTKEY {
	my ($self, $last) = @_;
	return each %{$self->{vals}};
}

sub UNTIE {
	my ($self) = @_;
	$self->{bind} = undef;
}

1;

__END__

=head1 NAME

Masque::Bind::Tie - Tie interface for Masque variables

=head1 SYNOPSIS

    use Masque::Bind;
    use Masque::Bind::Tie;

    my $b = Masque::Bind->connect($uri);
    $b->hello("myapp");
    $b->register($bp, "veneer");

    # Scalar tie — single variable
    tie my $counter, 'Masque::Bind::Tie::Scalar', $b, 'counter', 'int';
    $counter = 42;       # sends var_int("counter", 42) to facade
    print $counter;      # prints last stored value

    # Hash tie — multiple variables
    tie my %vars, 'Masque::Bind::Tie::Hash', $b;
    $vars{counter} = 10;     # sends var_int
    $vars{name} = "hello";   # sends var_string
    $vars{flag} = 1;         # sends var_bool

=head1 DESCRIPTION

Provides Perl tie interfaces for sending variable updates to facades
through libmasque-bind.so.

=head1 Scalar Tie

    tie my $var, 'Masque::Bind::Tie::Scalar', $bind, $name, $type;

Types: C<string> (default), C<int>, C<float>, C<bool>.

=head1 Hash Tie

    tie my %vars, 'Masque::Bind::Tie::Hash', $bind;

Auto-detects type from value: integers send var_int, C<1>/C<0> send var_bool,
everything else sends var_string.

=cut
