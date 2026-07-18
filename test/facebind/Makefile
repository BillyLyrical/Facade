CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DFACADE_LOG_FILE -DFACADE_LOG_TESTING
NNG_DIR ?= $(HOME)/dev/nng

CFLAGS  += -I../../facade/src -I$(NNG_DIR)/include
LDFLAGS += -L../../facade/src/com -lipc -L$(NNG_DIR)/build -lnng -lpthread

.PHONY: all clean test

all: test_bind_face mock_face

test_bind_face: test_bind_face.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

mock_face: mock_face.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: test_bind_face mock_face
	LD_LIBRARY_PATH="$(HOME)/.facade/lib:$(HOME)/dev/nng/build" ./test_bind_face

clean:
	rm -f test_bind_face mock_face
