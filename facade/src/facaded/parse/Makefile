CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2

SPEC_DIR = ../../../spec
TOOLS_DIR = ../../../tools

OBJS = parser.o validate.o emitter.o translate.o lookups.o macro_serialize.o macro_registry.o macro_expand.o macro_expand_pass.o

.PHONY: all clean gen

all: $(OBJS)

# --- Code generation from spec files ---

gen: opcodes.h lookups.c

opcodes.h: $(SPEC_DIR)/widgets.master $(SPEC_DIR)/properties.master
	@echo "  GEN   $@"
	@cd ../../../ && perl tools/compile_spec.pl

lookups.c: $(SPEC_DIR)/widgets.master $(SPEC_DIR)/properties.master
	@echo "  GEN   $@"
	@cd ../../../ && perl tools/compile_spec.pl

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
