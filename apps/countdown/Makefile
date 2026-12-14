CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-bind)
LDFLAGS += $(shell pkg-config --libs facade-bind)

all: countdown

countdown: countdown.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: countdown
	cp countdown ~/bin/
	$(MAKE) -C ../../tools facade-identity
	@id=$$(../../tools/facade-identity ~/bin/countdown); \
	mkdir -p ~/.facade/apps/$$id/blueprints; \
	cp countdown.face countdown2.face ~/.facade/apps/$$id/blueprints/

clean:
	rm -f countdown

.PHONY: all install clean
