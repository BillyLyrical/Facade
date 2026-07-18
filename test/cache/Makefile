CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../facade/src -I../../facade/src/facaded -DFACADE_LOG_FILE -DFACADE_LOG_TESTING

STORE_OBJS = ../../facade/src/facaded/store/store.o \
             ../../facade/src/facaded/store/blueprint.o \
             ../../facade/src/facaded/store/face.o \
             ../../facade/src/facaded/store/i18n.o \
             ../../facade/src/facaded/store/cache.o \
             ../../facade/src/facaded/store/font.o

all: cache_test

cache_test: cache_test.o ../../facade/src/facaded/blueprint/cache.o $(STORE_OBJS) ../../facade/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

cache_test.o: cache_test.c ../../facade/src/facaded/blueprint/cache.h ../../facade/src/facaded/store/store.h ../../facade/src/sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

../../facade/src/facaded/blueprint/cache.o:
	$(MAKE) -C ../../facade/src/facaded/blueprint cache.o

../../facade/src/facaded/store/store.o:
	$(MAKE) -C ../../facade/src/facaded/store

../../facade/src/facaded/store/blueprint.o:
	$(MAKE) -C ../../facade/src/facaded/store

../../facade/src/facaded/store/face.o:
	$(MAKE) -C ../../facade/src/facaded/store

../../facade/src/facaded/store/i18n.o:
	$(MAKE) -C ../../facade/src/facaded/store

../../facade/src/facaded/store/cache.o:
	$(MAKE) -C ../../facade/src/facaded/store

../../facade/src/facaded/store/font.o:
	$(MAKE) -C ../../facade/src/facaded/store

../../facade/src/com/log.o:
	$(MAKE) -C ../../facade/src/com log.o

test: cache_test
	./cache_test

clean:
	rm -f *.o cache_test

.PHONY: all test clean
