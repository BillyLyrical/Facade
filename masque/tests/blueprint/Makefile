CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../src -I../../src/masqued

all: blueprint_test

blueprint_test: blueprint_test.o ../../src/masqued/blueprint/blueprint.o ../../src/masqued/store/store.o ../../src/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

blueprint_test.o: blueprint_test.c ../../src/masqued/blueprint/blueprint.h ../../src/masqued/store/store.h ../../src/sha256.h ../../src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../src/masqued/blueprint/blueprint.o:
	$(MAKE) -C ../../src/masqued/blueprint

../../src/masqued/store/store.o:
	$(MAKE) -C ../../src/masqued/store

../../src/log.o: ../../src/log.h
	cd ../.. && $(CC) $(CFLAGS) -c -x c -o src/log.o src/log.h 2>/dev/null || true

test: blueprint_test
	./blueprint_test

clean:
	rm -f *.o blueprint_test
	rm -rf /home/masque/dev/Masque/tests/tmp/.masque/apps

.PHONY: all test clean
