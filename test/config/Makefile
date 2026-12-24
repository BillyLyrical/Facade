CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DFACADE_LOG_TESTING
SRC_DIR = ../../facade/src
# config lives under admin/ since the src reorg (was src/config/)
CFG_DIR = $(SRC_DIR)/admin/config

CFLAGS  += -I$(SRC_DIR) -I$(CFG_DIR)

include ../../config.mk
.PHONY: all clean test

all: config_test

config_test: config_test.o $(CFG_DIR)/config.o
	$(CC) $(CFLAGS) -o $@ $^ -L../../facade/lib -lfacade-log -Wl,-rpath,$(FACADE_ROOT)/facade/lib

config_test.o: config_test.c $(CFG_DIR)/config.h $(SRC_DIR)/log.h
	$(CC) $(CFLAGS) -c $< -o $@

$(CFG_DIR)/config.o: $(CFG_DIR)/config.c $(CFG_DIR)/config.h
	$(CC) $(CFLAGS) -c $< -o $@

../../facade/lib/libfacade-log.so.$(FACADE_SDK_YEAR):
	$(MAKE) -C ../../facade/src/log

test: config_test
	./config_test

clean:
	rm -f *.o config_test

