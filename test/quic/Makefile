CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DFACADE_LOG_FILE -DFACADE_LOG_TESTING
COM_DIR  = ../../facade/src/com

NNG_DIR     ?= $(HOME)/dev/nng
PICOQUIC_DIR ?= $(HOME)/dev/picoquic
PICOQUIC_BUILD = $(PICOQUIC_DIR)/build
PICOTLS_BUILD  = $(PICOQUIC_BUILD)/_deps/picotls-build

CFLAGS += -I$(COM_DIR) -I$(COM_DIR)/.. -I$(PICOQUIC_DIR)/picoquic

# libipc.a pulls in nng + picoquic + picotls + openssl
LDFLAGS = -L$(COM_DIR) -lipc \
          -L$(NNG_DIR)/build -lnng \
          -L$(PICOQUIC_BUILD) -L$(PICOTLS_BUILD) \
          -Wl,--start-group -lpicoquic-log -lpicoquic-core -Wl,--end-group \
          -Wl,--start-group -lpicotls-fusion -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group \
          -lssl -lcrypto -lpthread -lm

.PHONY: all clean run

all: test_quic

test_quic: test_quic.c $(COM_DIR)/libipc.a
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

run: test_quic
	./test_quic

clean:
	rm -f test_quic
