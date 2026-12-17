# Perl binding (XS)

Perl package `Facade::Bind` wrapping `libfacade-bind` via XS.

## Build

```sh
cd bindings/perl
perl Makefile.PL
make
make test    # t/test_bind.pl
```

Requires built `facade/lib/libfacade-bind.so` and headers (SDK).

```perl
use Facade::Bind;
my $b = Facade::Bind->new;
```

(Exact constructor/API: see `lib/Facade/Bind.pm` + `.xs`.)

Wire rules: [`../plan.md`](../plan.md)
Agent notes: [`plan.md`](plan.md)
