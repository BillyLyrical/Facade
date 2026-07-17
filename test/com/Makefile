CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DMASQUE_LOG_FILE -DMASQUE_LOG_TESTING
NNG_DIR ?= /home/masque/dev/nng
SRC_DIR ?= ../../masque/src/com

CFLAGS  += -I$(NNG_DIR)/include -I$(SRC_DIR)
LDFLAGS += -L$(NNG_DIR)/build -lnng -lpthread -Wl,-rpath,$(NNG_DIR)/build

.PHONY: all clean test

all: test_ipc

test_ipc: test_ipc.o $(SRC_DIR)/libipc.a
	$(CC) $(CFLAGS) $< -L$(SRC_DIR) -lipc $(LDFLAGS) -o $@

test_ipc.o: test_ipc.c $(SRC_DIR)/ipc.h $(SRC_DIR)/ipc_server.h $(SRC_DIR)/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

test: test_ipc
	LD_LIBRARY_PATH=$(NNG_DIR)/build ./test_ipc

clean:
	rm -f *.o test_ipc
