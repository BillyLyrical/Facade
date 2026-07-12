CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../..

STORE_OBJS = ../../src/masqued/store/store.o \
             ../../src/masqued/store/blueprint.o \
             ../../src/masqued/store/facade.o \
             ../../src/masqued/store/i18n.o \
             ../../src/masqued/store/cache.o

all: store_test

store_test: store_test.o $(STORE_OBJS) ../../src/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

store_test.o: store_test.c ../../src/masqued/store/store.h ../../src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../src/masqued/store/store.o:
	$(MAKE) -C ../../src/masqued/store

../../src/masqued/store/blueprint.o:
	$(MAKE) -C ../../src/masqued/store

../../src/masqued/store/facade.o:
	$(MAKE) -C ../../src/masqued/store

../../src/masqued/store/i18n.o:
	$(MAKE) -C ../../src/masqued/store

../../src/masqued/store/cache.o:
	$(MAKE) -C ../../src/masqued/store

../../src/log.o: ../../src/log.h
	cd ../.. && $(CC) $(CFLAGS) -c -x c -o src/log.o src/log.h 2>/dev/null || true

test: store_test
	./store_test

clean:
	rm -f *.o store_test /home/masque/dev/tmp/masque_store_test.db

.PHONY: all test clean
