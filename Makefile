CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
NNG_DIR ?= /home/masque/dev/nng

export CC CFLAGS NNG_DIR

.PHONY: all clean test libs apps bindings faces

all: libs apps bindings faces test

libs:
	$(MAKE) -C facade/src/com

apps:
	@if [ -d apps ] && [ -f apps/Makefile ]; then $(MAKE) -C apps; fi

bindings:
	@if [ -d bindings ] && [ -f bindings/Makefile ]; then $(MAKE) -C bindings; fi

faces:
	@if [ -d faces ] && [ -f faces/Makefile ]; then $(MAKE) -C faces; fi

test: libs
	$(MAKE) -C facade/tests/com test

clean:
	$(MAKE) -C facade/src/com clean
	$(MAKE) -C facade/tests/com clean
	@if [ -d apps ] && [ -f apps/Makefile ]; then $(MAKE) -C apps clean; fi
	@if [ -d bindings ] && [ -f bindings/Makefile ]; then $(MAKE) -C bindings clean; fi
	@if [ -d faces ] && [ -f faces/Makefile ]; then $(MAKE) -C faces clean; fi

nng:
	cd $(NNG_DIR) && mkdir -p build && cd build && cmake .. -DCMAKE_BUILD_TYPE=Release && make -j$$(nproc)
