CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
SRC_DIR = ../facaded

CFLAGS  += -I$(SRC_DIR)

include ../../../config.mk
.PHONY: all clean

all: polyglot

polyglot: main.o $(SRC_DIR)/i18n/import.o $(SRC_DIR)/store/store.o \
          $(SRC_DIR)/store/blueprint.o $(SRC_DIR)/store/face.o \
          $(SRC_DIR)/store/i18n.o $(SRC_DIR)/store/cache.o $(SRC_DIR)/store/font.o \
          ../com/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

main.o: main.c $(SRC_DIR)/store/store.h $(SRC_DIR)/i18n/import.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/i18n/import.o: $(SRC_DIR)/i18n/import.c $(SRC_DIR)/i18n/import.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/store/store.o: $(SRC_DIR)/store/store.c $(SRC_DIR)/store/store.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/store/blueprint.o: $(SRC_DIR)/store/blueprint.c $(SRC_DIR)/store/store.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/store/face.o: $(SRC_DIR)/store/face.c $(SRC_DIR)/store/store.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/store/i18n.o: $(SRC_DIR)/store/i18n.c $(SRC_DIR)/store/store.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/store/cache.o: $(SRC_DIR)/store/cache.c $(SRC_DIR)/store/store.h
	$(CC) $(CFLAGS) -c $< -o $@

$(SRC_DIR)/store/font.o: $(SRC_DIR)/store/font.c $(SRC_DIR)/store/store.h
	$(CC) $(CFLAGS) -c $< -o $@

../com/log.o: ../com/log.c ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f polyglot main.o
