CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

include ../../config.mk

CFLAGS  += -I$(RAYLIB_DIR)/src \
           -I../../facade/src -I../../facade/src/face -I$(NNG_DIR)/include \
           -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += -L../../facade/lib -lfacade-face -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread -L$(RAYLIB_DIR)/src -lraylib \
           -lGL -lm -lpthread -ldl -lrt -lX11
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

.PHONY: all clean

all: cockpit

cockpit: main.o cockpit.o widget.o stylesheet.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c cockpit.h widget.h
	$(CC) $(CFLAGS) -c $< -o $@

cockpit.o: cockpit.c cockpit.h
	$(CC) $(CFLAGS) -c $< -o $@

widget.o: widget.c widget.h cockpit.h
	$(CC) $(CFLAGS) -c $< -o $@

stylesheet.o: stylesheet.c cockpit.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o cockpit
