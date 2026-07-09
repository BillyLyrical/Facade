CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I../.. -I$(NNG_DIR)/include

.PHONY: all clean

all: i18n.o

i18n.o: i18n.c i18n.h ../store/store.h ../parse/parser.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o
