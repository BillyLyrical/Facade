CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC -fvisibility=hidden
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include -DFACADE_LOG_IPC=1 -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=199309L

# PUBLIC API: bind.h marks public funcs with FACADE_API visibility("default").
# CFLAGS has -fvisibility=hidden so only FACADE_API funcs are exported.
# NEVER remove -fvisibility=hidden or the linker will export internals.
# NEVER remove FACADE_API from a public func or the linker will strip it.

LIB_DIR  = ../../lib

all: $(LIB_DIR)/libfacade-bind.so

$(LIB_DIR)/libfacade-bind.so: bind.o bind_recv.o bind_admin.o bind_crossapp.o | $(LIB_DIR)
	$(CC) -shared -o $@ $^ -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread -Wl,-rpath,'$$ORIGIN'

$(LIB_DIR):
	mkdir -p $(LIB_DIR)

bind.o: bind.c bind_internal.h bind.h ../com/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

bind_recv.o: bind_recv.c bind_internal.h bind.h ../com/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

bind_admin.o: bind_admin.c bind_internal.h bind.h ../com/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

bind_crossapp.o: bind_crossapp.c bind_internal.h bind.h ../com/ipc_client.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o $(LIB_DIR)/libfacade-bind.so
