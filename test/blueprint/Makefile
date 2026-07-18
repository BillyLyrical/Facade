CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../facade/src -I../../facade/src/facaded -DFACADE_LOG_FILE -DFACADE_LOG_TESTING

STORE_OBJS = ../../facade/src/facaded/store/store.o \
             ../../facade/src/facaded/store/blueprint.o \
             ../../facade/src/facaded/store/face.o \
             ../../facade/src/facaded/store/i18n.o \
             ../../facade/src/facaded/store/cache.o \
             ../../facade/src/facaded/store/font.o

all: blueprint_test

blueprint_test: blueprint_test.o ../../facade/src/facaded/blueprint/blueprint.o $(STORE_OBJS) ../../facade/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

blueprint_test.o: blueprint_test.c ../../facade/src/facaded/blueprint/blueprint.h ../../facade/src/facaded/store/store.h ../../facade/src/sha256.h ../../facade/src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../facade/src/facaded/blueprint/blueprint.o:
	$(MAKE) -C ../../facade/src/facaded/blueprint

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

test: blueprint_test
	./blueprint_test

clean:
	rm -f *.o blueprint_test
	rm -rf tmp/.facade/apps

.PHONY: all test clean
