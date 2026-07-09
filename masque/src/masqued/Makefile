CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include
LDFLAGS += -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread

OBJS = masqued.o session.o admin.o spawn.o i18n/i18n.o

.PHONY: all clean

all: $(OBJS)

masqued.o: masqued.c masqued.h internal.h ../log.h ../config/config.h
	$(CC) $(CFLAGS) -c $< -o $@

session.o: session.c masqued.h internal.h ../log.h ../masqued/parse/parser.h i18n/i18n.h
	$(CC) $(CFLAGS) -c $< -o $@

admin.o: admin.c masqued.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

spawn.o: spawn.c spawn.h masqued.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

i18n/i18n.o:
	$(MAKE) -C i18n

clean:
	rm -f *.o i18n/*.o
