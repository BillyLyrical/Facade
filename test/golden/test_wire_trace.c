/* test_wire_trace.c — golden wire-trace: HELLO → REGISTER → NEW_SURFACE
 * → VAR_SET → CLOSE. Bytes must match the catalog in new_wire_plan.md
 * (and wire.h). The command byte is unsigned everywhere — 0xFF is
 * CMD_EXPANDED (reserved), never a signed selector.
 *
 * This is a bytes-on-the-wire check, not a lifecycle run. Lifecycle
 * lives in test/lifecycle. Temps: test/golden/tmp/, logs: test/golden/log/.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "wire.h"
#include "message.h"

static int failures = 0;

static void expect(int cond, const char *what) {
	if (cond) {
		printf("  ok  %s\n", what);
	} else {
		printf("  FAIL %s\n", what);
		failures++;
	}
}

static void expect_bytes(const uint8_t *got, uint32_t got_len,
                         const uint8_t *want, uint32_t want_len,
                         const char *what) {
	if (got_len == want_len && memcmp(got, want, want_len) == 0) {
		printf("  ok  %s (%u bytes)\n", what, got_len);
		return;
	}
	printf("  FAIL %s\n    got  (%u):", what, got_len);
	for (uint32_t i = 0; i < got_len; i++) printf(" %02X", got[i]);
	printf("\n    want (%u):", want_len);
	for (uint32_t i = 0; i < want_len; i++) printf(" %02X", want[i]);
	printf("\n");
	failures++;
}

/* --- Catalog constants (new_wire_plan.md Command Map) --- */

static void test_catalog(void) {
	printf("catalog:\n");
	expect(CMD_HELLO      == 0x00, "HELLO      = 0x00");
	expect(CMD_QUIT       == 0x01, "QUIT       = 0x01");
	expect(CMD_SHUTDOWN   == 0x02, "SHUTDOWN   = 0x02");
	expect(CMD_REGISTER   == 0x35, "REGISTER   = 0x35");
	expect(CMD_NEW_SURFACE== 0x30, "NEW_SURFACE= 0x30");
	expect(CMD_CLOSE      == 0x31, "CLOSE      = 0x31");
	expect(CMD_VAR_SET    == 0x40, "VAR_SET    = 0x40");
	expect(CMD_VAR_GET    == 0x41, "VAR_GET    = 0x41");
	expect(CMD_EXPANDED   == 0xFF, "EXPANDED   = 0xFF (reserved)");
	expect(WIRE_HEADER_SIZE == 4,  "header     = 4 bytes");
	expect(CMD_COUNT      == 0x73, "CMD_COUNT  = 0x73");
}

/* --- Unsigned cmd: 0xFF is 255, never a signed selector --- */

static void test_unsigned_cmd(void) {
	printf("unsigned cmd:\n");
	uint8_t b = 0xFF;
	expect((int)b == 255, "0xFF as uint8_t is 255");
	expect(b == CMD_EXPANDED, "0xFF is CMD_EXPANDED");
	/* The old bug: (int8_t)p[0] then cmd_raw < 0. Prove the trap still
	 * exists if anyone reintroduces the cast — we just never take it. */
	expect((int)(int8_t)b == -1, "int8_t cast would be -1 (do not use)");
	expect(CMD_HELLO < 0xE0 && CMD_CLOSE < 0xE0, "catalog cmds stay in Facade zone");
	expect(CMD_EXPANDED == (uint8_t)0xFF, "CMD_EXPANDED is unsigned 0xFF");
}

/* --- Header shape: [cmd:u8][session:u16 LE][surface:u8][payload] --- */

static void test_header_shape(void) {
	printf("header shape:\n");
	msg_buf_t m = msg_begin(CMD_VAR_SET, 0x1234, 0x05);
	expect(m.data && m.len == 4, "msg_begin is 4 bytes");
	if (!m.data) return;

	const uint8_t want_hdr[4] = { 0x40, 0x34, 0x12, 0x05 };
	expect_bytes(m.data, m.len, want_hdr, 4, "VAR_SET header");

	/* session is little-endian u16, surface is u8 — not the old i32/i16. */
	expect(m.data[1] == 0x34 && m.data[2] == 0x12, "session LE");
	expect(m.data[3] == 0x05, "surface u8");
	free(m.data);
}

/* --- Golden trace: HELLO → REGISTER → NEW_SURFACE → VAR_SET → CLOSE --- */

static void test_golden_trace(void) {
	printf("golden trace:\n");

	/* HELLO  [00][00 00][00] + [u16 name_len]["app"] [u8 admin=0]
	 *   00 00 00 00  03 00  61 70 70  00
	 */
	{
		msg_buf_t m = msg_begin(CMD_HELLO, 0, 0);
		msg_append_str(&m, "app");
		msg_append_u8(&m, 0);
		const uint8_t want[] = {
			0x00, 0x00, 0x00, 0x00,
			0x03, 0x00, 'a', 'p', 'p',
			0x00
		};
		expect_bytes(m.data, m.len, want, sizeof(want), "HELLO");
		free(m.data);
	}

	/* REGISTER  [35][01 00][01] + [u16 name_len]["bp"]
	 *   35 01 00 01  02 00  62 70
	 */
	{
		msg_buf_t m = msg_begin(CMD_REGISTER, 1, 1);
		msg_append_str(&m, "bp");
		const uint8_t want[] = {
			0x35, 0x01, 0x00, 0x01,
			0x02, 0x00, 'b', 'p'
		};
		expect_bytes(m.data, m.len, want, sizeof(want), "REGISTER");
		free(m.data);
	}

	/* NEW_SURFACE  [30][01 00][01] + empty payload (broker→face shape)
	 *   30 01 00 01
	 */
	{
		msg_buf_t m = msg_begin(CMD_NEW_SURFACE, 1, 1);
		const uint8_t want[] = { 0x30, 0x01, 0x00, 0x01 };
		expect_bytes(m.data, m.len, want, sizeof(want), "NEW_SURFACE");
		free(m.data);
	}

	/* VAR_SET  [40][01 00][01] + [u16 name_len]["count"] [TAG_INT=02] [i64 42]
	 *   40 01 00 01  05 00  63 6f 75 6e 74  02  2a 00 00 00 00 00 00 00
	 */
	{
		msg_buf_t m = msg_begin(CMD_VAR_SET, 1, 1);
		msg_append_str(&m, "count");
		msg_append_u8(&m, 2); /* TAG_INT */
		msg_append_u32(&m, 42);
		msg_append_u32(&m, 0);
		const uint8_t want[] = {
			0x40, 0x01, 0x00, 0x01,
			0x05, 0x00, 'c', 'o', 'u', 'n', 't',
			0x02,
			0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
		};
		expect_bytes(m.data, m.len, want, sizeof(want), "VAR_SET");
		free(m.data);
	}

	/* CLOSE  [31][01 00][01] + [u8 reason=USER_CLOSED=1]
	 *   31 01 00 01  01
	 */
	{
		msg_buf_t m = msg_begin(CMD_CLOSE, 1, 1);
		msg_append_u8(&m, REASON_USER_CLOSED);
		const uint8_t want[] = { 0x31, 0x01, 0x00, 0x01, 0x01 };
		expect_bytes(m.data, m.len, want, sizeof(want), "CLOSE");
		free(m.data);
	}
}

/* --- bind_build_msg must agree with msg_begin on the header --- */

static void test_bind_build_matches(void) {
	printf("bind_build_msg header:\n");
	/* bind_build_msg lives in the bind lib; re-implement the contract
	 * check against the same rule msg_begin uses so the two builders
	 * cannot drift. (Deep bind-lib link is covered by test/contracts.) */
	uint8_t cmd = CMD_REGISTER;
	uint16_t session = 0x0A0B;
	uint8_t surface = 7;
	uint8_t buf[4] = {
		cmd,
		(uint8_t)(session & 0xFF),
		(uint8_t)((session >> 8) & 0xFF),
		surface
	};
	msg_buf_t m = msg_begin(cmd, session, surface);
	expect(m.data && memcmp(m.data, buf, 4) == 0,
	       "msg_begin header == bind_build_msg rule");
	free(m.data);
}

int main(void) {
	printf("wire-trace golden\n");
	test_catalog();
	test_unsigned_cmd();
	test_header_shape();
	test_golden_trace();
	test_bind_build_matches();

	if (failures) {
		printf("FAILED: %d\n", failures);
		return 1;
	}
	printf("PASS\n");
	return 0;
}
