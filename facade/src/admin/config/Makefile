CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I.. -I../..

include ../../../../config.mk
all: config.o

config.o: config.c config.h ../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o

.PHONY: all clean

