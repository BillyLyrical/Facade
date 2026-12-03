PREFIX ?= $(HOME)/.face

include ../../config.mk
.PHONY: install uninstall example

install:
	mkdir -p $(PREFIX)/include/facade
	mkdir -p $(PREFIX)/lib/pkgconfig
	cp facade/facade-bind.h $(PREFIX)/include/facade/
	cp facade/facade-face.h $(PREFIX)/include/facade/
	cp facade-bind.pc $(PREFIX)/lib/pkgconfig/
	cp facade-face.pc $(PREFIX)/lib/pkgconfig/
	@echo ""
	@echo "Installed to $(PREFIX)"
	@echo ""
	@echo "  Headers:  $(PREFIX)/include/facade/"
	@echo "  pkg-config: PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig"
	@echo ""
	@echo "Compile with:"
	@echo "  cc -o myapp myapp.c \$$(pkg-config --cflags --libs facade-bind)"
	@echo ""

uninstall:
	rm -f $(PREFIX)/include/facade/facade-bind.h
	rm -f $(PREFIX)/include/facade/facade-face.h
	rm -f $(PREFIX)/lib/pkgconfig/facade-bind.pc
	rm -f $(PREFIX)/lib/pkgconfig/facade-face.pc
	rmdir $(PREFIX)/include/facade 2>/dev/null || true
	rmdir $(PREFIX)/lib/pkgconfig 2>/dev/null || true

example: example_app example_face

example_app: examples/example_app.c
	cc -std=c99 -Wall -O2 -o $@ $< -I. $(shell PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig pkg-config --cflags --libs facade-bind)

example_face: examples/example_face.c
	cc -std=c99 -Wall -O2 -o $@ $< -I. $(shell PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig pkg-config --cflags --libs facade-face)
