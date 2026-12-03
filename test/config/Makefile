CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DFACADE_LOG_FILE -DFACADE_LOG_TESTING
SRC_DIR = ../../facade/src

CFLAGS  += -I$(SRC_DIR) -I$(SRC_DIR)/config

include ../../config.mk
.PHONY: all clean test

all: config_test

config_test: config_test.o $(SRC_DIR)/config/config.o ../../facade/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^

config_test.o: config_test.c $(SRC_DIR)/config/config.h $(SRC_DIR)/log.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/config/config.o: $(SRC_DIR)/config/config.c $(SRC_DIR)/config/config.h
	$(CC) $(CFLAGS) -c $< -o $@

../../facade/src/com/log.o:
	$(MAKE) -C ../../facade/src/com log.o

test: config_test
	./config_test

clean:
	rm -f *.o config_test

