CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../masque/src -I../../masque/src/masqued -DMASQUE_LOG_FILE -DMASQUE_LOG_TESTING

all: squiz_test

squiz_test: squiz_test.o ../../masque/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^

squiz_test.o: squiz_test.c ../test_helpers.h ../../masque/src/log.h
	$(CC) $(CFLAGS) -c $< -o $@

../../masque/src/com/log.o:
	$(MAKE) -C ../../masque/src/com log.o

test: squiz_test
	./squiz_test

clean:
	rm -f *.o squiz_test
	rm -rf tmp/

.PHONY: all test clean
