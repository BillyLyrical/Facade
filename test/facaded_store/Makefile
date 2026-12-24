CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../.. -DFACADE_LOG_TESTING

STORE_OBJS = ../../facade/src/broker/store/store.o \
             ../../facade/src/broker/store/blueprint.o \
             ../../facade/src/broker/store/face.o \
             ../../facade/src/broker/store/i18n.o \
             ../../facade/src/broker/store/cache.o \
             ../../facade/src/broker/store/font.o \
             ../../facade/src/broker/store/log_policy.o

include ../../config.mk
all: store_test

store_test: store_test.o $(STORE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3 -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib

store_test.o: store_test.c ../../facade/src/broker/store/store.h ../../facade/src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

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

../../facade/lib/libfacade-log.so.$(FACADE_SDK_YEAR):
	$(MAKE) -C ../../facade/src/log

test: store_test
	./store_test

clean:
	rm -f *.o store_test

.PHONY: all test clean
