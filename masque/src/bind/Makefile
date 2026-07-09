CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include

.PHONY: all clean install

all: libmasque-bind.so

install: libmasque-bind.so
	mkdir -p ~/.masque/lib
	cp libmasque-bind.so ~/.masque/lib/
	ldconfig ~/.masque/lib 2>/dev/null || true

libmasque-bind.so: bind.o
	$(CC) -shared -o $@ $^ -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread

bind.o: bind.c bind.h ../com/ipc_client.h ../masqued/masqued.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o *.so
