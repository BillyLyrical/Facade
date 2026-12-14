CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-bind)
LDFLAGS += $(shell pkg-config --libs facade-bind) -ljansson

all: facade-acme

facade-acme: facade-acme.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: facade-acme
	cp facade-acme ~/bin/
	$(MAKE) -C ../../tools facade-identity
	@id=$$(../../tools/facade-identity ~/bin/facade-acme); \
	mkdir -p ~/.facade/apps/$$id/blueprints; \
	cp acme.face ~/.facade/apps/$$id/blueprints/

clean:
	rm -f facade-acme

.PHONY: all install clean
