CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-bind) \
           -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L -D_DEFAULT_SOURCE
LDFLAGS += $(shell pkg-config --libs facade-bind)

.PHONY: all clean install

all: facade-wiz

facade-wiz: main.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c
	$(CC) $(CFLAGS) -c $< -o $@

install: facade-wiz
	cp facade-wiz $(HOME)/bin/
	mkdir -p $(FACADE_HOME)/apps/facade-wiz
	cp facade-wiz.face $(FACADE_HOME)/apps/facade-wiz/

clean:
	rm -f *.o facade-wiz
