CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../src -I../../src/masqued

STORE_OBJS = ../../src/masqued/store/store.o \
             ../../src/masqued/store/blueprint.o \
             ../../src/masqued/store/facade.o \
             ../../src/masqued/store/i18n.o \
             ../../src/masqued/store/cache.o \
             ../../src/masqued/store/font.o

all: blueprint_test

blueprint_test: blueprint_test.o ../../src/masqued/blueprint/blueprint.o $(STORE_OBJS) ../../src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

blueprint_test.o: blueprint_test.c ../../src/masqued/blueprint/blueprint.h ../../src/masqued/store/store.h ../../src/sha256.h ../../src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../src/masqued/blueprint/blueprint.o:
	$(MAKE) -C ../../src/masqued/blueprint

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

../../src/masqued/store/font.o:
	$(MAKE) -C ../../src/masqued/store

../../src/com/log.o:
	$(MAKE) -C ../../src/com log.o

test: blueprint_test
	./blueprint_test

clean:
	rm -f *.o blueprint_test
	rm -rf /home/masque/dev/Masque/tests/tmp/.masque/apps

.PHONY: all test clean
