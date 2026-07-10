CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include -DMASQUE_LOG_IPC=1 -DMASQUE_LOG_OPS=1 -D_POSIX_C_SOURCE=199309L

OBJS = face.o face_cmd.o face_data.o face_tree.o stylesheet.o

.PHONY: all clean

all: libmasque-face.so

libmasque-face.so: $(OBJS)
	$(CC) -shared -o $@ $^ -L../com -lipc -L$(NNG_DIR)/build -lnng -lpthread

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
	rm -f *.o *.so
