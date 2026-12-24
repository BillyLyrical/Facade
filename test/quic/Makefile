CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_TESTING
COM_DIR  = ../../facade/src/com

# PICOQUIC_DIR comes from config.mk (../picoquic preferred).
include ../../config.mk

PICOQUIC_BUILD = $(PICOQUIC_DIR)/build
PICOTLS_BUILD  = $(PICOQUIC_BUILD)/_deps/picotls-build

CFLAGS += -I$(COM_DIR) -I$(COM_DIR)/.. -I$(PICOQUIC_DIR)/picoquic

# picotls-fusion optional (WITH_FUSION may be OFF on newer picotls).
ifneq ($(wildcard $(PICOTLS_BUILD)/libpicotls-fusion.a),)
PICOTLS_LIBS = -Wl,--start-group -lpicotls-fusion -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group
else
PICOTLS_LIBS = -Wl,--start-group -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group
endif

# libipc.a pulls in nng + picoquic + picotls + openssl
LDFLAGS = -L$(COM_DIR) -lipc -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib \
          -L$(NNG_LIB) -lnng \
          -L$(PICOQUIC_BUILD) -L$(PICOTLS_BUILD) \
          -Wl,--start-group -lpicoquic-log -lpicoquic-core -Wl,--end-group \
          $(PICOTLS_LIBS) \
          -lssl -lcrypto -lpthread -lm

.PHONY: all clean run

all: test_quic admin_probe

test_quic: test_quic.c $(COM_DIR)/libipc.a
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

admin_probe: admin_probe.c $(COM_DIR)/libipc.a
	$(CC) $(CFLAGS) -I$(COM_DIR) -o $@ $< -L$(COM_DIR) -lipc -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib \
	      -L$(NNG_LIB) -lnng -lpthread

run: test_quic
	./test_quic

clean:
	rm -f test_quic admin_probe
