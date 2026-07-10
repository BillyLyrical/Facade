CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include -DMASQUE_LOG_IPC=1 -D_POSIX_C_SOURCE=199309L

.PHONY: all clean

all: libmasque-bind.so

libmasque-bind.so: bind.o
	$(CC) -shared -o $@ $^ -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread

bind.o: bind.c bind.h ../com/ipc_client.h ../masqued/masqued.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o *.so
