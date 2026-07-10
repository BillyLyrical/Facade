CC      ?= gcc
CXX     ?= g++
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
NNG_DIR ?= $(HOME)/dev/nng
CLAY_DIR = $(HOME)/dev/clay
RAYLIB_DIR = $(HOME)/dev/raylib/src

CFLAGS  += -I$(CLAY_DIR) -I$(CLAY_DIR)/renderers/raylib -I$(RAYLIB_DIR) \
           -I../../masque/src -I../../masque/src/face -I../../masque/src/config -I$(NNG_DIR)/include \
           -DMASQUE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS += -L../../masque/src/face -lmasque-face -L../../masque/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread -L$(RAYLIB_DIR) -lraylib \
           -lGL -lm -lpthread -ldl -lrt -lX11

CONFIG_OBJ = ../../masque/src/config/config.o

.PHONY: all clean

all: rapture

rapture: main.o widget.o rapture.o $(CONFIG_OBJ)
	$(CXX) -o $@ $^ $(LDFLAGS)

main.o: main.c widget.h rapture.h
	$(CC) $(CFLAGS) -c $< -o $@

widget.o: widget.c widget.h rapture.h
	$(CC) $(CFLAGS) -c $< -o $@

rapture.o: rapture.c rapture.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o rapture
