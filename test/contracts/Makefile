CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2 -D_POSIX_C_SOURCE=200809L

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)

CFLAGS  += -I../../facade/src -I$(NNG_DIR)/include \
           -DFACADE_LOG_FILE -DFACADE_LOG_TESTING
LDFLAGS += -L../../facade/lib -lfacade-bind -lfacade-face \
           -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread \
           -Wl,-rpath,$(abspath ../../facade/lib) -Wl,-rpath,$(NNG_LIB)

.PHONY: all clean test

all: test_contracts

test_contracts: test_contracts.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: all
	./test_contracts

clean:
	rm -f test_contracts
	rm -rf tmp/* log/*
