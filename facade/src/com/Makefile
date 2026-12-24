CC      ?= gcc
include ../../../config.mk
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC

# picoquic paths (optional — set PICOQUIC_DIR to enable QUIC)
PICOQUIC_BUILD   ?= $(PICOQUIC_DIR)/build
PICOTLS_SRC      ?= $(PICOQUIC_BUILD)/_deps/picotls-src
PICOTLS_BUILD    ?= $(PICOQUIC_BUILD)/_deps/picotls-build

CFLAGS  += -I$(NNG_DIR)/include -D_POSIX_C_SOURCE=199309L
LDFLAGS += -L$(NNG_DIR)/build -lnng -lpthread

# QUIC support — auto-detect if picoquic is built
HAVE_QUIC := $(shell test -f $(PICOQUIC_BUILD)/libpicoquic-core.a && echo 1 || echo 0)

ifeq ($(HAVE_QUIC),1)
CFLAGS  += -I$(PICOQUIC_DIR)/picoquic -I$(PICOTLS_SRC)/include -DHAVE_QUIC=1
# Circular deps between picoquic-log and picoquic-core; use --start-group
PICOQUIC_LIBS := -Wl,--start-group -lpicoquic-log -lpicoquic-core -Wl,--end-group
# picotls-fusion is optional (WITH_FUSION may be OFF on newer picotls).
FUSION_LIB := $(firstword $(wildcard $(PICOTLS_BUILD)/libpicotls-fusion.a))
ifneq ($(FUSION_LIB),)
PICOTLS_LIBS  := -Wl,--start-group -lpicotls-fusion -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group
else
PICOTLS_LIBS  := -Wl,--start-group -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group
endif
LDFLAGS += -L$(PICOQUIC_BUILD) -L$(PICOTLS_BUILD) \
           $(PICOQUIC_LIBS) $(PICOTLS_LIBS) \
           -lssl -lcrypto -lm
endif

.PHONY: all clean nng

# Core objects (always built).
# log.o lives in libfacade-log.so — one shared leaf, never in libipc.a
# (see ../log/plan.md). Consumers link -lfacade-log.
CORE_OBJS := ipc.o ipc_server.o ipc_client.o message.o sm.o socket.o

# Transport abstraction (always built)
TRANSPORT_OBJS := transport.o nng_transport.o

# QUIC objects (only if picoquic is available)
ifeq ($(HAVE_QUIC),1)
QUIC_OBJS := quic_transport.o
else
QUIC_OBJS :=
endif

all: libipc.a

libipc.a: $(CORE_OBJS) $(TRANSPORT_OBJS) $(QUIC_OBJS)
	ar rcs $@ $^

ipc.o: ipc.c ipc.h
	$(CC) $(CFLAGS) -c $< -o $@

ipc_server.o: ipc_server.c ipc_server.h ipc.h
	$(CC) $(CFLAGS) -c $< -o $@

ipc_client.o: ipc_client.c ipc_client.h ipc.h
	$(CC) $(CFLAGS) -c $< -o $@

message.o: message.c message.h wire.h
	$(CC) $(CFLAGS) -c $< -o $@

sm.o: sm.c sm.h
	$(CC) $(CFLAGS) -c $< -o $@

socket.o: socket.c socket.h
	$(CC) $(CFLAGS) -c $< -o $@

transport.o: transport.c transport.h ipc.h
	$(CC) $(CFLAGS) -c $< -o $@

nng_transport.o: nng_transport.c nng_transport.h transport.h ipc_server.h ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

quic_transport.o: quic_transport.c quic_transport.h transport.h
	$(CC) $(CFLAGS) -c $< -o $@

nng:
	cd $(NNG_DIR) && mkdir -p build && cd build && cmake .. -DCMAKE_BUILD_TYPE=Release && make -j$$(nproc)

clean:
	rm -f *.o libipc.a
