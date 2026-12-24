CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../facade/src -I../../facade/src/facaded -DFACADE_LOG_TESTING

STORE_OBJS = ../../facade/src/broker/store/store.o \
             ../../facade/src/broker/store/blueprint.o \
             ../../facade/src/broker/store/face.o \
             ../../facade/src/broker/store/i18n.o \
             ../../facade/src/broker/store/cache.o \
             ../../facade/src/broker/store/font.o \
             ../../facade/src/broker/store/log_policy.o

include ../../config.mk
all: blueprint_test

blueprint_test: blueprint_test.o ../../facade/src/broker/blueprint/blueprint.o ../../facade/src/broker/blueprint/identity.o $(STORE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3 -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib

blueprint_test.o: blueprint_test.c ../../facade/src/broker/blueprint/blueprint.h ../../facade/src/broker/store/store.h ../../facade/src/sha256.h ../../facade/src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../facade/src/broker/blueprint/blueprint.o:
	$(MAKE) -C ../../facade/src/broker/blueprint

../../facade/src/broker/blueprint/identity.o:
	$(MAKE) -C ../../facade/src/broker/blueprint

../../facade/src/broker/store/store.o:
	$(MAKE) -C ../../facade/src/broker/store

../../facade/src/broker/store/blueprint.o:
	$(MAKE) -C ../../facade/src/broker/store

../../facade/src/broker/store/face.o:
	$(MAKE) -C ../../facade/src/broker/store

../../facade/src/broker/store/i18n.o:
	$(MAKE) -C ../../facade/src/broker/store

../../facade/src/broker/store/cache.o:
	$(MAKE) -C ../../facade/src/broker/store

../../facade/src/broker/store/font.o:
	$(MAKE) -C ../../facade/src/broker/store

../../facade/src/broker/store/log_policy.o:
	$(MAKE) -C ../../facade/src/broker/store

test: blueprint_test ../../tools/facade-identity
	./blueprint_test

../../tools/facade-identity:
	$(MAKE) -C ../../tools facade-identity

clean:
	rm -f *.o blueprint_test
	rm -rf tmp/.facade/apps

.PHONY: all test clean
