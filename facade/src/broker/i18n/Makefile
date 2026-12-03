CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

CFLAGS  += -I../.. -I$(NNG_DIR)/include

include ../../../../config.mk
.PHONY: all clean

all: i18n.o import.o

i18n.o: i18n.c i18n.h ../store/store.h ../parse/parser.h
	$(CC) $(CFLAGS) -c $< -o $@

import.o: import.c import.h ../store/store.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o
