# Facade C SDK
#
# Installs the year-versioned public surface (symlink tree, dereferenced)
# into $(PREFIX) so third-party apps/faces can build with:
#   pkg-config --cflags --libs facade-face   # or facade-bind

PREFIX ?= $(HOME)/.facade
FACADE_ROOT := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))/../..
include $(FACADE_ROOT)/config.mk
SDK_YEAR ?= $(FACADE_SDK_YEAR)
SDK_TREE := $(FACADE_ROOT)/facade/sdk/$(SDK_YEAR)/include/facade
OPCODES_HDR := $(FACADE_ROOT)/facade/src/broker/parse/opcodes.h

.PHONY: install uninstall example

install: $(OPCODES_HDR)
	@test -d $(SDK_TREE) || { echo "missing SDK tree: $(SDK_TREE)" >&2; exit 1; }
	mkdir -p $(PREFIX)/include/facade
	mkdir -p $(PREFIX)/lib/pkgconfig
	# cp -L: dereference symlinks → frozen snapshot for this year
	cp -L $(SDK_TREE)/*.h $(PREFIX)/include/facade/
	sed -e 's|@PREFIX@|$(PREFIX)|g' -e 's|@SDK_YEAR@|$(SDK_YEAR)|g' facade-face.pc > $(PREFIX)/lib/pkgconfig/facade-face.pc
	sed -e 's|@PREFIX@|$(PREFIX)|g' -e 's|@SDK_YEAR@|$(SDK_YEAR)|g' facade-bind.pc > $(PREFIX)/lib/pkgconfig/facade-bind.pc
	cp $(FACADE_ROOT)/facade/src/com/libipc.a $(PREFIX)/lib/ 2>/dev/null || true
	@echo "Installed SDK $(SDK_YEAR) to $(PREFIX)"
	@echo "  export PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig"
	@echo "  pkg-config --cflags --libs facade-face"

$(OPCODES_HDR):
	$(MAKE) -C $(FACADE_ROOT)/facade/src/broker/parse opcodes.h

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
