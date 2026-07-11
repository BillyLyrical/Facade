CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC -fvisibility=hidden
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include -DMASQUE_LOG_IPC=1 -DMASQUE_LOG_OPS=1 -DMASQUE_LOG_FILE -D_POSIX_C_SOURCE=199309L

# PUBLIC API: face.h marks public funcs with MASQUE_API visibility("default").
# CFLAGS has -fvisibility=hidden so only MASQUE_API funcs are exported.
# NEVER remove -fvisibility=hidden or the linker will export internals.
# NEVER remove MASQUE_API from a public func or the linker will strip it.

LIB_DIR  = ../../lib

OBJS = face.o face_cmd.o face_data.o face_tree.o stylesheet.o

all: $(LIB_DIR)/libmasque-face.so

$(LIB_DIR)/libmasque-face.so: $(OBJS) | $(LIB_DIR)
	$(CC) -shared -o $@ $^ -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread -Wl,-rpath,'$$ORIGIN'

$(LIB_DIR):
	mkdir -p $(LIB_DIR)

face.o: face.c face.h face_internal.h ../com/wire.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

face_cmd.o: face_cmd.c face.h face_internal.h ../com/wire.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

face_data.o: face_data.c face.h face_internal.h ../com/wire.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

face_tree.o: face_tree.c face.h face_internal.h ../com/wire.h ../log.h
	$(CC) $(CFLAGS) -c $< -o $@

stylesheet.o: stylesheet.c face.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o $(LIB_DIR)/libmasque-face.so
