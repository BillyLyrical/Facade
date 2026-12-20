CC      ?= gcc
# _POSIX_C_SOURCE: log.c needs clock_gettime / localtime_r. Keep log.o
# test-local (log_test.o) so this Makefile never clobbers the shared
# facade/src/com/log.o that the .so links — the generic %.o rule would
# otherwise rebuild it with these CFLAGS whenever parser.h changes.
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -O2 -DFACADE_LOG_FILE -DFACADE_LOG_TESTING -D_POSIX_C_SOURCE=200809L
PARSE_DIR ?= ../../facade/src/broker/parse

LOG_SRC = ../../facade/src/com/log.c
LOG_OBJ = log_test.o
MACRO_OBJS = $(PARSE_DIR)/macro_serialize.o $(PARSE_DIR)/macro_registry.o $(PARSE_DIR)/macro_expand.o $(PARSE_DIR)/macro_expand_pass.o
PARSE_OBJS = $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/emitter.o $(PARSE_DIR)/lookups.o $(MACRO_OBJS) $(LOG_OBJ)

include ../../config.mk
.PHONY: all clean test

TESTS = test_parse_basic test_parse_errors test_parse_binding test_parse_emit test_parse_translate test_macro test_macro_parse test_lint

all: $(TESTS)

$(LOG_OBJ): $(LOG_SRC)
	$(CC) $(CFLAGS) -c $< -o $@

test_parse_basic: test_parse_basic.o $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_parse_errors: test_parse_errors.o $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_parse_binding: test_parse_binding.o $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_parse_emit: test_parse_emit.o $(PARSE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

test_parse_translate: test_parse_translate.o $(PARSE_OBJS) $(PARSE_DIR)/translate.o
	$(CC) $(CFLAGS) -o $@ $^

test_macro: test_macro.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/lookups.o $(MACRO_OBJS) $(LOG_OBJ)
	$(CC) $(CFLAGS) -o $@ $^

test_macro_parse: test_macro_parse.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/lookups.o $(MACRO_OBJS) $(LOG_OBJ)
	$(CC) $(CFLAGS) -o $@ $^

test_lint: test_lint.o $(PARSE_DIR)/parser.o $(PARSE_DIR)/validate.o $(PARSE_DIR)/lint.o $(PARSE_DIR)/lookups.o $(MACRO_OBJS) $(LOG_OBJ)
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
