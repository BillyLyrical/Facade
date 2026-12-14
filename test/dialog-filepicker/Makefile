CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
SRC_DIR  = ../../facade/src
PARSE_DIR = $(SRC_DIR)/broker/parse

CFLAGS  += -I$(SRC_DIR) -I$(SRC_DIR)/facaded -I$(NNG_DIR)/include
LDFLAGS += -L$(SRC_DIR)/com -lipc -L$(NNG_DIR)/build -lnng -lpthread

PARSE_OBJS = $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/translate.o $(PARSE_DIR)/lookups.o

include ../../config.mk
.PHONY: all clean test-parse test-render test

all: test_dialog_filepicker test_dialog_render

test_dialog_filepicker: test_dialog_filepicker.c $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $< $(PARSE_OBJS) $(LDFLAGS)

test_dialog_render: test_dialog_render.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test-parse: test_dialog_filepicker
	./test_dialog_filepicker

test-render: test_dialog_render
	./test_dialog_render $(shell echo unix://$$HOME/dev/tmp/dialog-fp-test/sock/broker.sock)

test: test-parse

clean:
	rm -f test_dialog_filepicker test_dialog_render
