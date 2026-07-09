CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= $(HOME)/dev/nng
SRC_DIR  = ../../masque/src

CFLAGS  += -I$(SRC_DIR) -I$(NNG_DIR)/include
LDFLAGS += -L$(SRC_DIR)/com -lipc -L$(NNG_DIR)/build -lnng -lpthread

PERL     = perl
BINDINGS = ../../bindings/perl
MASQUE_LIB = $(HOME)/.masque/lib

export LD_LIBRARY_PATH := $(MASQUE_LIB):$(NNG_DIR)/build:$(LD_LIBRARY_PATH)

.PHONY: all clean test

all: test_bind_face mock_face

test_bind_face: test_bind_face.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

mock_face: mock_face.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: all
	$(PERL) -I$(BINDINGS)/blib/lib -I$(BINDINGS)/blib/arch test_bind.pl

clean:
	rm -f test_bind_face mock_face
	rm -rf $(HOME)/dev/tmp/masque-perl-test
