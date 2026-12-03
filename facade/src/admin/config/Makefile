CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I.. -I../..

include ../../../../config.mk
all: config.o

config.o: config.c config.h ../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

../log.o: ../../log.h
	$(CC) $(CFLAGS) -c -x c -o $@ ../../log.h 2>/dev/null || true

clean:
	rm -f *.o

.PHONY: all clean

