CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
NNG_DIR ?= $(HOME)/dev/nng

CFLAGS  += -I../../facade/src -I../../facade/src/face -I$(NNG_DIR)/include \
           -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += -L../../facade/lib -lfacade-face -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread -lm
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

TARGET = dandy

all: $(TARGET)

$(TARGET): dandy.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(TARGET)

.PHONY: all clean
