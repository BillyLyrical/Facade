CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
NNG_DIR ?= $(HOME)/dev/nng

CFLAGS  += -I../../masque/src -I../../masque/src/bind -I$(NNG_DIR)/include \
           -DMASQUE_LOG_FILE -D_POSIX_C_SOURCE=199309L -D_GNU_SOURCE
LDFLAGS += -L../../masque/lib -lmasque-bind -L../../masque/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.masque/lib

.PHONY: all clean

all: groucho

groucho: main.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o groucho
