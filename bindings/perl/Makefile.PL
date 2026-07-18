use ExtUtils::MakeMaker;

my $bind_dir = '../../facade/src/bind';
my $com_dir  = '../../facade/src/com';
my $lib_dir  = '../../facade/lib';
my $nng_dir  = '/home/masque/dev/nng/build';

WriteMakefile(
    NAME         => 'Facade::Bind',
    VERSION_FROM => 'lib/Facade/Bind.pm',
    ABSTRACT     => 'Perl bindings for libfacade-bind',
    AUTHOR       => 'Facade Project',
    LIBS         => ["-L$lib_dir -lfacade-bind -L$nng_dir -lnng -lpthread"],
    INC          => "-I$bind_dir -I$com_dir",
    XS           => { 'lib/Facade/Bind.xs' => 'lib/Facade/Bind.c' },
    C            => ['lib/Facade/Bind.c'],
    OBJECT       => 'lib/Facade/Bind.o',
);
