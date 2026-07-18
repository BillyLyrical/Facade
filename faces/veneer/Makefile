CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
NNG_DIR ?= $(HOME)/dev/nng

CFLAGS  += $(shell pkg-config --cflags gtk+-3.0 libcmark) \
           -I../../facade/src -I../../facade/src/face -I$(NNG_DIR)/include \
           -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += -L../../facade/lib -lfacade-face -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread \
           $(shell pkg-config --libs gtk+-3.0 libcmark)
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

.PHONY: all clean

all: veneer

veneer: main.o veneer.o widget.o stylesheet.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c veneer.h widget.h
	$(CC) $(CFLAGS) -c $< -o $@

veneer.o: veneer.c veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

widget.o: widget.c widget.h veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

stylesheet.o: stylesheet.c veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o veneer
