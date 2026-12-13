CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

CFLAGS  += -I../../facade/src -I../../facade/src/face -I$(NNG_DIR)/include \
           -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE \
           -DFACADE_LOG_FILE
LDFLAGS += -L../../facade/lib -lfacade-face -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread -ljansson
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib
LDFLAGS += -Wl,-rpath,$(abspath ../../facade/lib)

include ../../config.mk
.PHONY: all clean install

all: facade-ctl

facade-ctl: facade-ctl.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: facade-ctl
	cp facade-ctl $(HOME)/bin/

clean:
	rm -f facade-ctl
