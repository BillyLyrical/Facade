CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DFACADE_LOG_TESTING
I18N_DIR ?= ../../facade/src/broker/i18n
STORE_DIR ?= ../../facade/src/broker/store
PARSE_DIR ?= ../../facade/src/broker/parse
COM_DIR ?= ../../facade/src/com

LIBS = $(I18N_DIR)/import.o $(I18N_DIR)/i18n.o $(STORE_DIR)/store.o \
       $(STORE_DIR)/blueprint.o $(STORE_DIR)/face.o $(STORE_DIR)/i18n.o \
       $(STORE_DIR)/cache.o $(STORE_DIR)/font.o $(STORE_DIR)/log_policy.o \
       $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o \
       $(PARSE_DIR)/lookups.o $(PARSE_DIR)/translate.o $(COM_DIR)/libipc.a

include ../../config.mk
.PHONY: all clean test

all: test_i18n

test_i18n: test_i18n.o $(LIBS)
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3 -lpthread -lm \
		-L../../facade/lib -lfacade-log -Wl,-rpath,$(CURDIR)/../../facade/lib

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

test: test_i18n
	./test_i18n

clean:
	rm -f *.o test_i18n
