/* countdown.c */
/* countdown — simple countdown timer with multi-window support
 * Policy only: exit when last window closes, ignore crash mid-swap,
 * push vars. Surface list / reload gate / ready notify live in bind. */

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

static volatile int g_remaining = 1;
static int g_count = 100;
static int g_timer_active = 0;
static char g_status[64] = "Ready";
static char g_log[160] = "No events yet";
static int g_two_window = 0;
/* Set from toggle until on_surface_ready — app policy, not bind's gate. */
static int g_switching = 0;
static const char *g_facade_home = NULL;

static void push_display(void);

static void sighandler(int sig) { (void)sig; g_remaining = 0; }

/* Latest event for the two-window log pane (countdown2.face binds "log"). */
static void note(const char *msg) {
	snprintf(g_log, sizeof(g_log), "%s", msg);
}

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

static void bp_path_for_app(char *out, size_t outcap,
                            const char *facade_home, const char *bp_file) {
	snprintf(out, outcap, "%s/apps/countdown/%s",
	         facade_home, bp_file);
}

/* Trust bind's live list only — no app-side mirror or dead list. */
static int has_surface(uint16_t sid) {
	if (!sid || !bind) return 0;
	uint32_t n = facade_bind_surface_count(bind);
	for (uint32_t i = 0; i < n; i++)
		if (facade_bind_surface_at(bind, (int)i) == sid)
			return 1;
	return 0;
}

static void push_display(void) {
	if (!bind) return;
	char buf[32];
	snprintf(buf, sizeof(buf), "%d", g_count);
	uint32_t n = facade_bind_surface_count(bind);
	for (uint32_t i = 0; i < n; i++) {
		uint16_t sid = facade_bind_surface_at(bind, (int)i);
		if (!sid) continue;
		facade_bind_send_var_string_to(bind, sid, "count", buf);
		facade_bind_send_var_string_to(bind, sid, "status", g_status);
		facade_bind_send_var_string_to(bind, sid, "log", g_log);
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
		g_switching = 0;
		return;
	}

	/* Bind owns reloading: suppresses closed/crashed mid-swap and fires
	 * on_surface_ready when the new surface is live. */
	int rc = facade_bind_reload(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		g_switching = 0;
		log_error("countdown: reload failed: %s", facade_bind_error_string(rc));
		if (facade_bind_surface_count(bind) == 0)
			g_remaining = 0;
		return;
	}
	log_info("countdown: reloading %s", bp_file);
}

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
	(void)type; (void)val; (void)val_len; (void)ud;
	(void)b;

	if (!has_surface(surface_id)) {
		log_warn("countdown: ignoring signal '%s' from unknown surface %u (live=%u)",
		         name, surface_id, facade_bind_surface_count(bind));
		return;
	}
	log_info("countdown: signal '%s' from surface %u (live=%u)",
	         name, surface_id, facade_bind_surface_count(bind));

	if (strcmp(name, "start") == 0) {
		if (!g_timer_active && g_count > 0) {
			g_timer_active = 1;
			snprintf(g_status, sizeof(g_status), "Counting...");
			note("Started");
			log_info("countdown: started");
		}
	} else if (strcmp(name, "stop") == 0) {
		g_timer_active = 0;
		snprintf(g_status, sizeof(g_status), "Paused");
		note("Paused");
		log_info("countdown: paused at %d", g_count);
	} else if (strcmp(name, "reset") == 0) {
		g_timer_active = 0;
		g_count = 100;
		snprintf(g_status, sizeof(g_status), "Ready");
		note("Reset to 100");
		log_info("countdown: reset to %d", g_count);
	} else if (strcmp(name, "toggle") == 0) {
		log_info("countdown: toggle g_switching=%d two_window=%d",
		         g_switching, g_two_window);
		if (g_switching) {
			log_info("countdown: toggle ignored (switch in progress)");
			return;
		}
		g_two_window = !g_two_window;
		g_switching = 1;
		log_info("countdown: switching to %s blueprint",
		         g_two_window ? "two-window" : "one-window");
		reload_blueprint();
	}
	push_display();
}

static void on_face_crashed(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_info("countdown: FACE_CRASHED switching=%d surface_count=%u",
	         g_switching, facade_bind_surface_count(bind));
	if (g_switching) {
		log_info("countdown: face disconnected during switch, ignoring");
		return;
	}
	log_error("countdown: face crashed");
	g_remaining = 0;
}

/* Bind only notifies for live sids and never mid-reload. remaining is
 * the broker's sibling count after this close. */
static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)text; (void)ud;
	log_info("countdown: SURFACE_CLOSED sid=%u reason=%s remaining=%u live=%u",
	         surface_id, reason_name(reason), remaining,
	         facade_bind_surface_count(bind));
	if (remaining == 0) {
		log_info("countdown: all surfaces closed, exiting");
		g_remaining = 0;
	}
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)ud;
	log_info("countdown: surface %u ready reason=%s live=%u",
	         surface_id, reason_name(reason), facade_bind_surface_count(b));
	if (g_switching) {
		g_switching = 0;
		note(g_two_window ? "Switched to two-window" : "Switched to one-window");
		log_info("countdown: switch complete");
	}
	push_display();
}

static void on_disconnected(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_info("countdown: DISCONNECTED");
	g_remaining = 0;
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	/* squiz passes --blueprint; facaded/squiz also set FACADE_BROKER_URI. */
	const char *bp_cli = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--blueprint") == 0 && i + 1 < argc)
			bp_cli = argv[++i];
		else if (!uri && argv[i][0] != '-')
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

	if (!uri)
		uri = getenv("FACADE_BROKER_URI");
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
	facade_bind_on_surface_ready(bind, on_surface_ready, NULL);

	int rc = facade_bind_hello(bind, "countdown", 0);
	if (rc != 0) {
		log_error("HELLO failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	char bp_path[512];
	if (bp_cli) {
		snprintf(bp_path, sizeof(bp_path), "%s", bp_cli);
	} else {
		const char *bp_file = g_two_window ? "countdown2.face" : "countdown.face";
		bp_path_for_app(bp_path, sizeof(bp_path), mh, bp_file);
	}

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
			log_info("countdown: poll rc=%d surface_count=%u",
			         prc, facade_bind_surface_count(bind));

		if (g_timer_active && g_count > 0) {
			tick_ms += 100;
			if (tick_ms >= 1000) {
				tick_ms = 0;
				g_count--;
				if (g_count == 0) {
					g_timer_active = 0;
					snprintf(g_status, sizeof(g_status), "Done!");
					note("Done!");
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
