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

CFLAGS  += -I$(FACADE_SDK_INC) $(FACADE_CFLAGS) \
           -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
# Debian libnewt-dev ships no newt.pc — link by name.
LDFLAGS += $(FACADE_LIBS) -lnewt -lslang

.PHONY: all clean

all: pewter

pewter: main.o pewter.o widget.o style.o capture.o png.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c pewter.h widget.h style.h capture.h
	$(CC) $(CFLAGS) -c $< -o $@

pewter.o: pewter.c pewter.h
	$(CC) $(CFLAGS) -c $< -o $@

widget.o: widget.c widget.h pewter.h
	$(CC) $(CFLAGS) -c $< -o $@

style.o: style.c style.h
	$(CC) $(CFLAGS) -c $< -o $@

capture.o: capture.c capture.h style.h font.h png.h
	$(CC) $(CFLAGS) -c $< -o $@

png.o: png.c png.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o pewter
