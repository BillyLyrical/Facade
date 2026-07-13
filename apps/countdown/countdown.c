/* countdown.c */
/* countdown — simple countdown timer, v0.2 */

#define _DEFAULT_SOURCE
#define MASQUE_LOG_FILE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <poll.h>

#include "../../masque/src/bind/bind.h"
#include "../../masque/src/log.h"

static masque_bind_t *bind = NULL;
static uint16_t g_surface_id = 0;

static volatile int g_running = 1;
static int g_count = 10;
static int g_timer_active = 0;
static char g_status[64] = "Ready";

static void sighandler(int sig) { (void)sig; g_running = 0; }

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

static void push_display(void) {
	if (!g_surface_id || !bind) return;
	char buf[32];
	snprintf(buf, sizeof(buf), "%d", g_count);
	masque_bind_send_var_string(bind, "count", buf);
	masque_bind_send_var_string(bind, "status", g_status);
}

static void on_signal(masque_bind_t *b, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
	(void)type; (void)val; (void)val_len; (void)ud;
	(void)b;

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
		g_count = 10;
		snprintf(g_status, sizeof(g_status), "Ready");
		log_info("countdown: reset to %d", g_count);
	}
	push_display();
}

static void on_face_crashed(masque_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_error("countdown: face crashed");
	g_running = 0;
}

static void on_disconnected(masque_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_error("countdown: disconnected");
	g_running = 0;
}

/* --- Blueprint path helper --- */

static uint32_t fnv1a(const char *data, size_t len) {
	uint32_t h = 0x811c9dc5;
	for (size_t i = 0; i < len; i++) {
		h ^= (uint8_t)data[i];
		h = (h * 0x01000193) & 0xffffffff;
	}
	return h;
}

static void bp_path_for_app(char *out, size_t outcap,
                            const char *masque_home, const char *bp_file) {
	char exe_path[1024] = {0};
	ssize_t n = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
	if (n > 0) exe_path[n] = '\0';

	const char *name = "countdown";
	const char *slash = strrchr(exe_path, '/');
	if (slash) name = slash + 1;

	uint32_t hash = fnv1a(exe_path, strlen(exe_path));

	snprintf(out, outcap, "%s/apps/%s=%05x/blueprints/%s",
	         masque_home, name, hash, bp_file);
}

int main(int argc, char **argv) {
	const char *uri = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--masqued-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (!uri)
			uri = argv[i];
	}

	const char *mh = getenv("MASQUE_HOME");
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char mbuf[512];
		snprintf(mbuf, sizeof(mbuf), "%s/.masque", h ? h : "/tmp");
		mh = mbuf;
	}
	if (!uri) {
		static char buf[512];
		snprintf(buf, sizeof(buf), "unix://%s/sock/masqued.sock", mh);
		uri = buf;
	}

	char log_path[256];
	snprintf(log_path, sizeof(log_path), "%s/log/countdown.log", mh);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("countdown starting: uri=%s", uri);

	bind = masque_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	masque_bind_on_signal(bind, "start", on_signal, NULL);
	masque_bind_on_signal(bind, "stop", on_signal, NULL);
	masque_bind_on_signal(bind, "reset", on_signal, NULL);
	masque_bind_on_face_crashed(bind, on_face_crashed, NULL);
	masque_bind_on_disconnected(bind, on_disconnected, NULL);

	int rc = masque_bind_hello(bind, "countdown", 0);
	if (rc != 0) {
		log_error("HELLO failed: %s", masque_bind_error_string(rc));
		masque_bind_disconnect(bind);
		return 1;
	}

	char bp_path[512];
	bp_path_for_app(bp_path, sizeof(bp_path), mh, "countdown.blueprint");

	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("failed to load blueprint from %s", bp_path);
		masque_bind_disconnect(bind);
		return 1;
	}
	log_info("countdown: loaded blueprint (%zu bytes)", strlen(bp_text));

	rc = masque_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", masque_bind_error_string(rc));
		masque_bind_disconnect(bind);
		return 1;
	}

	log_info("countdown: waiting for tree...");

	int tick_ms = 0;
	while (g_running) {
		int prc = masque_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("poll error: %s", masque_bind_error_string(prc));
			break;
		}

		if (g_surface_id == 0) {
			g_surface_id = masque_bind_surface_id(bind);
			if (g_surface_id) {
				log_info("countdown: surface %u ready", g_surface_id);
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

	masque_bind_disconnect(bind);
	log_info("countdown exiting");
	log_close();
	return 0;
}
