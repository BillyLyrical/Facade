CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2 -D_POSIX_C_SOURCE=200809L

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC)
LDFLAGS += -L../../facade/lib -lfacade-face \
           -L../../facade/src/com -lipc -lfacade-log \
           -L$(NNG_LIB) -lnng -lpthread \
           -Wl,-rpath,$(abspath ../../facade/lib) -Wl,-rpath,$(NNG_LIB)

.PHONY: all test clean

all: tmp/mid_replace_take tmp/observe_close

tmp/mid_replace_take: mid_replace_take.c
	@mkdir -p tmp log
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

tmp/observe_close: observe_close.c
	@mkdir -p tmp log
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: all
	./test_ctl.py

clean:
	rm -f tmp/mid_replace_take tmp/observe_close
	rm -rf tmp/* log/*
