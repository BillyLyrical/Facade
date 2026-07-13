CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2
PARSE_DIR ?= ../../src/masqued/parse

.PHONY: all clean test

TESTS = test_parse_basic test_parse_errors test_parse_binding test_parse_emit test_parse_translate test_macro

all: $(TESTS)

test_parse_basic: test_parse_basic.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/lookups.o
	$(CC) $(CFLAGS) -o $@ $^

test_parse_errors: test_parse_errors.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/lookups.o
	$(CC) $(CFLAGS) -o $@ $^

test_parse_binding: test_parse_binding.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/lookups.o
	$(CC) $(CFLAGS) -o $@ $^

test_parse_emit: test_parse_emit.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/lookups.o
	$(CC) $(CFLAGS) -o $@ $^

test_parse_translate: test_parse_translate.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/lookups.o $(PARSE_DIR)/translate.o
	$(CC) $(CFLAGS) -o $@ $^

test_macro: test_macro.o $(PARSE_DIR)/macro_serialize.o $(PARSE_DIR)/macro_registry.o $(PARSE_DIR)/macro_expand.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/lookups.o
	$(CC) $(CFLAGS) -o $@ $^

%.o: %.c $(PARSE_DIR)/parser.h
	$(CC) $(CFLAGS) -c $< -o $@

test: $(TESTS)
	@failed=0; \
	for t in $(TESTS); do \
		echo "--- $$t ---"; \
		if ./$$t; then \
			echo ""; \
		else \
			failed=$$((failed + 1)); \
			echo ""; \
		fi; \
	done; \
	if [ $$failed -gt 0 ]; then \
		echo "$$failed test suite(s) failed"; \
		exit 1; \
	else \
		echo "All test suites passed"; \
	fi

clean:
	rm -f *.o $(TESTS)
