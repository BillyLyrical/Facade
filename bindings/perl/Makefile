PERL    = perl
CC      = gcc
BIND_DIR = ../../facade/src/bind
COM_DIR  = ../../facade/src/com
LIB_DIR  = ../../facade/lib

CFLAGS  = -std=c99 -Wall -O2 -fPIC \
          -I$(FACADE_SDK_INC) -I$(BIND_DIR) -I$(COM_DIR) \
          $(shell $(PERL) -MExtUtils::Embed -e 'ccflags') \
          -I$(shell $(PERL) -MConfig -e 'print $$Config{archlib}')/CORE

LDFLAGS = -shared $(LIB_DIR:%=-L%) -L$(NNG_LIB) lib/Facade/Bind.o -lfacade-bind -lnng -lpthread

XS      = lib/Facade/Bind.xs
C       = lib/Facade/Bind.c
O       = lib/Facade/Bind.o
SO      = lib/Facade/Bind.so
PM      = lib/Facade/Bind.pm

include ../../config.mk
.PHONY: all clean test

all: $(SO)

$(C): $(XS)
	$(PERL) -MExtUtils::ParseXS -e 'ExtUtils::ParseXS->new->process_file(filename => "$(XS)", output => "$(C)")'

$(O): $(C)
	$(CC) $(CFLAGS) -c $< -o $@

$(SO): $(O)
	$(CC) -shared -L$(LIB_DIR) -L$(NNG_LIB) $< -lfacade-bind -lnng -lpthread -o $@

clean:
	rm -f $(C) $(O) $(SO)

test: all
	LD_LIBRARY_PATH=$(LIB_DIR) PERL5LIB=lib $(PERL) t/test_bind.pl
