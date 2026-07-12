CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../..

all: store.o

store.o: store.c store.h ../../log.h ../../sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o

.PHONY: all clean
