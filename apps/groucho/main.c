/* main.c */
/* groucho — masque admin app */

#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <poll.h>

#include "../../masque/src/bind/bind.h"
#include "../../masque/src/com/wire.h"
#include "../../masque/src/log.h"

static masque_bind_t *bind = NULL;
static uint16_t g_surface_id = 0;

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

/* Collect state from STATE_BLUEPRINTS response */
static void handle_state_blueprints(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);

	char options[2048];
	int pos = 0;

	uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		if (off + 2 > len) break;
		uint16_t ll = (uint16_t)payload[off] | ((uint16_t)payload[off+1] << 8);
		off += 2;
		if (off + ll > len) break;
		char logic[128];
		int n = ll < sizeof(logic) ? ll : sizeof(logic) - 1;
		memcpy(logic, payload + off, n); logic[n] = '\0';
		off += ll;

		if (off + 2 > len) break;
		uint16_t nl = (uint16_t)payload[off] | ((uint16_t)payload[off+1] << 8);
		off += 2;
		if (off + nl > len) break;
		char name[128];
		n = nl < sizeof(name) ? nl : sizeof(name) - 1;
		memcpy(name, payload + off, n); name[n] = '\0';
		off += nl;

		if (off + 2 > len) break;
		uint16_t pl = (uint16_t)payload[off] | ((uint16_t)payload[off+1] << 8);
		off += 2 + pl;

		int written = snprintf(options + pos, sizeof(options) - pos,
		                       "%s/%s,", logic, name);
		if (written > 0 && pos + written < (int)sizeof(options))
			pos += written;
	}

	if (pos > 0 && options[pos - 1] == ',')
		options[pos - 1] = '\0';

	if (g_surface_id && bind)
		masque_bind_send_var_string(bind, "bp_select", options);
}

static void handle_state_facades(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);

	char options[2048];
	int pos = 0;

	uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		if (off + 2 > len) break;
		uint16_t il = (uint16_t)payload[off] | ((uint16_t)payload[off+1] << 8);
		off += 2;
		if (off + il > len) break;
		char id[128];
		int n = il < sizeof(id) ? il : sizeof(id) - 1;
		memcpy(id, payload + off, n); id[n] = '\0';
		off += il;

		if (off + 2 > len) break;
		uint16_t pl = (uint16_t)payload[off] | ((uint16_t)payload[off+1] << 8);
		off += 2 + pl;

		if (off + 2 > len) break;
		uint16_t nl = (uint16_t)payload[off] | ((uint16_t)payload[off+1] << 8);
		off += 2 + nl;

		if (off + 1 > len) break;
		off += 1;

		int written = snprintf(options + pos, sizeof(options) - pos, "%s,", id);
		if (written > 0 && pos + written < (int)sizeof(options))
			pos += written;
	}

	if (pos > 0 && options[pos - 1] == ',')
		options[pos - 1] = '\0';

	if (g_surface_id && bind)
		masque_bind_send_var_string(bind, "fac_select", options);
}

static void on_state(masque_bind_t *b, uint8_t msg_type,
                     const uint8_t *payload, uint16_t len, void *ud) {
	(void)b; (void)ud;
	switch (msg_type) {
	case MSG_STATE_BLUEPRINTS: handle_state_blueprints(payload, len); break;
	case MSG_STATE_FACADES:    handle_state_facades(payload, len);    break;
	default: break;
	}
}

static void on_ack(masque_bind_t *b, int ok, const char *msg, void *ud) {
	(void)ud;
	const char *status = ok ? "OK" : "FAIL";
	char buf[256];
	snprintf(buf, sizeof(buf), "%s: %s", status, msg);
	if (g_surface_id)
		masque_bind_send_var_string(b, "status", buf);
	log_info("groucho: ACK %s: %s", status, msg);
}

static void refresh_blueprints(void) {
	if (bind) masque_bind_cmd_query_blueprints(bind);
}

static void refresh_facades(void) {
	if (bind) masque_bind_cmd_query_facades(bind);
}

static void on_signal(masque_bind_t *b, const char *name,
                       uint8_t type, const void *val,
                       uint16_t val_len, void *ud) {
	(void)type; (void)val; (void)val_len; (void)ud;

	if (strcmp(name, "bp_refresh") == 0) {
		refresh_blueprints();
	} else if (strcmp(name, "bp_add") == 0) {
		/* Need to read entry values — send signal to self with current values */
		log_info("groucho: bp_add clicked (need entry values)");
		masque_bind_send_var_string(b, "status", "Select logic, name, path first");
	} else if (strcmp(name, "bp_remove") == 0) {
		log_info("groucho: bp_remove clicked");
		masque_bind_send_var_string(b, "status", "Select blueprint to remove first");
	} else if (strcmp(name, "fac_refresh") == 0) {
		refresh_facades();
	} else if (strcmp(name, "fac_add") == 0) {
		log_info("groucho: fac_add clicked");
		masque_bind_send_var_string(b, "status", "Select id, path, name first");
	} else if (strcmp(name, "fac_remove") == 0) {
		log_info("groucho: fac_remove clicked");
		masque_bind_send_var_string(b, "status", "Select facade to remove first");
	} else if (strcmp(name, "fac_default") == 0) {
		log_info("groucho: fac_default clicked");
		masque_bind_send_var_string(b, "status", "Select facade to set as default first");
	} else {
		log_info("groucho: unknown signal '%s'", name);
	}
}

static void on_face_crashed(masque_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("groucho: FACE crashed");
}

static void on_disconnected(masque_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("groucho: disconnected from masqued");
}

static volatile int g_running = 1;
static void sighandler(int sig) { (void)sig; g_running = 0; }

int main(int argc, char **argv) {
	const char *uri = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--masqued-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (!uri)
			uri = argv[i];
	}

	if (!uri) {
		fprintf(stderr, "usage: groucho --masqued-socket <uri>\n");
		return 1;
	}

	char log_path[256];
	const char *home = getenv("HOME");
	snprintf(log_path, sizeof(log_path), "%s/dev/tmp/groucho.log", home);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("groucho starting: uri=%s", uri);

	bind = masque_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	masque_bind_on_ack(bind, on_ack, NULL);
	masque_bind_on_state(bind, on_state, NULL);
	masque_bind_on_signal(bind, "bp_refresh", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_add", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_remove", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_refresh", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_add", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_remove", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_default", on_signal, NULL);
	masque_bind_on_face_crashed(bind, on_face_crashed, NULL);
	masque_bind_on_disconnected(bind, on_disconnected, NULL);

	int rc = masque_bind_hello(bind, "groucho", 1);
	if (rc != 0) {
		log_error("HELLO failed: %s", masque_bind_error_string(rc));
		masque_bind_disconnect(bind);
		return 1;
	}

	/* Load blueprint from file next to executable */
	char bp_path[512];
	char exe_dir[512] = {0};
	ssize_t len = readlink("/proc/self/exe", exe_dir, sizeof(exe_dir) - 1);
	if (len > 0) exe_dir[len] = '\0';
	char *slash = strrchr(exe_dir, '/');
	if (slash) *slash = '\0';
	snprintf(bp_path, sizeof(bp_path), "%s/groucho-admin-v0.1.blueprint", exe_dir);

	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("failed to load blueprint from %s", bp_path);
		masque_bind_disconnect(bind);
		return 1;
	}
	log_info("groucho: loaded blueprint from %s (%zu bytes)", bp_path, strlen(bp_text));

	rc = masque_bind_register(bind, bp_text, "../../facades/veneer/veneer");
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", masque_bind_error_string(rc));
		masque_bind_disconnect(bind);
		return 1;
	}

	log_info("groucho: waiting for tree...");

	while (g_running) {
		int prc = masque_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("poll error: %s", masque_bind_error_string(prc));
			break;
		}

		if (g_surface_id == 0) {
			g_surface_id = masque_bind_surface_id(bind);
			if (g_surface_id) {
				log_info("groucho: surface %u ready, querying state", g_surface_id);
				refresh_blueprints();
				refresh_facades();
			}
		}
	}

	masque_bind_disconnect(bind);
	log_info("groucho exiting");
	log_close();
	return 0;
}
