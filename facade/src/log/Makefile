# log/ — libfacade-log.so, the one log leaf (logging.md §1).
#
# One shared library linked by the executable AND every .so (bind, face,
# broker). One facade_log_fp per process by construction — the fix for the
# old libipc.a/--exclude-libs split that gave each .so a private log state.
#
# Do NOT add -fvisibility=hidden here: facade_log_* IS this library's public
# surface. Everyone else must see them.

CC      ?= gcc
include ../../../config.mk
# -Wno-format-truncation: path buffers are LOG_PATH_MAX (1024) by design;
# gcc's static analysis cannot see the bounds on the getenv/readlink
# sources and nags on every snprintf. Not a real truncation risk.
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC -Wno-format-truncation
CFLAGS  += -I.. -D_POSIX_C_SOURCE=200809L

LIB_DIR  = ../../lib
LIB     = $(LIB_DIR)/libfacade-log.so.$(FACADE_SDK_YEAR)
SONAME  = libfacade-log.so.$(FACADE_SDK_YEAR)

.PHONY: all clean

all: $(LIB) $(LIB_DIR)/libfacade-log.so

# Dev symlink for -lfacade-log at build time (abi.md §3).
$(LIB_DIR)/libfacade-log.so: $(LIB)
	ln -sf $(SONAME) $@

$(LIB): log.o | $(LIB_DIR)
	$(CC) -shared -o $@ $^ -Wl,-soname,$(SONAME)

log.o: log.c ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

$(LIB_DIR):
	mkdir -p $(LIB_DIR)

clean:
	rm -f *.o $(LIB) $(LIB_DIR)/libfacade-log.so
