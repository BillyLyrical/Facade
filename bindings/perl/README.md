# Facade Perl Binding

Perl package `Facade::Bind` wrapping `libfacade-bind` via XS.
Write Facade **apps** in Perl: connect to facaded, register a blueprint,
receive signals/vars, push vars and signals.

> **Apps only.** Faces use the C `libfacade-face` API (`../c/README.md`).
> There is no Perl face wrapper.

## Quick Start

```sh
cd bindings/perl
perl Makefile.PL
make
make test          # t/test_bind.pl (connect-fail smoke)

# Run an app against a live facaded
perl -Ilib myapp.pl
```

```perl
use Facade::Bind;

my $b = Facade::Bind->new('unix:///home/you/.facade/sock/facaded.sock')
    or die "connect failed\n";

$b->hello('myapp');
$b->register($blueprint_text);
```

## Requirements

- Perl with XS toolchain (`ExtUtils::MakeMaker`, C compiler)
- `libfacade-bind.so` (`facade/lib`)
- libnng
- facaded running (`$HOME/.facade/sock/facaded.sock`)
- SDK headers (`facade/src/bind`, `facade/src/com`)

## Install / Build

```sh
cd bindings/perl
perl Makefile.PL
make
make test
make install       # installs into the active perl's @INC
```

`Makefile.PL` links against `../../facade/lib` and an nng build next to
the tree (`../../nng/build` or `~/dev/nng/build`). Set `LD_LIBRARY_PATH`
if the shared lib is not on the default loader path:

```sh
export LD_LIBRARY_PATH=$HOME/.facade/lib:../../facade/lib
perl -Ilib myapp.pl
```

Smoke test (no facaded needed): [`t/test_bind.pl`](t/test_bind.pl)

## API Overview

```perl
use Facade::Bind;

# Connect (returns undef on failure)
my $b = Facade::Bind->new('unix:///home/you/.facade/sock/facaded.sock')
    or die "connect failed\n";

# Handshake — methods return 0 on success, else a bind error code
my $rc = $b->hello('myapp');
die "hello: " . Facade::Bind::error_string($rc) . "\n" if $rc;
$rc = $b->register($blueprint_text);
die "register: " . Facade::Bind::error_string($rc) . "\n" if $rc;

# Callbacks
$b->on_surface_ready(sub {
    my ($surface_id, $reason) = @_;
    # re-push authoritative UI state — see below
    $b->send_var_string('title', $cur_title);
});
$b->on_signal('click', sub {
    my ($surface_id, $name, $type, $val) = @_;
    print "click s$surface_id\n";
});
$b->on_var_all(sub {
    my ($surface_id, $name, $type, $val) = @_;
});
$b->on_face_crashed(sub { warn "face crashed!\n" });

# Event loop
while (1) {
    $b->poll(100);   # blocks up to 100 ms
    $b->drain();     # process remaining
}

# Send (targets $b->surface_id)
$b->send_var_string('title', 'Hello');
$b->send_signal_string('click', 'pressed');
$b->send_shutdown();
```

### Methods

| Method | Returns | Purpose |
|--------|---------|---------|
| `Facade::Bind->new($uri)` | obj or `undef` | Connect to facaded |
| `hello($name, $is_admin=0)` | int | HELLO handshake |
| `register($bp)` | int | Register blueprint text |
| `on_signal($name, $cb)` | — | Per-name signal callback |
| `on_var($name, $cb)` | — | Per-name var callback |
| `on_var_all($cb)` | — | Catch-all var callback |
| `on_surface_ready($cb)` | — | Surface live — **re-push snapshot** |
| `on_surface_closed($cb)` | — | Surface went away |
| `on_face_crashed($cb)` | — | Face process crashed |
| `on_disconnected($cb)` | — | Broker connection lost |
| `on_ack($cb)` | — | ACK / NACK |
| `on_state($cb)` | — | Raw STATE_* payload |
| `send_var_string($name, $val)` | int | Push string var |
| `send_signal_string($name, $val)` | int | Push string signal |
| `send_shutdown()` | int | Ask facaded to shut down |
| `reopen_surface($id, $text='')` | dies on fail | Countermand a close |
| `close_surface($id)` | dies on fail | Close a surface |
| `quit()` | — | Send QUIT |
| `poll($timeout_ms=100)` | int | Event loop step |
| `drain()` | int | Process all pending |
| `disconnect()` | — | Also on `DESTROY` |
| `fd()` | int | Socket fd (select/epoll) |
| `surface_id()` | int | Current surface id (0 until first `OK_SURFACE`) |
| `Facade::Bind::error_string($err)` | str | Decode a bind error code |

Methods return `0` on success and a non-zero bind error code on failure
(except `new`, which returns `undef`, and `reopen_surface` / `close_surface`,
which `die`).

**Typed sends are C-only today.** The XS surface exposes string
`send_var_*` / `send_signal_*` only. Push numbers as strings; the face
coerces for display. (Integer/float/bool senders exist in
`libfacade-bind` if you extend `Bind.xs`.)

## Re-publish on surface ready

Bind caches every `send_var` and replays the cache on `OK_SURFACE` reconnect
(`FACE_SWAP`, `HOT_RELOAD`, `FACE_RESTARTED`). That covers values the app
has already sent. A freshly attached face has no history — if a var was
never sent (or the cache missed), the face paints its `default`.

On every `on_surface_ready`, push a snapshot of authoritative UI state
(option lists, labels, current selection). Do not treat
“value unchanged ⇒ skip send” as safe across a seat change.

```perl
my %last_vars;    # authoritative snapshot

sub safe_var {
    my ($name, $val) = @_;
    $last_vars{$name} = $val;
    $b->send_var_string($name, $val) if $b->surface_id;
}

$b->on_surface_ready(sub {
    my ($surface_id, $reason) = @_;
    $b->send_var_string($_, $last_vars{$_}) for keys %last_vars;
});
```

`reason` is `REASON_NONE` (0) on first connect and
`REASON_FACE_SWAP` (6) / `REASON_HOT_RELOAD` (5) /
`REASON_FACE_RESTARTED` (7) after a cutover. Same snapshot contract in
all cases. Change-gating live updates is fine; skipping the ready-time
snapshot is not.

Full contract: [`facade/doc/writing_apps.md`](../../facade/doc/writing_apps.md)
→ *Re-publish on surface ready*.

## Callback Signatures

Topology A: every callback carries `surface_id` (which window).

```perl
# var / signal — $val is raw payload bytes or undef
sub {
    my ($surface_id, $name, $type, $val) = @_;
}

# surface ready — re-push snapshot
sub {
    my ($surface_id, $reason) = @_;
}

# surface closed
sub {
    my ($surface_id, $reason, $remaining, $text) = @_;
}

# face crashed / disconnected
sub { }

# ack
sub {
    my ($ok, $msg) = @_;
}

# state
sub {
    my ($msg_type, $payload) = @_;
}
```

Register per-name handlers with `on_signal($name, $cb)` / `on_var($name, $cb)`.
`on_var_all` sees every var.

## Value Types

Callbacks receive the **raw wire payload** plus a type tag — unlike the
Go/Python bindings, the XS layer does not decode values for you.

| Tag | Constant | C type | Unpack with |
|-----|----------|--------|-------------|
| 1 | `TAG_STRING` | `const char *` | `$val` (bytes) |
| 2 | `TAG_INT` | `int32_t` | `unpack('l', $val)` |
| 3 | `TAG_FLOAT` | `double` | `unpack('d', $val)` |
| 4 | `TAG_BOOL` | `uint8_t` | `unpack('C', $val)` |

`$val` is `undef` when the wire value is NULL/missing.

```perl
sub decode_val {
    my ($type, $val) = @_;
    return undef unless defined $val;
    return $val                         if $type == 1;  # TAG_STRING
    return unpack('l', $val)            if $type == 2;  # TAG_INT
    return unpack('d', $val)            if $type == 3;  # TAG_FLOAT
    return unpack('C', $val) ? 1 : 0    if $type == 4;  # TAG_BOOL
    return $val;
}
```

## Gotchas

- **Do not `poll`/`drain` from a callback.** The C bind layer is not
  re-entrant (`FACADE_BIND_ERR_REENTRANT`). Set a flag; drain in the main loop.
- **`eval` inside callbacks** must not let an exception longjmp out of the
  C poll loop. Catch and log locally.
- **Wait for a surface before the first push.** `surface_id()` is 0 until
  `on_surface_ready`. Sending then is a no-op or error.
- **Raw payloads.** Decode with `unpack` as above; do not treat `$val` as
  a Perl number/string without checking `$type`.
- **String sends only** (see API Overview). Faces coerce for display.

## Project Structure

```
bindings/perl/
├── lib/Facade/
│   ├── Bind.pm           # package + XSLoader
│   └── Bind.xs           # XS glue → libfacade-bind
├── t/test_bind.pl        # smoke test (connect-fail)
├── Makefile.PL           # ExtUtils::MakeMaker
├── plan.md               # design notes / wire rules
└── README.md             # This file
```

Generated `lib/Facade/Bind.c` / `.so` are build artifacts (gitignored).

## See also

- Wire rules: [`../plan.md`](../plan.md)
- Agent notes: [`plan.md`](plan.md)
- C API (authoritative): [`../c/README.md`](../c/README.md)
- App authoring guide: [`facade/doc/writing_apps.md`](../../facade/doc/writing_apps.md)

## License

Facade Framework License
