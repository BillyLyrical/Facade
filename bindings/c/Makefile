# Facade C SDK
#
# Installs the year-versioned public surface (symlink tree, dereferenced)
# into $(PREFIX) so third-party apps/faces can build with:
#   pkg-config --cflags --libs facade-face   # or facade-bind

PREFIX ?= $(HOME)/.facade
FACADE_ROOT := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))/../..
SDK_YEAR ?= 2025
SDK_TREE := $(FACADE_ROOT)/facade/sdk/$(SDK_YEAR)/include/facade

.PHONY: install uninstall example

install:
	@test -d $(SDK_TREE) || { echo "missing SDK tree: $(SDK_TREE)" >&2; exit 1; }
	mkdir -p $(PREFIX)/include/facade
	mkdir -p $(PREFIX)/lib/pkgconfig
	# cp -L: dereference symlinks → frozen snapshot for this year
	cp -L $(SDK_TREE)/*.h $(PREFIX)/include/facade/
	sed 's|@PREFIX@|$(PREFIX)|g' facade-face.pc > $(PREFIX)/lib/pkgconfig/facade-face.pc
	sed 's|@PREFIX@|$(PREFIX)|g' facade-bind.pc > $(PREFIX)/lib/pkgconfig/facade-bind.pc
	cp $(FACADE_ROOT)/facade/src/com/libipc.a $(PREFIX)/lib/ 2>/dev/null || true
	@echo "Installed SDK $(SDK_YEAR) to $(PREFIX)"
	@echo "  export PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig"
	@echo "  pkg-config --cflags --libs facade-face"

uninstall:
	rm -rf $(PREFIX)/include/facade
	rm -f $(PREFIX)/lib/pkgconfig/facade-face.pc
	rm -f $(PREFIX)/lib/pkgconfig/facade-bind.pc
	rm -f $(PREFIX)/lib/libipc.a

example: example_app example_face

example_app: examples/example_app.c
	cc -std=c99 -Wall -O2 -o $@ $< $(shell PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig pkg-config --cflags --libs facade-bind)

example_face: examples/example_facade.c
	cc -std=c99 -Wall -O2 -o $@ $< $(shell PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig pkg-config --cflags --libs facade-face)
