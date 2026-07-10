PYTHON  ?= python3
BIND_DIR = ../../masque/src/bind
LIB_DIR  = ../../masque/lib

EXT_SUFFIX = $(shell $(PYTHON) -c "import sysconfig; print(sysconfig.get_config_var('EXT_SUFFIX'))")

.PHONY: all clean install

all: _masque_bind$(EXT_SUFFIX)

_masque_bind$(EXT_SUFFIX): _masque_bind.o
	$(CC) -shared -o $@ $^ -L$(LIB_DIR) -lmasque-bind

_masque_bind.o: _masque_bind.c $(BIND_DIR)/bind.h
	$(CC) -std=c99 -Wall -fPIC -O2 \
		-I$(BIND_DIR) \
		-I$(BIND_DIR)/../com \
		-I$(shell $(PYTHON) -c "import sysconfig; print(sysconfig.get_path('include'))") \
		-c $< -o $@

install: _masque_bind$(EXT_SUFFIX)
	$(PYTHON) -c "import site; print(site.getsitepackages()[0])" | \
		xargs -I{} cp _masque_bind$(EXT_SUFFIX) {}
	cp -r masque {}

clean:
	rm -f *.o _masque_bind*.so
