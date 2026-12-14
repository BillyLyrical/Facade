CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS = -L../../facade/lib -lfacade-bind -L../../facade/src/com -lipc -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
all: hello

hello: main.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: hello
	cp hello ~/bin/
	mkdir -p ~/.facade/apps/hello
	cp hello.face ~/.facade/apps/hello/

clean:
	rm -f hello

.PHONY: all install clean
