CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
# In-tree ops tool: SDK headers + installed lib (rpath in .pc).
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-face) \
           -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE \
           -DFACADE_LOG_FILE
LDFLAGS += $(shell pkg-config --libs facade-face) -ljansson

.PHONY: all clean install

all: facade-ctl

facade-ctl: facade-ctl.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: facade-ctl
	cp facade-ctl $(HOME)/bin/

clean:
	rm -f facade-ctl
