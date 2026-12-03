/* countdown.c */
/* countdown — simple countdown timer with multi-window support */

#define _DEFAULT_SOURCE
#define FACADE_LOG_FILE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <poll.h>

#include "../../facade/src/bind/bind.h"
#include "../../facade/src/log.h"

static facade_bind_t *bind = NULL;
#define MAX_SURFACES 4
static uint16_t g_surfaces[MAX_SURFACES];
static int g_surface_count = 0;

static volatile int g_remaining = 1;
static int g_count = 100;
static int g_timer_active = 0;
static char g_status[64] = "Ready";
static int g_two_window = 0;
static int g_reloading = 0;
static const char *g_facade_home = NULL;

static void sighandler(int sig) { (void)sig; g_remaining = 0; }

static char *read_file(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0) { fclose(f); return NULL; }
	char *buf = malloc(len + 1);
	if (!buf) { fclose(f); return NULL; }
	size_t n = fread(buf, 1, len, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

/* --- Blueprint path helper --- */

static void bp_path_for_app(char *out, size_t outcap,
                            const char *facade_home, const char *bp_file) {
	snprintf(out, outcap, "%s/apps/countdown/%s",
	         facade_home, bp_file);
}

static int has_surface(uint16_t sid) {
	for (int i = 0; i < g_surface_count; i++)
		if (g_surfaces[i] == sid) return 1;
	return 0;
}

static void add_surface(uint16_t sid) {
	if (g_surface_count >= MAX_SURFACES || has_surface(sid)) return;
	g_surfaces[g_surface_count++] = sid;
}

static void remove_surface(uint16_t sid) {
	for (int i = 0; i < g_surface_count; i++) {
		if (g_surfaces[i] == sid) {
			g_surfaces[i] = g_surfaces[--g_surface_count];
			return;
		}
	}
}

static void push_display(void) {
	if (!g_surface_count || !bind) return;
	char buf[32];
	snprintf(buf, sizeof(buf), "%d", g_count);
	for (int i = 0; i < g_surface_count; i++) {
		facade_bind_send_var_string_to(bind, g_surfaces[i], "count", buf);
		facade_bind_send_var_string_to(bind, g_surfaces[i], "status", g_status);
	}
}

static void reload_blueprint(void) {
	if (!bind || !g_facade_home) return;

	const char *bp_file = g_two_window ? "countdown2.face" : "countdown.face";
	char bp_path[512];
	snprintf(bp_path, sizeof(bp_path), "%s/apps/countdown/%s", g_facade_home, bp_file);

	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("countdown: failed to load %s", bp_path);
		return;
	}

	/* Close all old surfaces */
	g_reloading = 1;
	for (int i = 0; i < g_surface_count; i++) {
		facade_bind_close_surface(bind, g_surfaces[i]);
		log_info("countdown: closed old surface %u", g_surfaces[i]);
	}
	g_surface_count = 0;

	int rc = facade_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("countdown: register failed: %s", facade_bind_error_string(rc));
		return;
	}

	log_info("countdown: switching to %s", bp_file);
}

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
	(void)type; (void)val; (void)val_len; (void)ud;
	(void)b;

	if (!has_surface(surface_id)) {
		log_warn("countdown: ignoring signal '%s' from unknown surface %u",
		         name, surface_id);
		return;
	}

	if (strcmp(name, "start") == 0) {
		if (!g_timer_active && g_count > 0) {
			g_timer_active = 1;
			snprintf(g_status, sizeof(g_status), "Counting...");
			log_info("countdown: started");
		}
	} else if (strcmp(name, "stop") == 0) {
		g_timer_active = 0;
		snprintf(g_status, sizeof(g_status), "Paused");
		log_info("countdown: paused at %d", g_count);
	} else if (strcmp(name, "reset") == 0) {
		g_timer_active = 0;
		g_count = 100;
		snprintf(g_status, sizeof(g_status), "Ready");
		log_info("countdown: reset to %d", g_count);
	} else if (strcmp(name, "toggle") == 0) {
		g_two_window = !g_two_window;
		log_info("countdown: switching to %s blueprint",
		         g_two_window ? "two-window" : "one-window");
		reload_blueprint();
	}
	push_display();
}

static void on_face_crashed(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_info("countdown: FACE_CRASHED reloading=%d surface_count=%d", g_reloading, g_surface_count);
	if (g_reloading) {
		log_info("countdown: face disconnected during reload, ignoring");
		return;
	}
	log_error("countdown: face crashed");
	g_remaining = 0;
}

static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)text; (void)ud;
	log_info("countdown: SURFACE_CLOSED sid=%u reason=%s remaining=%u surface_count=%d reloading=%d",
	         surface_id, reason_name(reason), remaining, g_surface_count, g_reloading);
	if (!has_surface(surface_id)) {
		log_info("countdown: SURFACE_CLOSED for unknown surface %u, ignoring", surface_id);
		return;
	}
	remove_surface(surface_id);
	if (g_reloading) {
		log_info("countdown: surface %u closed during reload (%u remaining)", surface_id, g_surface_count);
		return;
	}
	if (g_surface_count == 0) {
		log_info("countdown: all surfaces closed, exiting");
		g_remaining = 0;
	}
}

static void on_disconnected(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_info("countdown: DISCONNECTED");
	g_remaining = 0;
}

int main(int argc, char **argv) {
	const char *uri = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (!uri)
			uri = argv[i];
	}

	const char *mh = getenv("FACADE_HOME");
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char mbuf[512];
		snprintf(mbuf, sizeof(mbuf), "%s/.facade", h ? h : "/tmp");
		mh = mbuf;
	}
	g_facade_home = mh;

	if (!uri) {
		static char buf[512];
		snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
		uri = buf;
	}

	char log_path[256];
	snprintf(log_path, sizeof(log_path), "%s/log/countdown.log", mh);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("countdown starting: uri=%s", uri);

	bind = facade_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	facade_bind_on_signal(bind, "start", on_signal, NULL);
	facade_bind_on_signal(bind, "stop", on_signal, NULL);
	facade_bind_on_signal(bind, "reset", on_signal, NULL);
	facade_bind_on_signal(bind, "toggle", on_signal, NULL);
	facade_bind_on_face_crashed(bind, on_face_crashed, NULL);
	facade_bind_on_disconnected(bind, on_disconnected, NULL);
	facade_bind_on_surface_closed(bind, on_surface_closed, NULL);

	int rc = facade_bind_hello(bind, "countdown", 0);
	if (rc != 0) {
		log_error("HELLO failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	char bp_path[512];
	const char *bp_file = g_two_window ? "countdown2.face" : "countdown.face";
	bp_path_for_app(bp_path, sizeof(bp_path), mh, bp_file);

	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("failed to load blueprint from %s", bp_path);
		facade_bind_disconnect(bind);
		return 1;
	}
	log_info("countdown: loaded blueprint (%zu bytes)", strlen(bp_text));

	rc = facade_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	log_info("countdown: waiting for tree...");

	int tick_ms = 0;
	while (g_remaining) {
		int prc = facade_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("countdown: poll error %d: %s", prc, facade_bind_error_string(prc));
			break;
		}
		if (prc > 0)
			log_info("countdown: poll rc=%d surface_count=%d", prc, g_surface_count);

		if (g_surface_count == 0) {
			uint16_t sid = facade_bind_surface_id(bind);
			if (sid) {
				add_surface(sid);
				g_reloading = 0;
				log_info("countdown: surface %u ready", sid);
				push_display();
			}
		}

		if (g_timer_active && g_count > 0) {
			tick_ms += 100;
			if (tick_ms >= 1000) {
				tick_ms = 0;
				g_count--;
				if (g_count == 0) {
					g_timer_active = 0;
					snprintf(g_status, sizeof(g_status), "Done!");
					log_info("countdown: finished");
				}
				push_display();
			}
		} else {
			tick_ms = 0;
		}
	}

	facade_bind_disconnect(bind);
	log_info("countdown exiting");
	log_close();
	return 0;
}
