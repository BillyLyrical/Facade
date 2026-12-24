CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -D_POSIX_C_SOURCE=200809L
# TRICKY: put -D flags in += — root `make` exports CFLAGS and a ?= is skipped.
CFLAGS  += -DFACADE_LOG_TESTING
BIND_DIR = ../../facade/src/bind
LOG_SRC  = ../../facade/src/log/log.c

include ../../config.mk

.PHONY: all clean test

all: test_bind_defaults

test_bind_defaults: test_bind_defaults.o $(BIND_DIR)/bind.o $(BIND_DIR)/bind_recv.o $(BIND_DIR)/bind_admin.o ../../facade/src/state/bind_sm.o log_test.o
	$(CC) $(CFLAGS) -o $@ $^ -L../../facade/src/com -lipc -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib -L$(NNG_LIB) -lnng -lpthread

test_bind_defaults.o: test_bind_defaults.c
	$(CC) $(CFLAGS) -I$(BIND_DIR) -I../../facade/sdk/2025/include -c $< -o $@

log_test.o: $(LOG_SRC)
	$(CC) $(CFLAGS) -c $< -o $@

test: test_bind_defaults
	mkdir -p log tmp
	./test_bind_defaults

clean:
	rm -f *.o test_bind_defaults
