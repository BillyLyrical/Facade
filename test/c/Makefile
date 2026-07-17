CC      = gcc
CFLAGS  = -std=c99 -Wall -Wextra -pedantic -O2 \
          -I../../masque/src -I../../bindings/c \
          -I/home/masque/dev/nng/include
LDFLAGS = -L../../masque/src/bind -lmasque-bind \
          -L../../masque/src/com -lipc \
          -L/home/masque/dev/nng/build -lnng -lpthread \
          -Wl,-rpath,$(HOME)/.masque/lib -Wl,-rpath,$(HOME)/dev/nng/build

.PHONY: all test clean

all: test_cbind

test_cbind: test_cbind.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: test_cbind
	LD_LIBRARY_PATH=$(HOME)/.masque/lib:$(HOME)/dev/nng/build ./test_cbind

clean:
	rm -f test_cbind
