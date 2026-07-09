# Masque::Bind — Perl Bindings

Perl XS interface to libmasque-bind.so for the Masque IPC framework.

## Requirements

- Perl 5.20+
- libmasque-bind.so installed to `~/.masque/lib/`
- libipc.a built (`src/com/`)
- NNG library (`/home/masque/dev/nng/build/`)

## Install shared library

```bash
cd ~/dev/Masque/masque/src/bind
make install    # copies libmasque-bind.so to ~/.masque/lib/
```

## Build Perl module

```bash
cd ~/dev/Masque/bindings/perl
perl Makefile.PL
make
make test    # optional
make install # installs to site_perl
```

## Usage

```perl
use Masque::Bind;

my $b = Masque::Bind->connect("unix:///home/user/.masque/sock/bind.sock");

# Handshake
$b->hello("myapp", 0);
$b->register("App[]\n  Window[ title(\"hi\") ]\n    Label[ text(\"hello\") ]", "veneer");

# Callbacks
$b->on_var("counter", sub {
    my ($name, $type, $val) = @_;
    print "var $name = $val\n";
});

$b->on_face_crashed(sub {
    print "face crashed!\n";
});

# Event loop
while (1) {
    $b->poll(100);
    $b->drain();
}

$b->disconnect();
```

## Ties

Variables can be tied to automatically send updates on assignment:

```perl
use Masque::Bind::Tie;

# Scalar tie — explicit type
tie my $counter, 'Masque::Bind::Tie::Scalar', $b, 'counter', 'int';
$counter = 42;       # sends var_int("counter", 42)
print $counter;      # reads last known value

# Hash tie — auto-detect type
tie my %vars, 'Masque::Bind::Tie::Hash', $b;
$vars{counter} = 10;     # sends var_int
$vars{name} = "hello";   # sends var_string
$vars{flag} = 1;         # sends var_bool
```

## AnyEvent integration

```perl
use Masque::Bind;
use Masque::Bind::AnyEvent;

my $b = Masque::Bind->connect($uri);
$b->hello("myapp");
$b->register($bp, "veneer");

my $ae = Masque::Bind::AnyEvent->new($b);
my $w = $ae->poll_watcher(sub {
    # messages auto-drained
});

AE::cv->recv;
```

## Constants

```perl
use Masque::Bind::Const qw(:all);

print MSG_HELLO;        # 1
print TAG_STRING;       # 1
print HELLO_FLAG_ADMIN; # 1
```

## Overload

```perl
use Masque::Bind::Overload;

my $wrap = Masque::Bind::Overload->new($b);
print "$wrap\n";         # "connected"
if ($wrap) { ... }       # true while connected
```

## API

### Connection

- `Masque::Bind->connect($uri)` — connect to masqued BIND socket
- `$b->disconnect()` — disconnect
- `$b->fd()` — underlying file descriptor

### Session

- `$b->hello($app_name, $is_admin=0)` — identify app to masqued
- `$b->register($bp, $facade=undef)` — register blueprint + facade

### Callbacks

- `$b->on_signal($name, \&cb)` — signal from facade
- `$b->on_var($name, \&cb)` — variable update (specific name)
- `$b->on_var_all(\&cb)` — all variable updates
- `$b->on_face_crashed(\&cb)` — face process died

Callback signature: `sub { my ($name, $type, $val) = @_; }`

### Send (after handoff)

- `$b->send_signal_string($name, $val)`
- `$b->send_signal_int($name, $val)`
- `$b->send_signal_none($name)`
- `$b->send_var_string($name, $val)`
- `$b->send_var_int($name, $val)`
- `$b->send_var_bool($name, $val)`

### Event loop

- `$b->poll($timeout_ms=100)` — wait for events
- `$b->drain()` — process pending messages

### Error

- `Masque::Bind::error_string($err)` — human-readable error

## How it finds libmasque-bind.so

At build time, the Makefile links against `src/bind/libmasque-bind.so`.
At runtime, the library must be on `LD_LIBRARY_PATH`:

```bash
export LD_LIBRARY_PATH=/home/masque/dev/masque/src/bind:$LD_LIBRARY_PATH
```

Or install the .so to a system path and run `ldconfig`.
