CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-bind) \
           -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L -D_GNU_SOURCE
LDFLAGS += $(shell pkg-config --libs facade-bind)

.PHONY: all clean install

all: visage

visage: main.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c
	$(CC) $(CFLAGS) -c $< -o $@

# Binary + blueprint under hashed identity; symlink short name for the app loader.
install: visage
	cp visage ~/bin/
	$(MAKE) -C ../../tools facade-identity
	@id=$$(../../tools/facade-identity ~/bin/visage); \
	mkdir -p ~/.facade/apps/$$id; \
	cp visage.face ~/.facade/apps/$$id/; \
	ln -sfn $$id ~/.facade/apps/visage; \
	echo "installed $$id"

clean:
	rm -f *.o visage
