CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC -fvisibility=hidden

CFLAGS  += -I.. -I$(NNG_DIR)/include -DFACADE_LOG_IPC=1 -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L

# PUBLIC API: bind.h marks public funcs with FACADE_API visibility("default").
# CFLAGS has -fvisibility=hidden so only FACADE_API funcs are exported.
# NEVER remove -fvisibility=hidden or the linker will export internals.
# NEVER remove FACADE_API from a public func or the linker will strip it.

LIB_DIR  = ../../lib
LIB     = $(LIB_DIR)/libfacade-bind.so.$(FACADE_SDK_YEAR)
SONAME  = libfacade-bind.so.$(FACADE_SDK_YEAR)

include ../../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)
.PHONY: all clean

all: $(LIB) $(LIB_DIR)/libfacade-bind.so

# Dev symlink for -lfacade-bind at build time (abi.md §3).
$(LIB_DIR)/libfacade-bind.so: $(LIB)
	ln -sf $(SONAME) $@

$(LIB): ../broker/parse/opcodes.h bind.o bind_recv.o bind_admin.o ../state/bind_sm.o | $(LIB_DIR)
	$(CC) -shared -o $@ $^ -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread \
	    -Wl,-soname,$(SONAME) -Wl,-rpath,'$$ORIGIN' -Wl,--exclude-libs,libipc.a

../broker/parse/opcodes.h:
	$(MAKE) -C ../broker/parse opcodes.h

$(LIB_DIR):
	mkdir -p $(LIB_DIR)

bind.o: bind.c bind_internal.h bind.h ../com/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

bind_recv.o: bind_recv.c bind_internal.h bind.h ../com/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

bind_admin.o: bind_admin.c bind_internal.h bind.h ../com/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

../state/bind_sm.o: ../state/bind_sm.c bind_internal.h ../state/state.h ../com/wire.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o $(LIB) $(LIB_DIR)/libfacade-bind.so
	rm -f ../state/bind_sm.o
