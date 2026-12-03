CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

SPEC_DIR = ../../widgets/spec
TOOLS_DIR = ../../widgets/tools

OBJS = parser.o validate.o emitter.o translate.o lookups.o macro_serialize.o macro_registry.o macro_expand.o macro_expand_pass.o

include ../../../../config.mk
.PHONY: all clean gen

all: $(OBJS)

# --- Code generation from spec files ---

# Generated sources are checked in (opcodes.h, lookups.c).
# compile_spec.pl still writes the pre-reorg layout; regenerate manually after
# retargeting it. Do not make the build depend on a broken generator.
gen:
	@echo "compile_spec.pl output paths are stale (expects facade/spec + src/broker/parse)."
	@echo "Checked-in opcodes.h / lookups.c are used as-is."

opcodes.h lookups.c:
	@test -f $@ || { echo "missing $@"; exit 1; }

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

macro_serialize.o: macro_serialize.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@

macro_registry.o: macro_registry.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@

macro_expand.o: macro_expand.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@

macro_expand_pass.o: macro_expand_pass.c parser.h opcodes.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o opcodes.h lookups.c
