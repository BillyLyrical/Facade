CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../masque/src -I../../masque/src/masqued -DMASQUE_LOG_FILE -DMASQUE_LOG_TESTING

STORE_OBJS = ../../masque/src/masqued/store/store.o \
             ../../masque/src/masqued/store/blueprint.o \
             ../../masque/src/masqued/store/facade.o \
             ../../masque/src/masqued/store/i18n.o \
             ../../masque/src/masqued/store/cache.o \
             ../../masque/src/masqued/store/font.o

all: blueprint_test

blueprint_test: blueprint_test.o ../../masque/src/masqued/blueprint/blueprint.o $(STORE_OBJS) ../../masque/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

blueprint_test.o: blueprint_test.c ../../masque/src/masqued/blueprint/blueprint.h ../../masque/src/masqued/store/store.h ../../masque/src/sha256.h ../../masque/src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../masque/src/masqued/blueprint/blueprint.o:
	$(MAKE) -C ../../masque/src/masqued/blueprint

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

test: blueprint_test
	./blueprint_test

clean:
	rm -f *.o blueprint_test
	rm -rf /home/masque/dev/Masque/test/tmp/.masque/apps

.PHONY: all test clean
