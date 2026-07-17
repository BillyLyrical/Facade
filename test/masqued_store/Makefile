CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../.. -DMASQUE_LOG_FILE -DMASQUE_LOG_TESTING

STORE_OBJS = ../../masque/src/masqued/store/store.o \
             ../../masque/src/masqued/store/blueprint.o \
             ../../masque/src/masqued/store/facade.o \
             ../../masque/src/masqued/store/i18n.o \
             ../../masque/src/masqued/store/cache.o \
             ../../masque/src/masqued/store/font.o

all: store_test

store_test: store_test.o $(STORE_OBJS) ../../masque/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

store_test.o: store_test.c ../../masque/src/masqued/store/store.h ../../masque/src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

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

test: store_test
	./store_test

clean:
	rm -f *.o store_test /home/masque/dev/tmp/masque_store_test.db

.PHONY: all test clean
