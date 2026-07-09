use ExtUtils::MakeMaker;

my $masque_home = "$ENV{HOME}/.masque";

WriteMakefile(
	NAME         => 'Masque::Bind',
	VERSION_FROM => 'Masque/Bind.pm',
	ABSTRACT_FROM => 'Masque/Bind.pm',
	AUTHOR       => 'Masque Team',
	LIBS         => ["-L$masque_home/lib -lmasque-bind -L../../masque/src/com -lipc -L/home/masque/dev/nng/build -lnng -lpthread"],
	INC          => '-I../../masque/src/bind -I../../masque/src -I/home/masque/dev/nng/include',
	TYPEMAPS     => ['typemap'],
	Macro        => { MASQUE_LIB => "$masque_home/lib" },
);
