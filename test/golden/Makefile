CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
# TRICKY: these -D flags must live in a `+=`, not the `?=` line above.
# Root `make` exports CFLAGS; a `?=` is skipped entirely when CFLAGS is
# already in the environment, which silently dropped flags on the
CFLAGS  += -DFACADE_LOG_TESTING
SRC_DIR ?= ../../facade/src/com

CFLAGS  += -I$(SRC_DIR)
LDFLAGS += -L$(NNG_DIR)/build -lnng -lpthread -Wl,-rpath,$(NNG_DIR)/build

include ../../config.mk
.PHONY: all clean test

all: test_wire_trace

test_wire_trace: test_wire_trace.o $(SRC_DIR)/libipc.a
	$(CC) $(CFLAGS) $< -L$(SRC_DIR) -lipc -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib $(LDFLAGS) -o $@

test_wire_trace.o: test_wire_trace.c $(SRC_DIR)/wire.h $(SRC_DIR)/message.h
	$(CC) $(CFLAGS) -c $< -o $@

test: test_wire_trace
	mkdir -p tmp log
	./test_wire_trace

clean:
	rm -f *.o test_wire_trace
	rm -rf tmp/* log/*
