CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../facade/src
PARSE_DIR = ../../facade/src/broker/parse
PARSE_OBJS = $(PARSE_DIR)/parser.o $(PARSE_DIR)/lookups.o \
             $(PARSE_DIR)/macro_serialize.o $(PARSE_DIR)/macro_registry.o \
             $(PARSE_DIR)/macro_expand.o $(PARSE_DIR)/macro_expand_pass.o

include ../../config.mk
all: test_fonzie

test_fonzie: test_fonzie.o $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_fonzie.o: test_fonzie.c
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f test_fonzie test_fonzie.o

.PHONY: all clean
