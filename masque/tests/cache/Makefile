CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../src -I../../src/masqued

STORE_OBJS = ../../src/masqued/store/store.o \
             ../../src/masqued/store/blueprint.o \
             ../../src/masqued/store/facade.o \
             ../../src/masqued/store/i18n.o \
             ../../src/masqued/store/cache.o

all: cache_test

cache_test: cache_test.o ../../src/masqued/blueprint/cache.o $(STORE_OBJS) ../../src/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

cache_test.o: cache_test.c ../../src/masqued/blueprint/cache.h ../../src/masqued/store/store.h ../../src/sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

../../src/masqued/blueprint/cache.o:
	$(MAKE) -C ../../src/masqued/blueprint cache.o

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

test: cache_test
	./cache_test

clean:
	rm -f *.o cache_test

.PHONY: all test clean
