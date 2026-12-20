CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

CFLAGS  += -I.. -I$(NNG_DIR)/include -DFACADE_LOG_FILE -D_DEFAULT_SOURCE
LDFLAGS += -L../../lib -lfacade-broker -lfacade-bind \
           -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread
FACADE_HOME ?= $(HOME)/.facade
# rpath: installed home first, in-tree second (libnng.so ships in both).
# No $(NNG_LIB) — that is a build-tree path and dies on a deployed binary.
LDFLAGS += -Wl,-rpath,$(FACADE_HOME)/lib -Wl,-rpath,$(abspath ../../lib)

# Lint mode needs parse/validate/lint in-process (not exported by the .so).
PARSE_OBJS = ../broker/parse/parser.o ../broker/parse/validate.o \
             ../broker/parse/emitter.o ../broker/parse/translate.o \
             ../broker/parse/lookups.o ../broker/parse/lint.o

BIN = squiz

include ../../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
.PHONY: all clean

all: $(BIN)

$(BIN): squiz.o $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

squiz.o: squiz.c ../log.h ../broker/broker.h ../bind/bind.h ../com/wire.h ../broker/parse/parser.h ../broker/parse/lint.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o $(BIN)
