CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS = -L../../facade/lib -lfacade-bind -L../../facade/src/com -lipc -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
all: countdown

countdown: countdown.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: countdown
	cp countdown ~/bin/
	@id=$$(../../tools/identity.sh ~/bin/countdown); \
	mkdir -p ~/.facade/apps/$$id/blueprints; \
	cp countdown.face countdown2.face ~/.facade/apps/$$id/blueprints/

clean:
	rm -f countdown

.PHONY: all install clean
