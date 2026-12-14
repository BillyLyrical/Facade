CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
# Live tree headers win over the installed snapshot when both exist.
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-bind)
LDFLAGS += $(shell pkg-config --libs facade-bind)

all: hello

hello: main.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: hello
	cp hello ~/bin/
	mkdir -p ~/.facade/apps/hello
	cp hello.face ~/.facade/apps/hello/

clean:
	rm -f hello

.PHONY: all install clean
