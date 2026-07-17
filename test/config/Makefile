CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DMASQUE_LOG_FILE -DMASQUE_LOG_TESTING
SRC_DIR = ../../masque/src

CFLAGS  += -I$(SRC_DIR) -I$(SRC_DIR)/config

.PHONY: all clean test

all: config_test

config_test: config_test.o $(SRC_DIR)/config/config.o ../../masque/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^

config_test.o: config_test.c $(SRC_DIR)/config/config.h $(SRC_DIR)/log.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/config/config.o: $(SRC_DIR)/config/config.c $(SRC_DIR)/config/config.h
	$(CC) $(CFLAGS) -c $< -o $@

../../masque/src/com/log.o:
	$(MAKE) -C ../../masque/src/com log.o

test: config_test
	./config_test

clean:
	rm -f *.o config_test

