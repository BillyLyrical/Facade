CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
# Live tree headers win over the installed snapshot when both exist.
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-face) \
           -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDFLAGS += $(shell pkg-config --libs facade-face) -lm

TARGET = dandy

all: $(TARGET)

$(TARGET): dandy.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(TARGET)

.PHONY: all clean
