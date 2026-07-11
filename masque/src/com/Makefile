CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I$(NNG_DIR)/include -DMASQUE_LOG_IPC=1 -DMASQUE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS += -L$(NNG_DIR)/build -lnng -lpthread

.PHONY: all clean nng

all: libipc.a

libipc.a: ipc.o ipc_server.o ipc_client.o log.o
	ar rcs $@ $^

ipc.o: ipc.c ipc.h
	$(CC) $(CFLAGS) -c $< -o $@

ipc_server.o: ipc_server.c ipc_server.h ipc.h
	$(CC) $(CFLAGS) -c $< -o $@

ipc_client.o: ipc_client.c ipc_client.h ipc.h
	$(CC) $(CFLAGS) -c $< -o $@

log.o: log.c
	$(CC) $(CFLAGS) -c $< -o $@

nng:
	cd $(NNG_DIR) && mkdir -p build && cd build && cmake .. -DCMAKE_BUILD_TYPE=Release && make -j$$(nproc)

clean:
	rm -f *.o libipc.a
