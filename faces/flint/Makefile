# flint — FLTK face for Facade
# FLTK discovery: FLTK_CONFIG > FLTK_DIR/{,bin/}fltk-config > PATH > ../../fltk

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O2

# --- FLTK ---
# Prefer an explicit FLTK_DIR build/prefix, then PATH, then sibling checkout
# (Facade/fltk — three levels up from faces/flint; only once it has fltk-config).
FLTK_DIR ?= $(firstword \
	$(wildcard $(abspath ../../../fltk)) \
	$(wildcard $(HOME)/dev/Facade/fltk))

ifeq ($(origin FLTK_CONFIG), undefined)
  FLTK_CONFIG := $(firstword \
	$(wildcard $(FLTK_DIR)/bin/fltk-config) \
	$(wildcard $(FLTK_DIR)/fltk-config) \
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

all: flint

flint: main.o flint.o widget.o stylesheet.o
	$(CXX) -o $@ $^ $(LDLIBS)

main.o: main.cpp flint.h widget.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

flint.o: flint.cpp flint.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

widget.o: widget.cpp widget.h flint.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

stylesheet.o: stylesheet.cpp flint.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

install: flint
	cp flint $(HOME)/bin/

clean:
	rm -f *.o flint
