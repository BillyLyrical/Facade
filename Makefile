CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/masque/dev/nng

export CC CFLAGS NNG_DIR

.PHONY: all clean test libs apps bindings facades

all: libs apps bindings facades test

libs:
	$(MAKE) -C masque/src/com

apps:
	@if [ -d apps ] && [ -f apps/Makefile ]; then $(MAKE) -C apps; fi

bindings:
	@if [ -d bindings ] && [ -f bindings/Makefile ]; then $(MAKE) -C bindings; fi

facades:
	@if [ -d facades ] && [ -f facades/Makefile ]; then $(MAKE) -C facades; fi

test: libs
	$(MAKE) -C masque/tests/com test

clean:
	$(MAKE) -C masque/src/com clean
	$(MAKE) -C masque/tests/com clean
	@if [ -d apps ] && [ -f apps/Makefile ]; then $(MAKE) -C apps clean; fi
	@if [ -d bindings ] && [ -f bindings/Makefile ]; then $(MAKE) -C bindings clean; fi
	@if [ -d facades ] && [ -f facades/Makefile ]; then $(MAKE) -C facades clean; fi

nng:
	cd $(NNG_DIR) && mkdir -p build && cd build && cmake .. -DCMAKE_BUILD_TYPE=Release && make -j$$(nproc)
