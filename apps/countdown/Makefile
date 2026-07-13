CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DMASQUE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS = -L../../masque/lib -lmasque-bind -L../../masque/src/com -lipc -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.masque/lib

all: countdown

countdown: countdown.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: countdown
	cp countdown ~/bin/
	@id=$$(../tools/identity.sh ~/bin/countdown); \
	mkdir -p ~/.masque/apps/$$id/blueprints; \
	cp countdown.blueprint ~/.masque/apps/$$id/blueprints/

clean:
	rm -f countdown

.PHONY: all install clean
