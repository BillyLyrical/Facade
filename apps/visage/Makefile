CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

CFLAGS  += -I../../facade/src -I../../facade/src/bind -I$(NNG_DIR)/include \
           -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L -D_GNU_SOURCE
LDFLAGS += -L../../facade/lib -lfacade-bind -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
.PHONY: all clean install

all: visage

visage: main.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c
	$(CC) $(CFLAGS) -c $< -o $@

# Binary + blueprint under hashed identity; symlink short name for the app loader.
install: visage
	cp visage ~/bin/
	@id=$$(../../tools/identity.sh ~/bin/visage); \
	mkdir -p ~/.facade/apps/$$id; \
	cp visage.face ~/.facade/apps/$$id/; \
	ln -sfn $$id ~/.facade/apps/visage; \
	echo "installed $$id"

clean:
	rm -f *.o visage
