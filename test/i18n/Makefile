CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DMASQUE_LOG_FILE -DMASQUE_LOG_TESTING
I18N_DIR ?= ../../masque/src/masqued/i18n
STORE_DIR ?= ../../masque/src/masqued/store
PARSE_DIR ?= ../../masque/src/masqued/parse
COM_DIR ?= ../../masque/src/com

LIBS = $(I18N_DIR)/import.o $(I18N_DIR)/i18n.o $(STORE_DIR)/store.o \
       $(STORE_DIR)/blueprint.o $(STORE_DIR)/facade.o $(STORE_DIR)/i18n.o \
       $(STORE_DIR)/cache.o $(STORE_DIR)/font.o \
       $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o \
       $(PARSE_DIR)/lookups.o $(PARSE_DIR)/translate.o $(COM_DIR)/libipc.a

.PHONY: all clean test

all: test_i18n

test_i18n: test_i18n.o $(LIBS)
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3 -lpthread -lm

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

test: test_i18n
	./test_i18n

clean:
	rm -f *.o test_i18n
