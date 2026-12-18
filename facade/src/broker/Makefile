# broker/ — builds two artifacts (see plan.md):
#   libfacade-broker.so.2025  mechanism (sessions, SM, parse, protocol)
#   facaded                   reference broker = mechanism + policy
#
# Like libfacade-bind / libfacade-face: the .so embeds libipc.a and needs
# libnng.so.1 as a dynamic dep (facade/lib). QUIC is host-supplied when
# enabled (picoquic statics are not PIC): link ../com/quic_transport.o +
# picoquic libs into the exe and register via facade_broker_register_transport
# (transport_bridge.c in the .so — libipc's transport_register is hidden
# behind --exclude-libs). See main.c's HAVE_QUIC block.
#
# Stage-2 carve: the .so still resolves policy symbols (store, blueprint,
# i18n, config, admin_handle) from the facaded executable at runtime.
# Stage 3 replaces those with facade_broker_ops_t hooks and completes
# the nm -D surface gate. Do not add -fvisibility=hidden before then —
# facaded's policy objects call back into mechanism symbols.

CC      ?= gcc
include ../../../config.mk
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -g
CFLAGS  += -fPIC
# PUBLIC API: broker.h marks public funcs with FACADE_API visibility("default").
# CFLAGS has -fvisibility=hidden so only facade_broker_* is exported.
# NEVER remove -fvisibility=hidden or the linker will export internals.
# NEVER remove FACADE_API from a public func or the linker will strip it.
CFLAGS  += -fvisibility=hidden

CFLAGS  += -I.. -I$(NNG_DIR)/include -DFACADE_LOG_IPC=1 -DFACADE_LOG_OPS=1 -DFACADE_LOG_DB=1 -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L

# picoquic paths (optional — same discovery as com/)
PICOQUIC_BUILD   ?= $(PICOQUIC_DIR)/build
PICOTLS_SRC      ?= $(PICOQUIC_BUILD)/_deps/picotls-src
PICOTLS_BUILD    ?= $(PICOQUIC_BUILD)/_deps/picotls-build

HAVE_QUIC := $(shell test -f $(PICOQUIC_BUILD)/libpicoquic-core.a && echo 1 || echo 0)

ifeq ($(HAVE_QUIC),1)
CFLAGS += -DHAVE_QUIC=1
endif

LIB_DIR = ../../lib
LIB     = $(LIB_DIR)/libfacade-broker.so.$(FACADE_SDK_YEAR)
SONAME  = libfacade-broker.so.$(FACADE_SDK_YEAR)

# Mechanism → the .so
MECH_OBJS = broker.o facaded.o spawn.o peer.o \
            session/session.o session/surface.o session/face_handlers.o \
            session/face_swap.o session/crossapp.o \
            lifecycle/teardown.o lifecycle/surface_sm.o lifecycle/replace.o lifecycle/crash.o \
            parse/parser.o parse/validate.o parse/emitter.o parse/translate.o parse/lookups.o \
            parse/macro_serialize.o parse/macro_registry.o parse/macro_expand.o parse/macro_expand_pass.o \
            blueprint/identity.o log_bridge.o transport_bridge.o

# Policy → the facaded executable
# message_host.o: stateless wire builders, also in libipc (hidden in the .so).
# Host copy so admin can build frames without reaching into lib internals.
# log_host.o: same reason — facade_log_* is hidden behind the visibility gate.
# socket_host.o: event_pipe_* for quic_transport.o (also hidden in the .so).
POLICY_OBJS = main.o \
              admin/admin_cmd.o admin/admin_state.o \
              message_host.o log_host.o translate_host.o socket_host.o \
              blueprint/blueprint.o blueprint/cache.o \
              i18n/i18n.o i18n/import.o \
              store/store.o store/blueprint.o store/face.o store/i18n.o store/cache.o store/font.o \
              ../admin/config/config.o

# QUIC: picoquic statics are not PIC → exe only, never the .so.
ifeq ($(HAVE_QUIC),1)
QUIC_OBJS = ../com/quic_transport.o
# picotls-fusion is optional (WITH_FUSION may be OFF on newer picotls).
FUSION_LIB := $(firstword $(wildcard $(PICOTLS_BUILD)/libpicotls-fusion.a))
ifneq ($(FUSION_LIB),)
PICOTLS_LIBS := -Wl,--start-group -lpicotls-fusion -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group
else
PICOTLS_LIBS := -Wl,--start-group -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group
endif
QUIC_LDLIBS  = -L$(PICOQUIC_BUILD) -L$(PICOTLS_BUILD) \
               -Wl,--start-group -lpicoquic-log -lpicoquic-core -Wl,--end-group \
               $(PICOTLS_LIBS) -lssl -lcrypto -lm -lpthread
else
QUIC_OBJS =
QUIC_LDLIBS =
endif

BIN  = facaded

# Same shape as bind/face: embed libipc, need nng at runtime.
# --exclude-libs keeps the embedded libipc.a symbols (msg_*, ipc_*, log_*,
# sm_*) out of the dynsym so nm -D shows only facade_broker_*.
SO_LDFLAGS  = -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread
SO_LDFLAGS += -Wl,-soname,$(SONAME) -Wl,-rpath,'$$ORIGIN'
SO_LDFLAGS += -Wl,--exclude-libs,libipc.a

# The exe: mechanism .so + sqlite. IPC symbols come from the .so.
FACADE_HOME ?= $(HOME)/.facade
BIN_LDFLAGS  = -L$(LIB_DIR) -lfacade-broker -lsqlite3
BIN_LDFLAGS += -Wl,-rpath,$(FACADE_HOME)/lib -Wl,-rpath,$(abspath $(LIB_DIR))
BIN_LDFLAGS += $(QUIC_LDLIBS)

.PHONY: all clean

all: $(LIB) $(LIB_DIR)/libfacade-broker.so $(BIN)

# facaded.h embeds facade_broker_ops_t from broker.h. A missing dep here
# left facaded.o/spawn.o stale after an ops field was inserted — the .so
# and exe then disagreed on hook offsets (same class as clean/lifecycle).
# (Must sit after `all` or it becomes the default goal.)
$(MECH_OBJS) $(POLICY_OBJS): broker.h facaded.h

$(LIB): $(MECH_OBJS) | $(LIB_DIR)
	$(CC) -shared -o $@ $^ $(SO_LDFLAGS)

# Dev symlink for -lfacade-broker at build time (abi.md §3).
$(LIB_DIR)/libfacade-broker.so: $(LIB)
	ln -sf $(SONAME) $@

$(BIN): $(POLICY_OBJS) $(QUIC_OBJS) $(LIB)
	$(CC) $(CFLAGS) -o $@ $(POLICY_OBJS) $(QUIC_OBJS) $(BIN_LDFLAGS)

$(LIB_DIR):
	mkdir -p $(LIB_DIR)

broker.o: broker.c broker.h facaded.h
	$(CC) $(CFLAGS) -c $< -o $@

facaded.o: facaded.c facaded.h internal.h ../log.h ../admin/config/config.h
	$(CC) $(CFLAGS) -c $< -o $@

session/session.o: session/session.c session/session.h facaded.h internal.h ../log.h parse/parser.h i18n/i18n.h blueprint/blueprint.h
	$(CC) $(CFLAGS) -c $< -o $@

session/surface.o: session/surface.c session/session.h facaded.h internal.h ../log.h parse/parser.h i18n/i18n.h blueprint/blueprint.h
	$(CC) $(CFLAGS) -c $< -o $@

session/face_handlers.o: session/face_handlers.c session/session.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

session/face_swap.o: session/face_swap.c session/session.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

lifecycle/teardown.o: lifecycle/teardown.c lifecycle/teardown.h lifecycle/surface_sm.h session/session.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

lifecycle/surface_sm.o: lifecycle/surface_sm.c lifecycle/surface_sm.h lifecycle/teardown.h lifecycle/replace.h session/session.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

lifecycle/replace.o: lifecycle/replace.c lifecycle/replace.h lifecycle/teardown.h session/session.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

lifecycle/crash.o: lifecycle/crash.c lifecycle/crash.h lifecycle/replace.h session/session.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

session/crossapp.o: session/crossapp.c session/session.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

admin/admin_cmd.o: admin/admin_cmd.c admin/admin.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

admin/admin_state.o: admin/admin_state.c admin/admin.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

# Host-side copy of the stateless builders (msg_begin/msg_append/read_str).
# msg_send is omitted — host replies go through facade_broker_send().
# -fvisibility=hidden keeps these OUT of the dynsym so the .so does not
# bind its internal builders to this copy (interposition corrupts frames).
message_host.o: ../com/message.c ../com/message.h ../com/wire.h
	$(CC) $(CFLAGS) -fvisibility=hidden -DFACADE_MESSAGE_NO_SEND -c ../com/message.c -o $@

log_host.o: ../com/log.c ../log.h
	$(CC) $(CFLAGS) -fvisibility=hidden -c ../com/log.c -o $@

# Host-side translate (i18n policy walks the tree). Hidden in the .so.
translate_host.o: parse/translate.c parse/parser.h
	$(CC) $(CFLAGS) -fvisibility=hidden -c parse/translate.c -o $@

spawn.o: spawn.c spawn.h facaded.h internal.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

peer.o: peer.c peer.h facaded.h session/session.h
	$(CC) $(CFLAGS) -c $< -o $@

log_bridge.o: log_bridge.c broker.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

# .so-side export of transport_register for hosts that link QUIC (main.c).
transport_bridge.o: transport_bridge.c broker.h ../com/transport.h
	$(CC) $(CFLAGS) -c $< -o $@

# Host-side socket/event_pipe for quic_transport.o (hidden in the .so).
socket_host.o: ../com/socket.c ../com/socket.h
	$(CC) $(CFLAGS) -fvisibility=hidden -c ../com/socket.c -o $@

# Built by com/ when picoquic is present; needed as an exe link input.
../com/quic_transport.o:
	$(MAKE) -C ../com

i18n/i18n.o i18n/import.o:
	$(MAKE) -C i18n

blueprint/identity.o blueprint/blueprint.o blueprint/cache.o:
	$(MAKE) -C blueprint

main.o: main.c facaded.h ../log.h ../admin/config/config.h ../com/transport.h
	$(CC) $(CFLAGS) -c $< -o $@

../admin/config/config.o:
	$(MAKE) -C ../admin/config

store/store.o store/blueprint.o store/face.o store/i18n.o store/cache.o store/font.o:
	$(MAKE) -C store

parse/parser.o parse/validate.o parse/emitter.o parse/translate.o parse/lookups.o \
parse/macro_serialize.o parse/macro_registry.o parse/macro_expand.o parse/macro_expand_pass.o:
	$(MAKE) -C parse

clean:
	rm -f *.o session/*.o lifecycle/*.o i18n/*.o blueprint/*.o admin/*.o ../admin/config/*.o store/*.o parse/*.o $(BIN) $(LIB) $(LIB_DIR)/libfacade-broker.so
