CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/facade/dev/nng

CFLAGS  += -I../.. -I$(NNG_DIR)/include

.PHONY: all clean

all: blueprint.o cache.o

blueprint.o: blueprint.c blueprint.h ../store/store.h ../../sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

cache.o: cache.c cache.h ../store/store.h ../../sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o
