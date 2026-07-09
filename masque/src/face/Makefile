CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC
NNG_DIR ?= /home/masque/dev/nng

CFLAGS  += -I.. -I$(NNG_DIR)/include

OBJS = face.o face_cmd.o face_data.o face_tree.o

.PHONY: all clean install

all: libmasque-face.so

install: libmasque-face.so
	mkdir -p ~/.masque/lib
	cp libmasque-face.so ~/.masque/lib/
	ldconfig ~/.masque/lib 2>/dev/null || true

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

clean:
	rm -f *.o *.so
