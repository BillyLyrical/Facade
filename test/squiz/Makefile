CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../facade/src -I../../facade/src/facaded -DFACADE_LOG_TESTING

include ../../config.mk
all: squiz_test

squiz_test: squiz_test.o
	$(CC) $(CFLAGS) -o $@ $^ -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib

squiz_test.o: squiz_test.c ../test_helpers.h ../../facade/src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

test: squiz_test
	./squiz_test

clean:
	rm -f *.o squiz_test
	rm -rf tmp/

.PHONY: all test clean
