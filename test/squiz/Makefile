CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../facade/src -I../../facade/src/facaded -DFACADE_LOG_FILE -DFACADE_LOG_TESTING

include ../../config.mk
all: squiz_test

squiz_test: squiz_test.o ../../facade/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^

squiz_test.o: squiz_test.c ../test_helpers.h ../../facade/src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../facade/src/com/log.o:
	$(MAKE) -C ../../facade/src/com log.o

test: squiz_test
	./squiz_test

clean:
	rm -f *.o squiz_test
	rm -rf tmp/

.PHONY: all test clean
