CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DMASQUE_LOG_FILE -DMASQUE_LOG_TESTING
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I../../masque/src -I$(NNG_DIR)/include
LDFLAGS += -L../../masque/src/com -lipc -L$(NNG_DIR)/build -lnng -lpthread

.PHONY: all clean test

all: test_bind_face mock_face

test_bind_face: test_bind_face.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

mock_face: mock_face.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: test_bind_face mock_face
	LD_LIBRARY_PATH="$(HOME)/.masque/lib:$(HOME)/dev/nng/build" ./test_bind_face

clean:
	rm -f test_bind_face mock_face
