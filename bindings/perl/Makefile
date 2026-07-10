PERL    = perl
CC      = gcc
BIND_DIR = ../../masque/src/bind
COM_DIR  = ../../masque/src/com
LIB_DIR  = ../../masque/lib
NNG_DIR  = /home/masque/dev/nng/build

CFLAGS  = -std=c99 -Wall -O2 -fPIC \
          -I$(BIND_DIR) -I$(COM_DIR) \
          $(shell $(PERL) -MExtUtils::Embed -e 'ccflags') \
          -I$(shell $(PERL) -MConfig -e 'print $$Config{archlib}')/CORE

LDFLAGS = -shared $(LIB_DIR:%=-L%) -L$(NNG_DIR) lib/Masque/Bind.o -lmasque-bind -lnng -lpthread

XS      = lib/Masque/Bind.xs
C       = lib/Masque/Bind.c
O       = lib/Masque/Bind.o
SO      = lib/Masque/Bind.so
PM      = lib/Masque/Bind.pm

.PHONY: all clean test

all: $(SO)

$(C): $(XS)
	$(PERL) -MExtUtils::ParseXS -e 'ExtUtils::ParseXS->new->process_file(filename => "$(XS)", output => "$(C)")'

$(O): $(C)
	$(CC) $(CFLAGS) -c $< -o $@

$(SO): $(O)
	$(CC) -shared -L$(LIB_DIR) -L$(NNG_DIR) $< -lmasque-bind -lnng -lpthread -o $@

clean:
	rm -f $(C) $(O) $(SO)

test: all
	LD_LIBRARY_PATH=$(LIB_DIR) PERL5LIB=lib $(PERL) t/test_bind.pl
