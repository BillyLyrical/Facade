CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-face) \
           $(shell pkg-config --cflags gtk+-3.0 libcmark) \
           -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += $(shell pkg-config --libs facade-face) \
           $(shell pkg-config --libs gtk+-3.0 libcmark)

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
