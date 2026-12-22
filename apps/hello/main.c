/* main.c */
/* hello — minimal Facade app: show a label, greet on button click */

#define _DEFAULT_SOURCE
#define FACADE_LOG_FILE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

#include <facade/bind.h>
#include <facade/log.h>

static facade_bind_t *bind = NULL;
static volatile int g_running = 1;
static int g_clicks = 0;
static char g_message[64] = "Hello, Facade!";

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

static void push_message(void) {
	uint16_t sid = facade_bind_surface_id(bind);
	if (!sid) return;
	facade_bind_send_var_string_to(bind, sid, "message", g_message);
}

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
	(void)type; (void)val; (void)val_len; (void)ud; (void)b;

	if (strcmp(name, "greet") == 0) {
		g_clicks++;
		snprintf(g_message, sizeof(g_message), "Hello, Facade! (%d)", g_clicks);
		log_info("hello: greet click=%d surface=%u", g_clicks, surface_id);
		push_message();
	} else if (strcmp(name, "quit") == 0) {
		log_info("hello: quit requested");
		g_running = 0;
	}
}

static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)text; (void)ud;
	log_info("hello: SURFACE_CLOSED sid=%u reason=%s remaining=%u",
	         surface_id, reason_name(reason), remaining);
	if (remaining == 0)
		g_running = 0;
}

static void on_disconnected(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_info("hello: DISCONNECTED");
	g_running = 0;
}

/* Fresh seat has no history — re-push even if the message is unchanged. */
static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)b; (void)reason; (void)ud;
	log_info("hello: surface %u ready", surface_id);
	push_message();
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	const char *bp_path = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--blueprint") == 0 && i + 1 < argc)
			bp_path = argv[++i];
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

	if (!uri) {
		/* squiz exports this for the logic process it spawns */
		uri = getenv("FACADE_BROKER_URI");
	}
	if (!uri) {
		static char buf[512];
		snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
		uri = buf;
	}

	char log_path[256];
	snprintf(log_path, sizeof(log_path), "%s/log/hello.log", mh);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);
	log_info("hello starting: uri=%s", uri);

	bind = facade_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	facade_bind_on_signal(bind, "greet", on_signal, NULL);
	facade_bind_on_signal(bind, "quit", on_signal, NULL);
	facade_bind_on_surface_ready(bind, on_surface_ready, NULL);
	facade_bind_on_surface_closed(bind, on_surface_closed, NULL);
	facade_bind_on_disconnected(bind, on_disconnected, NULL);

	int rc = facade_bind_hello(bind, "hello", 0);
	if (rc != 0) {
		log_error("HELLO failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	char default_bp[512];
	if (!bp_path) {
		snprintf(default_bp, sizeof(default_bp), "%s/apps/hello/hello.face", mh);
		bp_path = default_bp;
	}

	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("failed to load blueprint from %s", bp_path);
		facade_bind_disconnect(bind);
		return 1;
	}

	rc = facade_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	log_info("hello: waiting for tree...");
	while (g_running) {
		int prc = facade_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("hello: poll error %d: %s", prc,
			          facade_bind_error_string(prc));
			break;
		}
	}

	facade_bind_disconnect(bind);
	log_info("hello exiting");
	log_close();
	return 0;
}
