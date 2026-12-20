include ../../config.mk

FACADE_HOME ?= $(HOME)/.facade

# brochure — Go markdown reader over the Facade bind wire.
# Needs facade/lib/libfacade-bind.so (make -C facade/src/bind && tools/update.sh,
# or the in-tree facade/lib the other apps already link against).
#
# rpath: installed home first (deploy target has no repo), in-tree second
# (dev before update.sh). Matches facaded's BIN_LDFLAGS. Never bake a
# build-tree-only path — the binary would be unrunnable after deploy.

export CGO_CFLAGS  := -I$(FACADE_SDK_INC) -I$(FACADE_ROOT)/facade/src/bind -I$(FACADE_ROOT)/facade/src/com
export CGO_LDFLAGS := -L$(FACADE_ROOT)/facade/lib -lfacade-bind -lnng \
	-Wl,-rpath,$(FACADE_HOME)/lib -Wl,-rpath,$(FACADE_ROOT)/facade/lib

.PHONY: all clean install

all: brochure

brochure: main.go go.mod
	go build -o $@ .

install: brochure
	cp brochure ~/bin/
	mkdir -p ~/.facade/apps/brochure
	cp brochure.face landing.md ~/.facade/apps/brochure/

clean:
	rm -f brochure
	go clean ./... 2>/dev/null || true
