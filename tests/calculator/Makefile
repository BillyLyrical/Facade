CC = gcc
CFLAGS = -Wall -O2 -I$(HOME)/dev/Masque/bindings/c
LDFLAGS = -L$(HOME)/dev/Masque/masque/lib -lmasque-bind -L$(HOME)/dev/nng/build -lnng -lpthread \
          -Wl,--disable-new-dtags,-rpath,$(HOME)/dev/Masque/masque/lib,-rpath,$(HOME)/dev/nng/build

all: calculator

calculator: calculator.c
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

clean:
	rm -f calculator

.PHONY: all clean
