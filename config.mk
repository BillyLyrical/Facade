# config.mk — shared build settings for Facade-1
# Included from every Makefile so NNG_DIR has one source of truth.

# Directory containing this file == Facade-1 root.
FACADE_ROOT := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))

# nng: prefer a checkout next to Facade-1, then historical locations.
# Override anytime:  make NNG_DIR=/path/to/nng
NNG_DIR ?= $(firstword \
	$(wildcard $(FACADE_ROOT)/../nng) \
	$(wildcard $(HOME)/dev/nng) \
	$(wildcard /home/facade/dev/nng) \
	$(wildcard /home/masque/dev/nng))

# Headers live in $(NNG_DIR)/include; libraries in $(NNG_DIR)/build.
NNG_INC := $(NNG_DIR)/include
NNG_LIB := $(NNG_DIR)/build

# picoquic is optional (QUIC transport). Same discovery pattern as nng.
PICOQUIC_DIR ?= $(firstword \
	$(wildcard $(FACADE_ROOT)/../picoquic) \
	$(wildcard $(HOME)/dev/picoquic) \
	$(wildcard /home/facade/dev/picoquic) \
	$(wildcard /home/masque/dev/picoquic))

# clay + raylib for the rapture face (optional).
CLAY_DIR ?= $(firstword \
	$(wildcard $(FACADE_ROOT)/../clay) \
	$(wildcard $(HOME)/dev/clay))
RAYLIB_DIR ?= $(firstword \
	$(wildcard $(FACADE_ROOT)/../raylib) \
	$(wildcard $(HOME)/dev/raylib))

export NNG_DIR NNG_INC NNG_LIB PICOQUIC_DIR CLAY_DIR RAYLIB_DIR
