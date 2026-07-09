CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I..

all: config_test

config_test: config_test.o config.o ../log.o
	$(CC) $(CFLAGS) -o $@ $^

config_test.o: config_test.c config.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

config.o: config.c config.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

../log.o: ../log.h
	$(CC) $(CFLAGS) -c -x c -o $@ ../log.h 2>/dev/null || true

test: config_test
	./config_test

clean:
	rm -f *.o config_test

.PHONY: all test clean
