CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
SRC_DIR  = ../../facade/src
PARSE_DIR = $(SRC_DIR)/broker/parse

CFLAGS  += -I$(SRC_DIR) -I$(SRC_DIR)/facaded -I$(NNG_DIR)/include -DFACADE_LOG_TESTING
LDFLAGS += -L$(SRC_DIR)/com -lipc -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib -L$(NNG_DIR)/build -lnng -lpthread

PARSE_OBJS = $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/translate.o $(PARSE_DIR)/lookups.o

include ../../config.mk
.PHONY: all clean test test-blueprint test-face

all: test_face test_blueprint

test_face: test_facade.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test_blueprint: test_blueprint.c $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $< $(PARSE_OBJS) $(LDFLAGS)

test: test-face

test-face: test_face
	LD_LIBRARY_PATH="../../facade/lib:$(NNG_DIR)/build" ./test_face

test-blueprint: test_blueprint
	./test_blueprint

clean:
	rm -f test_face test_blueprint
