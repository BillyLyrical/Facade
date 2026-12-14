
CC      = gcc
CFLAGS  = -std=c99 -Wall -Wextra -pedantic -O2 \
          -I../../facade/src -I../../bindings/c \
          -I$(NNG_DIR)/include
LDFLAGS = -L../../facade/src/bind -lfacade-bind \
          -L../../facade/src/com -lipc \
          -L$(NNG_DIR)/build -lnng -lpthread \
          -Wl,-rpath,$(HOME)/.facade/lib -Wl,-rpath,$(NNG_DIR)/build

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
.PHONY: all test clean

all: test_cbind

test_cbind: test_cbind.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: test_cbind
	LD_LIBRARY_PATH=$(HOME)/.facade/lib:$(HOME)/dev/nng/build ./test_cbind

clean:
	rm -f test_cbind
