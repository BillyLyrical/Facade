/* test_parse_emit.c */
/* Emission format tests: verify binary output structure */

#include "../test_helpers.h"
#include "../../facade/src/broker/parse/parser.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(expr, msg) do { \
    tests_run++; \
    if (!(expr)) { \
        log_error("FAIL: %s (line %d)", msg, __LINE__); \
    } else { \
        tests_passed++; \
    } \
} while(0)

static void test_emit_empty(void) {
    log_debug("test_emit_empty...");
    FacadeStream s = facade_emit(NULL);
    ASSERT(s.bytes == NULL, "NULL tree produces NULL stream");
    ASSERT(s.size == 0, "NULL tree produces size 0");
}

static void test_emit_simple(void) {
    log_debug("test_emit_simple...");
    const char *src = "Window[ title(\"A\") ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse simple");
    if (!t) return;

    FacadeStream s = facade_emit(t);
    ASSERT(s.size > 0, "emitted bytes");
    ASSERT(s.bytes != NULL, "bytes not NULL");

    /* Verify: i32 opcode (2=App) + widget + property + i32 0 terminator */
    ASSERT(s.size >= 8, "minimum size for opcode + terminator");

    /* First 4 bytes: App opcode = 2 (little-endian) */
    ASSERT(s.bytes[0] == 2, "opcode byte 0 = 2 (APP)");
    ASSERT(s.bytes[1] == 0, "opcode byte 1 = 0");
    ASSERT(s.bytes[2] == 0, "opcode byte 2 = 0");
    ASSERT(s.bytes[3] == 0, "opcode byte 3 = 0");

    /* Last 4 bytes: terminator = 0 */
    ASSERT(s.bytes[s.size - 4] == 0, "terminator byte 0 = 0");
    ASSERT(s.bytes[s.size - 3] == 0, "terminator byte 1 = 0");
    ASSERT(s.bytes[s.size - 2] == 0, "terminator byte 2 = 0");
    ASSERT(s.bytes[s.size - 1] == 0, "terminator byte 3 = 0");

    facade_stream_free(s);
    facade_tree_free(t);
}

static void test_emit_string_value(void) {
    log_debug("test_emit_string_value...");
    const char *src = "Label[ text(\"Hello\") ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse label");
    if (!t) return;

    FacadeStream s = facade_emit(t);
    /* Find "Hello" in the output */
    int found = 0;
    for (uint32_t i = 0; i + 5 <= s.size; i++) {
        if (memcmp(s.bytes + i, "Hello", 5) == 0) {
            found = 1;
            break;
        }
    }
    ASSERT(found, "string 'Hello' found in emission");

    facade_stream_free(s);
    facade_tree_free(t);
}

static void test_emit_int_value(void) {
    log_debug("test_emit_int_value...");
    const char *src = "Window[ width(400) ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse window with width");
    if (!t) return;

    FacadeStream s = facade_emit(t);
    /* 400 = 0x90 0x01 0x00 0x00 in little-endian */
    int found = 0;
    for (uint32_t i = 0; i + 4 <= s.size; i++) {
        if (s.bytes[i] == 0x90 && s.bytes[i+1] == 0x01 &&
            s.bytes[i+2] == 0x00 && s.bytes[i+3] == 0x00) {
            found = 1;
            break;
        }
    }
    ASSERT(found, "int value 400 found in emission");

    facade_stream_free(s);
    facade_tree_free(t);
}

static void test_emit_bool_value(void) {
    log_debug("test_emit_bool_value...");
    const char *src = "Entry[ password(true) ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse entry with password");
    if (!t) return;

    FacadeStream s = facade_emit(t);
    /* bool true = tag(4) + byte(1) */
    int found = 0;
    for (uint32_t i = 0; i + 2 <= s.size; i++) {
        if (s.bytes[i] == 4 && s.bytes[i+1] == 1) {
            found = 1;
            break;
        }
    }
    ASSERT(found, "bool true found in emission");

    facade_stream_free(s);
    facade_tree_free(t);
}

static void test_emit_negative_opcode(void) {
    log_debug("test_emit_negative_opcode...");
    const char *src = "Window[ title(\"A\") ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse window");
    if (!t) return;

    FacadeStream s = facade_emit(t);
    /* Property opcode is stored as -opcode (negated) */
    /* PROP_TITLE = 4, so -4 = 0xFC FF FF FF in little-endian */
    int found = 0;
    for (uint32_t i = 4; i + 4 <= s.size; i++) {
        if (s.bytes[i] == 0xFC && s.bytes[i+1] == 0xFF &&
            s.bytes[i+2] == 0xFF && s.bytes[i+3] == 0xFF) {
            found = 1;
            break;
        }
    }
    ASSERT(found, "negated property opcode found");

    facade_stream_free(s);
    facade_tree_free(t);
}

static void test_emit_nesting(void) {
    log_debug("test_emit_nesting...");
    const char *src = "Window[ Box[ Label[ text(\"X\") ] ] ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse nested");
    if (!t) return;

    FacadeStream s = facade_emit(t);
    ASSERT(s.size > 20, "nested emission has substantial size");

    /* Should have 4 widget opcodes (App + Window + Box + Label) */
    int widget_count = 0;
    for (uint32_t i = 0; i + 3 < s.size; i += 4) {
        uint32_t val = s.bytes[i] | (s.bytes[i+1] << 8) |
                       (s.bytes[i+2] << 16) | (s.bytes[i+3] << 24);
        if (val == 2 || val == 3 || val == 5 || val == 6)
            widget_count++;
    }
    ASSERT(widget_count >= 4, "at least 4 widget opcodes in stream");

    facade_stream_free(s);
    facade_tree_free(t);
}

/* Bind tag must match the default's type — not always TAG_BIND_STRING. */
static void test_emit_bind_tag(void) {
    log_debug("test_emit_bind_tag...");
    const char *src = "Window[ Label[ text(Var[ bind(\"n\") default(42) ]) ] ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse bind with int default");
    if (!t) return;

    FacadeStream s = facade_emit(t);
    /* TAG_BIND_INT = -2 = 0xFE as the value-type byte after the prop opcode */
    int found_bind_int = 0;
    for (uint32_t i = 0; i < s.size; i++) {
        if ((int8_t)s.bytes[i] == TAG_BIND_INT) {
            found_bind_int = 1;
            break;
        }
    }
    ASSERT(found_bind_int, "TAG_BIND_INT present for int default");

    facade_stream_free(s);
    facade_tree_free(t);
}

int main(void) {
    log_init(NULL);
    init_fixture_dir();
    log_info("=== test_parse_emit ===");
    test_emit_empty();
    test_emit_simple();
    test_emit_string_value();
    test_emit_int_value();
    test_emit_bool_value();
    test_emit_negative_opcode();
    test_emit_nesting();
    test_emit_bind_tag();
    log_info("%d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
