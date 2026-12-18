# Makefile — face_close one-shot FACE-side driver (window-surfaces gate)

CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC)
LDFLAGS += -L../../facade/lib -lfacade-face -lfacade-bind

all: face_close

face_close: face_close.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f face_close

.PHONY: all clean
