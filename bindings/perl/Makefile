PERL    = perl
CC      = gcc
BIND_DIR = ../../facade/src/bind
COM_DIR  = ../../facade/src/com
LIB_DIR  = ../../facade/lib

include ../../config.mk

CFLAGS  = -std=c99 -Wall -O2 -fPIC \
          -I$(FACADE_SDK_INC) -I$(BIND_DIR) -I$(COM_DIR) \
          $(shell $(PERL) -MExtUtils::Embed -e 'ccflags') \
          -I$(shell $(PERL) -MConfig -e 'print $$Config{archlib}')/CORE

XS      = lib/Facade/Bind.xs
C       = lib/Facade/Bind.c
O       = lib/Facade/Bind.o
SO      = lib/Facade/Bind.so
# XSLoader looks under auto/ for the loadable object
AUTO_SO = lib/auto/Facade/Bind/Bind.so
PM      = lib/Facade/Bind.pm

.PHONY: all clean test

all: $(AUTO_SO)

$(C): $(XS)
	$(PERL) -MExtUtils::ParseXS -e 'ExtUtils::ParseXS->new->process_file(filename => "$(XS)", output => "$(C)")'

$(O): $(C)
	$(CC) $(CFLAGS) -c $< -o $@

$(SO): $(O)
	$(CC) -shared -L$(LIB_DIR) -L$(NNG_LIB) $< -lfacade-bind -lnng -lpthread -Wl,-rpath,$(abspath $(LIB_DIR)) -o $@

$(AUTO_SO): $(SO)
	mkdir -p $(dir $@)
	cp $(SO) $@

clean:
	rm -f $(C) $(O) $(SO)
	rm -rf lib/auto

test: all
	LD_LIBRARY_PATH=$(LIB_DIR) PERL5LIB=lib $(PERL) t/test_bind.pl
