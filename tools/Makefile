# tools/Makefile — small C helpers (not the spec perl pipeline; see facade/tools/)
# facade-identity stays here: facade manages ~/.facade/apps install for users;
# call ./tools/facade-identity or `make -C tools install` to put it in ~/bin.
CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
CFLAGS  += -I../facade/src

.PHONY: all install clean

all: facade-identity

facade-identity: identity.c ../facade/src/identity_hash.h ../facade/src/sha256.h
	$(CC) $(CFLAGS) -o $@ identity.c

# Optional — only if you want it on PATH.
install: facade-identity
	cp facade-identity $(HOME)/bin/

clean:
	rm -f facade-identity
