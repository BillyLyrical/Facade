# Makefile — switch_face one-shot admin driver (face-swap gate)
# Links the in-tree libfacade-bind — same library visage drives.

CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC)
LDFLAGS += -L../../facade/lib -lfacade-bind

all: switch_face

switch_face: switch_face.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f switch_face

.PHONY: all clean
