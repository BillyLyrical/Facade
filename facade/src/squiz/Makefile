CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include -DFACADE_LOG_FILE -D_DEFAULT_SOURCE
LDFLAGS += -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

PARSE_OBJS = ../facaded/parse/parser.o ../facaded/parse/validate.o \
             ../facaded/parse/emitter.o ../facaded/parse/translate.o \
             ../facaded/parse/lookups.o ../facaded/parse/lint.o

BIN = squiz

.PHONY: all clean

all: $(BIN)

$(BIN): squiz.o $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

squiz.o: squiz.c ../log.h ../com/wire.h ../com/ipc.h ../com/ipc_server.h ../com/ipc_client.h ../facaded/parse/parser.h ../facaded/parse/lint.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o $(BIN)
