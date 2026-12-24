CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2 -D_POSIX_C_SOURCE=200809L

include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)

CFLAGS  += -I../../facade/src -I$(NNG_DIR)/include \
           -DFACADE_LOG_TESTING
LDFLAGS += -L../../facade/lib -lfacade-bind -lfacade-face \
           -L../../facade/src/com -lipc -lfacade-log \
           -L$(NNG_DIR)/build -lnng -lpthread \
           -Wl,-rpath,$(abspath ../../facade/lib) -Wl,-rpath,$(NNG_LIB)

.PHONY: all clean test

all: mock_face test_lifecycle

mock_face: mock_face.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test_lifecycle: test_lifecycle.c
	$(CC) $(CFLAGS) -o $@ $< -L../../facade/lib -lfacade-bind \
	    -L../../facade/src/com -lipc -lfacade-log -L$(NNG_DIR)/build -lnng -lpthread \
	    -Wl,-rpath,$(abspath ../../facade/lib) -Wl,-rpath,$(NNG_LIB)

test: all
	./test_lifecycle

clean:
	rm -f mock_face test_lifecycle
	rm -rf tmp/* log/*
