CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
# TRICKY: these -D flags must live in a `+=`, not the `?=` line above.
# Root `make` exports CFLAGS; a `?=` is skipped entirely when CFLAGS is
# already in the environment, which silently dropped flags on the
# left log_init() undeclared. Same class as the old `CFLAGS=` override bug.
CFLAGS  += -DFACADE_LOG_TESTING
SRC_DIR ?= ../../facade/src/com

CFLAGS  += -I$(NNG_DIR)/include -I$(SRC_DIR)
LDFLAGS += -L$(NNG_DIR)/build -lnng -lpthread -Wl,-rpath,$(NNG_DIR)/build

include ../../config.mk
.PHONY: all clean test

all: test_ipc

test_ipc: test_ipc.o $(SRC_DIR)/libipc.a
	$(CC) $(CFLAGS) $< -L$(SRC_DIR) -lipc -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib $(LDFLAGS) -o $@

test_ipc.o: test_ipc.c $(SRC_DIR)/ipc.h $(SRC_DIR)/ipc_server.h $(SRC_DIR)/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

# test_ipc writes its socket to $REPO/test/tmp/. Without REPO it resolves
# relative to cwd (test/com), so the bind fails with ENOENT.
test: test_ipc
	mkdir -p $(FACADE_ROOT)/test/tmp
	REPO=$(FACADE_ROOT) LD_LIBRARY_PATH=$(NNG_DIR)/build ./test_ipc

clean:
	rm -f *.o test_ipc
