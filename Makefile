CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

# NNG_DIR etc. come from config.mk (which exports them) — do not
# export NNG_DIR here first: that defines it empty and defeats ?=.
export CC CFLAGS

include config.mk
.PHONY: all clean test libs apps bindings faces tools

all: libs tools apps bindings faces test

libs:
	$(MAKE) -C facade/src/com

tools:
	$(MAKE) -C tools

apps:
	@if [ -d apps ] && [ -f apps/Makefile ]; then $(MAKE) -C apps; fi

bindings:
	@if [ -d bindings ] && [ -f bindings/Makefile ]; then $(MAKE) -C bindings; fi

faces:
	@if [ -d faces ] && [ -f faces/Makefile ]; then $(MAKE) -C faces; fi

test: libs
	$(MAKE) -C test/com test

clean:
	$(MAKE) -C facade/src/com clean
	$(MAKE) -C tools clean
	$(MAKE) -C test/com clean
	@if [ -d apps ] && [ -f apps/Makefile ]; then $(MAKE) -C apps clean; fi
	@if [ -d bindings ] && [ -f bindings/Makefile ]; then $(MAKE) -C bindings clean; fi
	@if [ -d faces ] && [ -f faces/Makefile ]; then $(MAKE) -C faces clean; fi

nng:
	cd $(NNG_DIR) && mkdir -p build && cd build && cmake .. -DCMAKE_BUILD_TYPE=Release && make -j$$(nproc)
# Vendor the runtime libs into facade/lib — the single path everything
# (docs, demo, tests) puts on LD_LIBRARY_PATH.
	mkdir -p facade/lib
	cp -a $(NNG_LIB)/libnng.so* facade/lib/
