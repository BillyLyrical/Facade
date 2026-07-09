CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include

.PHONY: all clean

all: libmasque-face.so

libmasque-face.so: face.o
	$(CC) -shared -o $@ $^ -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread

face.o: face.c face.h ../com/ipc_client.h ../com/ipc_server.h ../masqued/masqued.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o *.so
