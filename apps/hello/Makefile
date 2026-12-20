CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
ifneq ($(shell pkg-config --exists facade-bind 2>/dev/null && echo yes),yes)
  FACADE_CFLAGS :=
  FACADE_LIBS   := -L$(FACADE_ROOT)/facade/lib -lfacade-bind \
                   -L$(FACADE_ROOT)/facade/src/com -lipc \
                   -Wl,-rpath,$(FACADE_HOME)/lib \
                   -Wl,-rpath,$(FACADE_ROOT)/facade/lib
else
  FACADE_CFLAGS := $(shell pkg-config --cflags facade-bind)
  FACADE_LIBS   := $(shell pkg-config --libs facade-bind)
endif
# Live tree headers win over the installed snapshot when both exist.
CFLAGS  += -I$(FACADE_SDK_INC) $(FACADE_CFLAGS)
LDFLAGS += $(FACADE_LIBS)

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
