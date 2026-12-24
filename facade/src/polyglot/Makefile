CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
SRC_DIR = ../broker

CFLAGS  += -I$(SRC_DIR)

include ../../../config.mk
.PHONY: all clean

all: polyglot

polyglot: main.o $(SRC_DIR)/i18n/import.o $(SRC_DIR)/store/store.o \
          $(SRC_DIR)/store/blueprint.o $(SRC_DIR)/store/face.o \
          $(SRC_DIR)/store/i18n.o $(SRC_DIR)/store/cache.o $(SRC_DIR)/store/font.o \
          $(SRC_DIR)/store/log_policy.o \
          | ../../lib/libfacade-log.so.$(FACADE_SDK_YEAR)
	$(CC) $(CFLAGS) -o $@ $^ -L../../lib -lfacade-log -lsqlite3 -Wl,-rpath,'$$ORIGIN/../../lib'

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

../../lib/libfacade-log.so.$(FACADE_SDK_YEAR):
	$(MAKE) -C ../log

clean:
	rm -f polyglot main.o
