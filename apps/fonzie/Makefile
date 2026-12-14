CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L $(shell pkg-config --cflags MagickWand)

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-bind)
LDFLAGS += $(shell pkg-config --libs facade-bind) -lfontconfig $(shell pkg-config --libs MagickWand)

all: fonzie

fonzie: main.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: fonzie
	cp fonzie ~/bin/

clean:
	rm -f fonzie

.PHONY: all install clean
