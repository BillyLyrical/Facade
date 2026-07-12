CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include -DMASQUE_LOG_IPC=1 -DMASQUE_LOG_OPS=1 -DMASQUE_LOG_DB=1 -DMASQUE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS += -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.masque/lib

OBJS = masqued.o session/session.o admin/admin_cmd.o admin/admin_state.o spawn.o blueprint/blueprint.o blueprint/cache.o i18n/i18n.o main.o
BIN  = masqued

.PHONY: all clean

all: $(BIN)

$(BIN): $(OBJS) ../config/config.o store/store.o store/blueprint.o store/facade.o store/i18n.o store/cache.o store/font.o i18n/import.o parse/parser.o parse/validate.o parse/emitter.o parse/translate.o parse/lookups.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) -lsqlite3

masqued.o: masqued.c masqued.h internal.h ../log.h ../config/config.h
	$(CC) $(CFLAGS) -c $< -o $@

session/session.o: session/session.c session/session.h masqued.h internal.h ../log.h parse/parser.h i18n/i18n.h blueprint/blueprint.h
	$(CC) $(CFLAGS) -c $< -o $@

admin/admin_cmd.o: admin/admin_cmd.c admin/admin.h masqued.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

admin/admin_state.o: admin/admin_state.c admin/admin.h masqued.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

spawn.o: spawn.c spawn.h masqued.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

i18n/i18n.o:
	$(MAKE) -C i18n

i18n/import.o:
	$(MAKE) -C i18n

blueprint/blueprint.o:
	$(MAKE) -C blueprint

main.o: main.c masqued.h ../log.h ../config/config.h
	$(CC) $(CFLAGS) -c $< -o $@

../config/config.o:
	$(MAKE) -C ../config

store/store.o:
	$(MAKE) -C store

parse/parser.o parse/validate.o parse/emitter.o parse/translate.o parse/lookups.o:
	$(MAKE) -C parse

clean:
	rm -f *.o session/*.o i18n/*.o blueprint/*.o ../config/*.o store/*.o parse/*.o $(BIN)
