CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
NNG_DIR ?= $(HOME)/dev/nng

CFLAGS  += -I../../masque/src -I../../masque/src/face -I$(NNG_DIR)/include \
           -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += -L../../masque/lib -lmasque-face -L../../masque/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread -lm
LDFLAGS += -Wl,-rpath,$(HOME)/.masque/lib

TARGET = dandy

all: $(TARGET)

$(TARGET): dandy.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(TARGET)

.PHONY: all clean
