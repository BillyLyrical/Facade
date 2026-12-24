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
# tk gives -I/usr/include/tcl8.6 and links tk8.6 + tcl8.6.
# GFM (tables, strikethrough): libcmark-gfm has a .pc; the extensions
# library ships no .pc on Debian, so link it by name.
CFLAGS  += -I$(FACADE_SDK_INC) $(FACADE_CFLAGS) \
           $(shell pkg-config --cflags tk libcmark-gfm libpng x11) \
           -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += $(FACADE_LIBS) \
           $(shell pkg-config --libs tk libcmark-gfm libpng x11) \
           -lcmark-gfm-extensions

.PHONY: all clean

all: trinket

trinket: main.o trinket.o widget.o markdown.o script.o capture.o style.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c trinket.h widget.h capture.h style.h
	$(CC) $(CFLAGS) -c $< -o $@

trinket.o: trinket.c trinket.h
	$(CC) $(CFLAGS) -c $< -o $@

widget.o: widget.c widget.h trinket.h
	$(CC) $(CFLAGS) -c $< -o $@

markdown.o: markdown.c trinket.h
	$(CC) $(CFLAGS) -c $< -o $@

script.o: script.c trinket.h
	$(CC) $(CFLAGS) -c $< -o $@

capture.o: capture.c capture.h trinket.h
	$(CC) $(CFLAGS) -c $< -o $@

style.o: style.c style.h trinket.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o trinket
