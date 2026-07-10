use ExtUtils::MakeMaker;

my $bind_dir = '../../masque/src/bind';
my $com_dir  = '../../masque/src/com';
my $lib_dir  = '../../masque/lib';
my $nng_dir  = '/home/masque/dev/nng/build';

WriteMakefile(
    NAME         => 'Masque::Bind',
    VERSION_FROM => 'lib/Masque/Bind.pm',
    ABSTRACT     => 'Perl bindings for libmasque-bind',
    AUTHOR       => 'Masque Project',
    LIBS         => ["-L$lib_dir -lmasque-bind -L$nng_dir -lnng -lpthread"],
    INC          => "-I$bind_dir -I$com_dir",
    XS           => { 'lib/Masque/Bind.xs' => 'lib/Masque/Bind.c' },
    C            => ['lib/Masque/Bind.c'],
    OBJECT       => 'lib/Masque/Bind.o',
);
