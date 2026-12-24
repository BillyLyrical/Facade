CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2 -D_POSIX_C_SOURCE=200809L

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC) -I../../facade/src \
          -DFACADE_LOG_FILE -DFACADE_LOG_TESTING

LDFLAGS += -L../../facade/lib -lfacade-bind \
           -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread \
           -Wl,-rpath,$(abspath ../../facade/lib) -Wl,-rpath,$(NNG_LIB)

.PHONY: all clean test

all: test_net_policy

test_net_policy: test_net_policy.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: all
	./test_net_policy

clean:
	rm -f test_net_policy
	rm -rf tmp/* log/*
