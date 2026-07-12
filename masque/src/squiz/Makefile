CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include -DMASQUE_LOG_FILE -D_DEFAULT_SOURCE
LDFLAGS += -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.masque/lib

PARSE_OBJS = ../masqued/parse/parser.o ../masqued/parse/validate.o \
             ../masqued/parse/emitter.o ../masqued/parse/translate.o \
             ../masqued/parse/lookups.o ../masqued/parse/lint.o

BIN = squiz

.PHONY: all clean

all: $(BIN)

$(BIN): squiz.o $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

squiz.o: squiz.c ../log.h ../com/wire.h ../com/ipc.h ../com/ipc_server.h ../com/ipc_client.h ../masqued/parse/parser.h ../masqued/parse/lint.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o $(BIN)
