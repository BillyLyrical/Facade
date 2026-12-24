# flintlock — FLTK face for Facade
# FLTK discovery: FLTK_CONFIG > FLTK_DIR/{,bin/}fltk-config > PATH

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O2

# --- FLTK ---
# Discovery (matches plan.md): FLTK_CONFIG explicit > FLTK_DIR (user-set
# prefix) > PATH. No package name, version, or sibling source tree is
# pinned — whatever fltk-config is installed (distro dev pkg, source
# --prefix install) supplies the flags.
ifeq ($(origin FLTK_CONFIG), undefined)
  FLTK_CONFIG := $(firstword \
	$(if $(FLTK_DIR),$(wildcard $(FLTK_DIR)/bin/fltk-config) $(wildcard $(FLTK_DIR)/fltk-config)) \
	$(shell command -v fltk-config 2>/dev/null))
endif

ifeq ($(FLTK_CONFIG),)
  $(error fltk-config not found — install FLTK, or set FLTK_DIR=/path/to/fltk (built tree or prefix), or FLTK_CONFIG=/path/to/fltk-config)
endif

FLTK_CXXFLAGS := $(shell $(FLTK_CONFIG) --cxxflags)
FLTK_LDLIBS   := $(shell $(FLTK_CONFIG) --use-images --ldflags)

# --- Facade SDK ---
FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

FACADE_ROOT ?= $(abspath ../..)
include $(FACADE_ROOT)/config.mk

ifneq ($(shell pkg-config --exists facade-face 2>/dev/null && echo yes),yes)
  FACADE_CFLAGS :=
  FACADE_LIBS   := -L$(FACADE_ROOT)/facade/lib -lfacade-face \
                   -L$(FACADE_ROOT)/facade/src/com -lipc \
                   -Wl,-rpath,$(FACADE_HOME)/lib \
                   -Wl,-rpath,$(FACADE_ROOT)/facade/lib
else
  FACADE_CFLAGS := $(shell pkg-config --cflags facade-face)
  FACADE_LIBS   := $(shell pkg-config --libs facade-face)
endif

# FACADE_SDK_INC comes from config.mk (year-versioned <facade/…> headers)
CXXFLAGS += $(FACADE_CFLAGS) -I$(FACADE_SDK_INC) $(FLTK_CXXFLAGS) \
            $(shell pkg-config --cflags libcmark) \
            -DFACADE_LOG_FILE -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE
LDLIBS   += $(FACADE_LIBS) $(FLTK_LDLIBS) \
            $(shell pkg-config --libs libcmark) -lpthread

.PHONY: all clean install

all: flintlock

flintlock: main.o flintlock.o widget.o stylesheet.o
	$(CXX) -o $@ $^ $(LDLIBS)

main.o: main.cpp flintlock.h widget.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

flintlock.o: flintlock.cpp flintlock.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

widget.o: widget.cpp widget.h flintlock.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

stylesheet.o: stylesheet.cpp flintlock.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

install: flintlock
	cp flintlock $(HOME)/bin/

clean:
	rm -f *.o flintlock
