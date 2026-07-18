CC      ?= gcc
CXX     ?= g++
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
NNG_DIR ?= $(HOME)/dev/nng
CLAY_DIR = $(HOME)/dev/clay
RAYLIB_DIR = $(HOME)/dev/raylib/src

CFLAGS  += -I$(CLAY_DIR) -I$(CLAY_DIR)/renderers/raylib -I$(RAYLIB_DIR) \
           -I../../facade/src -I../../facade/src/face -I$(NNG_DIR)/include \
           -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS += -L../../facade/lib -lfacade-face -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread -L$(RAYLIB_DIR) -lraylib \
           -lGL -lm -lpthread -ldl -lrt -lX11
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

.PHONY: all clean

all: rapture

rapture: main.o widget.o rapture.o
	$(CXX) -o $@ $^ $(LDFLAGS)

main.o: main.c widget.h rapture.h
	$(CC) $(CFLAGS) -c $< -o $@

widget.o: widget.c widget.h rapture.h
	$(CC) $(CFLAGS) -c $< -o $@

rapture.o: rapture.c rapture.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o rapture
