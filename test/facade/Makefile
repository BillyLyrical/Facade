CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= $(HOME)/dev/nng
SRC_DIR  = ../../masque/src
PARSE_DIR = $(SRC_DIR)/masqued/parse

CFLAGS  += -I$(SRC_DIR) -I$(SRC_DIR)/masqued -I$(NNG_DIR)/include
LDFLAGS += -L$(SRC_DIR)/com -lipc -L$(NNG_DIR)/build -lnng -lpthread

PARSE_OBJS = $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/translate.o $(PARSE_DIR)/lookups.o

.PHONY: all clean test test-blueprint test-facade

all: test_facade test_blueprint

test_facade: test_facade.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test_blueprint: test_blueprint.c $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $< $(PARSE_OBJS) $(LDFLAGS)

test: test-facade

test-facade: test_facade
	LD_LIBRARY_PATH="$(HOME)/dev/Masque/masque/lib:$(NNG_DIR)/build" ./test_facade

test-blueprint: test_blueprint
	./test_blueprint

clean:
	rm -f test_facade test_blueprint
	rm -rf $(HOME)/dev/tmp/masque-facade-test
