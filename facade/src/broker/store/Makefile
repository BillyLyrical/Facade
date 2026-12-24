CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../..

include ../../../../config.mk
all: store.o blueprint.o face.o i18n.o cache.o font.o log_policy.o

store.o: store.c store.h ../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

blueprint.o: blueprint.c store.h ../../log.h ../../sha256.h
	$(CC) $(CFLAGS) -c $< -o $@

face.o: face.c store.h ../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

i18n.o: i18n.c store.h ../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

cache.o: cache.c store.h ../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

font.o: font.c store.h ../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

log_policy.o: log_policy.c store.h ../../log.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o

.PHONY: all clean
