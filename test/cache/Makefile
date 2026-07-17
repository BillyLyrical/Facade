CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../masque/src -I../../masque/src/masqued -DMASQUE_LOG_FILE -DMASQUE_LOG_TESTING

STORE_OBJS = ../../masque/src/masqued/store/store.o \
             ../../masque/src/masqued/store/blueprint.o \
             ../../masque/src/masqued/store/facade.o \
             ../../masque/src/masqued/store/i18n.o \
             ../../masque/src/masqued/store/cache.o \
             ../../masque/src/masqued/store/font.o

all: cache_test

cache_test: cache_test.o ../../masque/src/masqued/blueprint/cache.o $(STORE_OBJS) ../../masque/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

cache_test.o: cache_test.c ../../masque/src/masqued/blueprint/cache.h ../../masque/src/masqued/store/store.h ../../masque/src/sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

../../masque/src/masqued/blueprint/cache.o:
	$(MAKE) -C ../../masque/src/masqued/blueprint cache.o

../../masque/src/masqued/store/store.o:
	$(MAKE) -C ../../masque/src/masqued/store

../../masque/src/masqued/store/blueprint.o:
	$(MAKE) -C ../../masque/src/masqued/store

../../masque/src/masqued/store/facade.o:
	$(MAKE) -C ../../masque/src/masqued/store

../../masque/src/masqued/store/i18n.o:
	$(MAKE) -C ../../masque/src/masqued/store

../../masque/src/masqued/store/cache.o:
	$(MAKE) -C ../../masque/src/masqued/store

../../masque/src/masqued/store/font.o:
	$(MAKE) -C ../../masque/src/masqued/store

../../masque/src/com/log.o:
	$(MAKE) -C ../../masque/src/com log.o

test: cache_test
	./cache_test

clean:
	rm -f *.o cache_test

.PHONY: all test clean
