# config.mk — shared build settings for Facade
# Included from every Makefile so NNG_DIR has one source of truth.

# Directory containing this file == Facade root.
FACADE_ROOT := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))

# nng: prefer a checkout next to this tree, then historical locations.
# Override anytime:  make NNG_DIR=/path/to/nng
NNG_DIR ?= $(firstword \
	$(wildcard $(FACADE_ROOT)/../nng) \
	$(wildcard $(HOME)/dev/nng))

# Headers live in $(NNG_DIR)/include; libraries in $(NNG_DIR)/build.
NNG_INC := $(NNG_DIR)/include
NNG_LIB := $(NNG_DIR)/build

# picoquic is optional (QUIC transport). Same discovery pattern as nng.
PICOQUIC_DIR ?= $(firstword \
	$(wildcard $(FACADE_ROOT)/../picoquic) \
	$(wildcard $(HOME)/dev/picoquic))

# clay + raylib for the rapture face (optional).
CLAY_DIR ?= $(firstword \
	$(wildcard $(FACADE_ROOT)/../clay) \
	$(wildcard $(HOME)/dev/clay))
RAYLIB_DIR ?= $(firstword \
	$(wildcard $(FACADE_ROOT)/../raylib) \
	$(wildcard $(HOME)/dev/raylib))

# Public C SDK (year-versioned symlink tree). Headers use #include <facade/…>.
# Export only — do NOT touch CFLAGS here: several Makefiles do
# `include config.mk` before `CFLAGS ?= … -fPIC`, and an early
# `CFLAGS +=` would materialize CFLAGS and skip their defaults.
# Consumers add `-I$(FACADE_SDK_INC)` after their own CFLAGS setup.
# Year epoch matches widget spec / SONAMEs — see VERSION and facade/spec/plan.md.
FACADE_SDK_YEAR ?= $(shell cat $(FACADE_ROOT)/VERSION 2>/dev/null || echo 2025)
FACADE_SDK_INC := $(FACADE_ROOT)/facade/sdk/$(FACADE_SDK_YEAR)/include

export NNG_DIR NNG_INC NNG_LIB PICOQUIC_DIR CLAY_DIR RAYLIB_DIR
export FACADE_SDK_YEAR FACADE_SDK_INC
