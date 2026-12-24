CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
ifneq ($(shell pkg-config --exists facade-face 2>/dev/null && echo yes),yes)
  FACADE_CFLAGS :=
  FACADE_LIBS   := -L$(FACADE_ROOT)/facade/lib -lfacade-face -lfacade-log \
                   -L$(FACADE_ROOT)/facade/src/com -lipc \
                   -Wl,-rpath,$(FACADE_HOME)/lib \
                   -Wl,-rpath,$(FACADE_ROOT)/facade/lib
else
  FACADE_CFLAGS := $(shell pkg-config --cflags facade-face)
  FACADE_LIBS   := $(shell pkg-config --libs facade-face)
endif
# GFM (tables, strikethrough): libcmark-gfm has a .pc; the extensions
# library ships no .pc on Debian, so link it by name.
CFLAGS  += -I$(FACADE_SDK_INC) $(FACADE_CFLAGS) \
           $(shell pkg-config --cflags gtk+-3.0 libcmark-gfm) \
           -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += $(FACADE_LIBS) \
           $(shell pkg-config --libs gtk+-3.0 libcmark-gfm) \
           -lcmark-gfm-extensions

.PHONY: all clean

all: veneer

veneer: main.o veneer.o widget.o stylesheet.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c veneer.h widget.h
	$(CC) $(CFLAGS) -c $< -o $@

veneer.o: veneer.c veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

widget.o: widget.c widget.h veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

stylesheet.o: stylesheet.c veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o veneer
