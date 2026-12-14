CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

CFLAGS  += -I../../facade/src -I../../facade/src/bind -I$(NNG_DIR)/include \
           -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L -D_GNU_SOURCE
LDFLAGS += -L../../facade/lib -lfacade-bind -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.facade/lib

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
.PHONY: all clean

all: groucho

groucho: main.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o groucho
