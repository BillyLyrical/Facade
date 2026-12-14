PYTHON  ?= python3
BIND_DIR = ../../facade/src/bind
LIB_DIR  = ../../facade/lib

EXT_SUFFIX = $(shell $(PYTHON) -c "import sysconfig; print(sysconfig.get_config_var('EXT_SUFFIX'))")

include ../../config.mk
.PHONY: all clean install

all: _facade_bind$(EXT_SUFFIX)

_facade_bind$(EXT_SUFFIX): _facade_bind.o
	$(CC) -shared -o $@ $^ -L$(LIB_DIR) -lfacade-bind

# Source still carries the old masque name; output is facade_*
_masque_bind.o: _masque_bind.c $(BIND_DIR)/bind.h
	$(CC) -std=c99 -Wall -fPIC -O2 \
		-I$(FACADE_SDK_INC) \
		-I$(BIND_DIR) \
		-I$(BIND_DIR)/../com \
		-I$(shell $(PYTHON) -c "import sysconfig; print(sysconfig.get_path('include'))") \
		-c $< -o $@

_facade_bind$(EXT_SUFFIX): _masque_bind.o
	$(CC) -shared -o $@ $^ -L$(LIB_DIR) -lfacade-bind

install: _facade_bind$(EXT_SUFFIX)
	$(PYTHON) -c "import site; print(site.getsitepackages()[0])" | \
		xargs -I{} cp _facade_bind$(EXT_SUFFIX) {}
	cp -r facade {}

clean:
	rm -f *.o _facade_bind*.so
