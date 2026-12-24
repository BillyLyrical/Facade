# test/c — installed-SDK smoke test.
#
# Builds ONLY against pkg-config (no facade-tree includes). Proves a
# third-party consumer can compile, link, and run against the frozen
# SDK under ~/.facade. Requires: make -C bindings/c install

CC          ?= gcc
CFLAGS      ?= -std=c99 -Wall -Wextra -pedantic -O2
FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

ifeq ($(shell pkg-config --exists facade-bind facade-face 2>/dev/null && echo yes),yes)
  CFLAGS += $(shell pkg-config --cflags facade-bind facade-face)
  CFLAGS += -DFACADE_LOG_TESTING
  LDLIBS += $(shell pkg-config --libs facade-bind facade-face)
else
  $(error facade-bind.pc / facade-face.pc not found — run: make -C bindings/c install)
endif

.PHONY: all test clean

all: test_cbind

test_cbind: test_cbind.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

test: test_cbind
	./test_cbind

clean:
	rm -f test_cbind
	rm -rf tmp/* log/*
