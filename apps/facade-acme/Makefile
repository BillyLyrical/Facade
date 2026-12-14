CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS = -L../../facade/lib -lfacade-bind -L../../facade/src/com -lipc -L$(NNG_DIR)/build -lnng -lpthread -ljansson
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
all: facade-acme

facade-acme: facade-acme.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: facade-acme
	cp facade-acme ~/bin/
	@id=$$(../../tools/identity.sh ~/bin/facade-acme); \
	mkdir -p ~/.facade/apps/$$id/blueprints; \
	cp acme.face ~/.facade/apps/$$id/blueprints/

clean:
	rm -f facade-acme

.PHONY: all install clean
