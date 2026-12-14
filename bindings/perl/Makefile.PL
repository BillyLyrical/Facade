use ExtUtils::MakeMaker;
use Config;

my $bind_dir = '../../facade/src/bind';
my $com_dir  = '../../facade/src/com';
my $lib_dir  = '../../facade/lib';
# nng: prefer checkout next to this tree, then historical location.
my $nng_dir  = -d '../../nng/build' ? '../../nng/build'
             : -d "$ENV{HOME}/dev/nng/build" ? "$ENV{HOME}/dev/nng/build"
             : '';

WriteMakefile(
    NAME         => 'Facade::Bind',
    VERSION_FROM => 'lib/Facade/Bind.pm',
    ABSTRACT     => 'Perl bindings for libfacade-bind',
    AUTHOR       => 'Facade Project',
    LIBS         => ["-L$lib_dir -lfacade-bind " . ($nng_dir ? "-L$nng_dir " : '') . "-lnng -lpthread"],
    INC          => "-I$bind_dir -I$com_dir",
    XS           => { 'lib/Facade/Bind.xs' => 'lib/Facade/Bind.c' },
    C            => ['lib/Facade/Bind.c'],
    OBJECT       => 'lib/Facade/Bind.o',
);
