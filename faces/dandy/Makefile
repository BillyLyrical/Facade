CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
ifneq ($(shell pkg-config --exists facade-face 2>/dev/null && echo yes),yes)
  FACADE_CFLAGS :=
  FACADE_LIBS   := -L$(FACADE_ROOT)/facade/lib -lfacade-face \
                   -L$(FACADE_ROOT)/facade/src/com -lipc \
                   -Wl,-rpath,$(FACADE_HOME)/lib \
                   -Wl,-rpath,$(FACADE_ROOT)/facade/lib
else
  FACADE_CFLAGS := $(shell pkg-config --cflags facade-face)
  FACADE_LIBS   := $(shell pkg-config --libs facade-face)
endif

CFLAGS  += -I$(FACADE_SDK_INC) $(FACADE_CFLAGS) \
           $(shell pkg-config --cflags webkit2gtk-4.1) \
           -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += $(FACADE_LIBS) $(shell pkg-config --libs webkit2gtk-4.1)

.PHONY: all clean

all: dandy

dandy: dandy.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f dandy
