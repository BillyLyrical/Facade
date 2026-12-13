/* main.c */
/* visage — Facaded Face explorer: swap faces on live sessions */

#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

#include "../../facade/src/bind/bind.h"
#include "../../facade/src/com/wire.h"
#include "../../facade/src/log.h"

static facade_bind_t *bind = NULL;
static uint16_t g_surface_id = 0;
static volatile int g_remaining = 1;

static void sighandler(int sig) { (void)sig; g_remaining = 0; }

static void status(const char *msg) {
	if (bind && g_surface_id)
		facade_bind_send_var_string_to(bind, g_surface_id, "status", msg);
}

static int read_wire_str(const uint8_t *payload, uint16_t len, uint16_t *off,
                         char *out, int out_cap) {
	if (*off + 2 > len) return -1;
	uint16_t slen = (uint16_t)payload[*off] | ((uint16_t)payload[*off + 1] << 8);
	*off += 2;
	if (*off + slen > len) return -1;
	int n = slen < (uint16_t)(out_cap - 1) ? slen : out_cap - 1;
	memcpy(out, payload + *off, n);
	out[n] = '\0';
	*off += slen;
	return 0;
}

/* STATE_SESSIONS: u16 count; per row u32 id, str name, str identity,
 * u8 admin, u8 active surfaces. Show name[identity] ×n [*]. */
static void handle_state_sessions(const uint8_t *payload, uint16_t len) {
	if (len < 2 || !bind || !g_surface_id) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char list[1024];
	size_t pos = 0;
	uint16_t off = 2;

	list[0] = '\0';
	for (uint16_t i = 0; i < count && off < len; i++) {
		char name[64], identity[64];
		if (off + 4 > len) break;
		off += 4; /* session id — not needed for the list */
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (read_wire_str(payload, len, &off, identity, sizeof(identity)) < 0) break;
		if (off + 2 > len) break;
		uint8_t is_admin = payload[off++];
		uint8_t active = payload[off++];

		char row[160];
		int w;
		if (identity[0])
			w = snprintf(row, sizeof(row), "%s[%s]%s ×%u",
			             name, identity, is_admin ? "*" : "", active);
		else
			w = snprintf(row, sizeof(row), "%s%s ×%u",
			             name, is_admin ? "*" : "", active);
		if (w < 0 || (size_t)w >= sizeof(row)) continue;
		if (pos > 0 && pos + 3 < sizeof(list)) {
			memcpy(list + pos, " · ", 3);
			pos += 3;
		}
		if (pos + (size_t)w >= sizeof(list)) break;
		memcpy(list + pos, row, (size_t)w);
		pos += (size_t)w;
		list[pos] = '\0';
	}
	if (pos == 0)
		snprintf(list, sizeof(list), "(none)");
	facade_bind_send_var_string_to(bind, g_surface_id, "sessions", list);
	log_info("visage: sessions: %s", list);
}

static void refresh_sessions(void) {
	if (bind)
		facade_bind_cmd_query_sessions(bind);
}

static void do_switch(const char *face) {
	char buf[128];
	/* Demo target: countdown. Future: selected session / all (empty filter). */
	int rc = facade_bind_cmd_switch_face(bind, face, "countdown");
	if (rc == 0)
		snprintf(buf, sizeof(buf), "countdown → %s…", face);
	else
		snprintf(buf, sizeof(buf), "switch %s failed: %s",
		         face, facade_bind_error_string(rc));
	status(buf);
	if (rc == 0)
		log_info("visage: requested countdown → '%s'", face);
	else
		log_error("visage: switch '%s' failed: %s",
		          face, facade_bind_error_string(rc));
}

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val, uint16_t val_len, void *ud) {
	(void)b; (void)type; (void)val; (void)val_len; (void)ud;
	if (!name) return;
	log_info("visage: signal '%s' sid=%u", name, surface_id);
	if (strcmp(name, "face_veneer") == 0) do_switch("veneer");
	else if (strcmp(name, "face_rapture") == 0) do_switch("rapture");
	else if (strcmp(name, "face_dandy") == 0) do_switch("dandy");
	else if (strcmp(name, "face_cockpit") == 0) do_switch("cockpit");
	else if (strcmp(name, "refresh_sessions") == 0) refresh_sessions();
	else if (strcmp(name, "exit") == 0) g_remaining = 0;
}

static void on_state(facade_bind_t *b, uint8_t cmd,
                     const uint8_t *payload, uint16_t len, void *ud) {
	(void)b; (void)ud;
	if (cmd == CMD_STATE_SESSIONS)
		handle_state_sessions(payload, len);
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)b; (void)reason; (void)ud;
	g_surface_id = surface_id;
	log_info("visage: surface %u ready", surface_id);
	status("Ready");
	refresh_sessions();
}

static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)reason; (void)text; (void)ud;
	log_info("visage: SURFACE_CLOSED sid=%u remaining=%u",
	         surface_id, remaining);
	if (remaining == 0) g_remaining = 0;
}

static void on_disconnected(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("visage: disconnected");
	g_remaining = 0;
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (!uri && argv[i][0] != '-')
			uri = argv[i];
	}

	const char *mh = getenv("FACADE_HOME");
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.facade", h ? h : "/tmp");
		mh = buf;
	}
	if (!uri) {
		static char buf[512];
		int rc = snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
		if (rc < 0 || (size_t)rc >= sizeof(buf)) {
			log_error("FACADE_HOME path too long");
			return 1;
		}
		uri = buf;
	}

	char log_path[256];
	int lrc = snprintf(log_path, sizeof(log_path), "%s/log/visage.log", mh);
	if (lrc < 0 || (size_t)lrc >= sizeof(log_path)) {
		fprintf(stderr, "FACADE_HOME path too long for log\n");
		return 1;
	}
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);
	log_info("visage starting: uri=%s", uri);

	bind = facade_bind_connect(uri);
	if (!bind) {
		log_error("connect failed: %s", uri);
		return 1;
	}

	facade_bind_on_signal(bind, "face_veneer", on_signal, NULL);
	facade_bind_on_signal(bind, "face_rapture", on_signal, NULL);
	facade_bind_on_signal(bind, "face_dandy", on_signal, NULL);
	facade_bind_on_signal(bind, "face_cockpit", on_signal, NULL);
	facade_bind_on_signal(bind, "refresh_sessions", on_signal, NULL);
	facade_bind_on_signal(bind, "exit", on_signal, NULL);
	facade_bind_on_state(bind, on_state, NULL);
	facade_bind_on_surface_ready(bind, on_surface_ready, NULL);
	facade_bind_on_surface_closed(bind, on_surface_closed, NULL);
	facade_bind_on_disconnected(bind, on_disconnected, NULL);

	/* Admin: CMD_SWITCH_FACE / CMD_STATE_SESSIONS are admin-only. */
	int rc = facade_bind_hello(bind, "visage", 1);
	if (rc != 0) {
		log_error("HELLO failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	char bp_path[512];
	int brc = snprintf(bp_path, sizeof(bp_path),
	                   "%s/apps/visage/visage.face", mh);
	if (brc < 0 || (size_t)brc >= sizeof(bp_path)) {
		log_error("FACADE_HOME path too long for blueprint");
		facade_bind_disconnect(bind);
		return 1;
	}
	FILE *f = fopen(bp_path, "r");
	if (!f) {
		/* hashed identity fallback: apps/visage=hash/visage.face via symlink */
		log_error("blueprint not found: %s", bp_path);
		facade_bind_disconnect(bind);
		return 1;
	}
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *bp = malloc((size_t)len + 1);
	if (!bp) { fclose(f); return 1; }
	size_t n = fread(bp, 1, (size_t)len, f);
	bp[n] = '\0';
	fclose(f);

	rc = facade_bind_register(bind, bp);
	free(bp);
	if (rc != 0) {
		log_error("REGISTER failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}
	log_info("visage: waiting for tree...");

	int polls = 0;
	while (g_remaining) {
		int prc = facade_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("poll error: %s", facade_bind_error_string(prc));
			break;
		}
		if (!g_surface_id) {
			g_surface_id = facade_bind_surface_id(bind);
			if (g_surface_id) {
				log_info("visage: surface %u ready", g_surface_id);
				status("Ready");
				refresh_sessions();
			}
		}
		/* Keep the list live while other apps come and go. */
		if (g_surface_id && ++polls >= 20) {
			polls = 0;
			refresh_sessions();
		}
	}

	facade_bind_disconnect(bind);
	log_info("visage exiting");
	log_close();
	return 0;
}
