CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -fPIC -fvisibility=hidden

# Widget/property definitions live in facade/spec/ (single home).
SPEC_DIR = ../../../spec
TOOLS_DIR = ../../../tools

OBJS = parser.o validate.o emitter.o translate.o lookups.o lint.o macro_serialize.o macro_registry.o macro_expand.o macro_expand_pass.o

include ../../../../config.mk
.PHONY: all clean gen

all: $(OBJS)

# --- Code generation from spec files ---

# Generated sources are checked in (opcodes.h, lookups.c).
# Run from facade/:  perl tools/make_master_spec.pl && perl tools/compile_spec.pl
# Widget/property home is facade/spec/ (not src/widgets — that copy is gone).
gen:
	@echo "cd facade && perl tools/make_master_spec.pl && perl tools/compile_spec.pl"
	@echo "Checked-in opcodes.h / lookups.c are used as-is unless you run the above."

opcodes.h lookups.c: ../../../spec/widgets.master ../../../spec/properties.master
	cd ../../.. && perl tools/compile_spec.pl

# --- Compilation ---

parser.o: parser.c scanner.c value_parse.c property_parse.c widget_parse.c opcodes.h parser.h
	$(CC) $(CFLAGS) -c $< -o $@

validate.o: validate.c opcodes.h
	$(CC) $(CFLAGS) -c $< -o $@

emitter.o: emitter.c opcodes.h
	$(CC) $(CFLAGS) -c $< -o $@

translate.o: translate.c
	$(CC) $(CFLAGS) -c $< -o $@

lookups.o: lookups.c opcodes.h
	$(CC) $(CFLAGS) -c $< -o $@

lint.o: lint.c lint.h parser.h opcodes.h
	$(CC) $(CFLAGS) -c $< -o $@

macro_serialize.o: macro_serialize.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@

macro_registry.o: macro_registry.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@

macro_expand.o: macro_expand.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@

macro_expand_pass.o: macro_expand_pass.c parser.h opcodes.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o
