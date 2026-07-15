CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/masque/dev/nng
PICOQUIC_DIR ?= /home/masque/dev/picoquic

CFLAGS  += -I.. -I$(NNG_DIR)/include -DMASQUE_LOG_IPC=1 -DMASQUE_LOG_OPS=1 -DMASQUE_LOG_DB=1 -DMASQUE_LOG_FILE -D_POSIX_C_SOURCE=199309L
LDFLAGS += -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread
LDFLAGS += -Wl,-rpath,$(HOME)/.masque/lib

# QUIC support — auto-detect picoquic
PICOQUIC_BUILD ?= $(PICOQUIC_DIR)/build
PICOTLS_BUILD  ?= $(PICOQUIC_BUILD)/_deps/picotls-build
HAVE_QUIC := $(shell test -f $(PICOQUIC_BUILD)/libpicoquic-core.a && echo 1 || echo 0)

ifeq ($(HAVE_QUIC),1)
CFLAGS  += -I$(PICOQUIC_DIR)/picoquic -DHAVE_QUIC=1
LDFLAGS += -L$(PICOQUIC_BUILD) -L$(PICOTLS_BUILD) \
           -Wl,--start-group -lpicoquic-log -lpicoquic-core -Wl,--end-group \
           -Wl,--start-group -lpicotls-fusion -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group \
           -lssl -lcrypto -lm
endif

OBJS = masqued.o session/session.o session/surface.o session/face_handlers.o session/face_swap.o session/crossapp.o admin/admin_cmd.o admin/admin_state.o spawn.o blueprint/blueprint.o blueprint/cache.o i18n/i18n.o main.o
BIN  = masqued

.PHONY: all clean

all: $(BIN)

$(BIN): $(OBJS) ../config/config.o store/store.o store/blueprint.o store/facade.o store/i18n.o store/cache.o store/font.o i18n/import.o parse/parser.o parse/validate.o parse/emitter.o parse/translate.o parse/lookups.o parse/macro_serialize.o parse/macro_registry.o parse/macro_expand.o parse/macro_expand_pass.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) -lsqlite3

masqued.o: masqued.c masqued.h internal.h ../log.h ../config/config.h
	$(CC) $(CFLAGS) -c $< -o $@

session/session.o: session/session.c session/session.h masqued.h internal.h ../log.h parse/parser.h i18n/i18n.h blueprint/blueprint.h
	$(CC) $(CFLAGS) -c $< -o $@

session/surface.o: session/surface.c session/session.h masqued.h internal.h ../log.h parse/parser.h i18n/i18n.h blueprint/blueprint.h
	$(CC) $(CFLAGS) -c $< -o $@

session/face_handlers.o: session/face_handlers.c session/session.h masqued.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

session/face_swap.o: session/face_swap.c session/session.h masqued.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

session/crossapp.o: session/crossapp.c session/session.h masqued.h internal.h ../log.h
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
