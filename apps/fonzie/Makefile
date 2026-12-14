CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L $(shell pkg-config --cflags MagickWand)
LDFLAGS = -L../../facade/lib -lfacade-bind -L../../facade/src/com -lipc -L$(NNG_DIR)/build -lnng -lpthread -lfontconfig $(shell pkg-config --libs MagickWand)
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
all: fonzie

fonzie: main.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: fonzie
	cp fonzie ~/bin/

clean:
	rm -f fonzie

.PHONY: all install clean
