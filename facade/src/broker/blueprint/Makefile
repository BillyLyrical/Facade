CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

CFLAGS  += -I../.. -I$(NNG_DIR)/include

include ../../../../config.mk
.PHONY: all clean

all: blueprint.o cache.o identity.o

blueprint.o: blueprint.c blueprint.h ../store/store.h ../../sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

cache.o: cache.c cache.h ../store/store.h ../../sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

identity.o: identity.c blueprint.h ../../identity_hash.h ../../sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o
