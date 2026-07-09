CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../..

all: store_test

store_test: store_test.o ../../src/store/store.o ../../src/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

store_test.o: store_test.c ../../src/store/store.h ../../src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../src/store/store.o: ../../src/store/store.c ../../src/store/store.h ../../src/log.h
	cd ../.. && $(CC) $(CFLAGS) -c src/store/store.c -o src/store/store.o

../../src/log.o: ../../src/log.h
	cd ../.. && $(CC) $(CFLAGS) -c -x c -o src/log.o src/log.h 2>/dev/null || true

test: store_test
	./store_test

clean:
	rm -f *.o store_test /home/masque/dev/tmp/masque_store_test.db

.PHONY: all test clean
