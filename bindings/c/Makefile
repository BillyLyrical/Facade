PREFIX ?= $(HOME)/.masque

.PHONY: install uninstall example

install:
	mkdir -p $(PREFIX)/include/masque
	mkdir -p $(PREFIX)/lib/pkgconfig
	cp masque/masque-bind.h $(PREFIX)/include/masque/
	cp masque/masque-face.h $(PREFIX)/include/masque/
	cp masque-bind.pc $(PREFIX)/lib/pkgconfig/
	cp masque-face.pc $(PREFIX)/lib/pkgconfig/
	@echo ""
	@echo "Installed to $(PREFIX)"
	@echo ""
	@echo "  Headers:  $(PREFIX)/include/masque/"
	@echo "  pkg-config: PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig"
	@echo ""
	@echo "Compile with:"
	@echo "  cc -o myapp myapp.c \$$(pkg-config --cflags --libs masque-bind)"
	@echo ""

uninstall:
	rm -f $(PREFIX)/include/masque/masque-bind.h
	rm -f $(PREFIX)/include/masque/masque-face.h
	rm -f $(PREFIX)/lib/pkgconfig/masque-bind.pc
	rm -f $(PREFIX)/lib/pkgconfig/masque-face.pc
	rmdir $(PREFIX)/include/masque 2>/dev/null || true
	rmdir $(PREFIX)/lib/pkgconfig 2>/dev/null || true

example: example_app example_facade

example_app: examples/example_app.c
	cc -std=c99 -Wall -O2 -o $@ $< -I. $(shell PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig pkg-config --cflags --libs masque-bind)

example_facade: examples/example_facade.c
	cc -std=c99 -Wall -O2 -o $@ $< -I. $(shell PKG_CONFIG_PATH=$(PREFIX)/lib/pkgconfig pkg-config --cflags --libs masque-face)
