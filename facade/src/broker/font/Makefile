CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../.. -fPIC
LIBS = -lfontconfig

include ../../../../config.mk
all: font.o

font.o: font.c font.h ../../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o

.PHONY: all clean
