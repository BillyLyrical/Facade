/* config.c */
/* INI-style config parser for $FACADE_HOME/config or ~/.facade/config */

#define _POSIX_C_SOURCE 200809L
#include "config.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static char *trim(char *s) {
	while (*s && isspace((unsigned char)*s)) s++;
	char *end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1])) end--;
	*end = '\0';
	return s;
}

const char *facade_home(void) {
	const char *home = getenv("FACADE_HOME");
	if (home && *home) return home;
	const char *h = getenv("HOME");
	if (!h) h = "/tmp";
	static char buf[512];
	snprintf(buf, sizeof(buf), "%s/.facade", h);
	return buf;
}

facade_config_t *config_load(const char *path) {
	facade_config_t *cfg = calloc(1, sizeof(*cfg));
	if (!cfg) return NULL;

	/* defaults from FACADE_HOME */
	const char *home = facade_home();

	char buf[512];
	snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", home);
	cfg->listen_uri = strdup(buf);

	snprintf(buf, sizeof(buf), "unix://%s/sock/face.sock", home);
	cfg->face_uri = strdup(buf);

	snprintf(buf, sizeof(buf), "%s/db/broker.db", home);
	cfg->db_path = strdup(buf);

	snprintf(buf, sizeof(buf), "%s/apps", home);
	cfg->blueprint_dir = strdup(buf);

	cfg->admin_list = strdup("");
	cfg->face_default = strdup("");
	cfg->font_path = strdup("");
	cfg->font_size = 14;
	cfg->face_style = strdup("");
	cfg->close_grace_ms = 5000;
	cfg->prompt_grace_ms = 30000;
	cfg->face_kill_ms = 20000;
	cfg->peers = strdup("");
	cfg->share = strdup("");

	/* If no explicit path, derive from FACADE_HOME */
	char default_path[512];
	if (!path || !*path) {
		snprintf(default_path, sizeof(default_path), "%s/config", home);
		path = default_path;
	}

	FILE *f = fopen(path, "r");
	if (!f) {
		log_info("config: %s not found, using defaults", path);
		return cfg;
	}

	char line[1024];
	char section[64] = "";

	while (fgets(line, sizeof(line), f)) {
		char *s = trim(line);
		if (*s == '\0' || *s == '#') continue;

		if (*s == '[') {
			char *end = strchr(s, ']');
			if (end) {
				*end = '\0';
				strncpy(section, s + 1, sizeof(section) - 1);
			}
			continue;
		}

		char *eq = strchr(s, '=');
		if (!eq) continue;

		*eq = '\0';
		char *key = trim(s);
		char *val = trim(eq + 1);

		if (strcmp(section, "broker") == 0) {
			if (strcmp(key, "listen") == 0) { free(cfg->listen_uri); cfg->listen_uri = strdup(val); }
			else if (strcmp(key, "face_listen") == 0) { free(cfg->face_uri); cfg->face_uri = strdup(val); }
			else if (strcmp(key, "db_path") == 0) { free(cfg->db_path); cfg->db_path = strdup(val); }
			else if (strcmp(key, "blueprint_dir") == 0) { free(cfg->blueprint_dir); cfg->blueprint_dir = strdup(val); }
			else if (strcmp(key, "close_grace_ms") == 0) cfg->close_grace_ms = atoi(val);
			else if (strcmp(key, "prompt_grace_ms") == 0) cfg->prompt_grace_ms = atoi(val);
			else if (strcmp(key, "face_kill_ms") == 0) cfg->face_kill_ms = atoi(val);
		} else if (strcmp(section, "auth") == 0) {
			if (strcmp(key, "login") == 0) { free(cfg->login); cfg->login = strdup(val); }
			else if (strcmp(key, "password") == 0) { free(cfg->password); cfg->password = strdup(val); }
		} else if (strcmp(section, "prefs") == 0) {
			if (strcmp(key, "admin") == 0) { free(cfg->admin_list); cfg->admin_list = strdup(val); }
		} else if (strcmp(section, "face") == 0) {
			if (strcmp(key, "default") == 0) { free(cfg->face_default); cfg->face_default = strdup(val); }
			else if (strcmp(key, "font") == 0) { free(cfg->font_path); cfg->font_path = strdup(val); }
			else if (strcmp(key, "font_size") == 0) { cfg->font_size = atoi(val); }
			/* accumulate all [face] pairs as facade-kv stylesheet */
			{
				int need = strlen(cfg->face_style) + strlen(key) + strlen(val) + 5;
				cfg->face_style = realloc(cfg->face_style, need);
				strcat(cfg->face_style, key);
				strcat(cfg->face_style, " = ");
				strcat(cfg->face_style, val);
				strcat(cfg->face_style, "\n");
			}
		} else if (strcmp(section, "transport") == 0) {
			if (strcmp(key, "quic_listen") == 0) { free(cfg->quic_listen); cfg->quic_listen = strdup(val); }
			else if (strcmp(key, "quic_cert") == 0) { free(cfg->quic_cert); cfg->quic_cert = strdup(val); }
			else if (strcmp(key, "quic_key") == 0) { free(cfg->quic_key); cfg->quic_key = strdup(val); }
			else if (strcmp(key, "quic_psk") == 0) { free(cfg->quic_psk); cfg->quic_psk = strdup(val); }
		} else if (strcmp(section, "peers") == 0) {
			/* peer = quic://… (repeatable, comma-joined); share = name|* */
			if (strcmp(key, "peer") == 0) {
				if (!cfg->peers || !cfg->peers[0]) {
					free(cfg->peers);
					cfg->peers = strdup(val);
				} else {
					size_t n = strlen(cfg->peers) + strlen(val) + 2;
					char *joined = realloc(cfg->peers, n);
					if (joined) {
						strcat(joined, ",");
						strcat(joined, val);
						cfg->peers = joined;
					}
				}
			} else if (strcmp(key, "share") == 0) {
				free(cfg->share);
				cfg->share = strdup(val);
			}
		}
	}

	fclose(f);
	log_info("config: loaded from %s", path);
	return cfg;
}

void config_free(facade_config_t *cfg) {
	if (!cfg) return;
	free(cfg->listen_uri);
	free(cfg->face_uri);
	free(cfg->db_path);
	free(cfg->blueprint_dir);
	free(cfg->login);
	free(cfg->password);
	free(cfg->admin_list);
	free(cfg->face_default);
	free(cfg->font_path);
	free(cfg->face_style);
	free(cfg->quic_listen);
	free(cfg->quic_cert);
	free(cfg->quic_key);
	free(cfg->quic_psk);
	free(cfg->peers);
	free(cfg->share);
	free(cfg);
}

const char *config_get(facade_config_t *cfg, const char *section, const char *key) {
	if (!cfg || !section || !key) return NULL;

	if (strcmp(section, "broker") == 0) {
		if (strcmp(key, "listen") == 0) return cfg->listen_uri;
		if (strcmp(key, "face_listen") == 0) return cfg->face_uri;
		if (strcmp(key, "db_path") == 0) return cfg->db_path;
		if (strcmp(key, "blueprint_dir") == 0) return cfg->blueprint_dir;
	} else if (strcmp(section, "auth") == 0) {
		if (strcmp(key, "login") == 0) return cfg->login;
		if (strcmp(key, "password") == 0) return cfg->password;
	} else if (strcmp(section, "prefs") == 0) {
		if (strcmp(key, "admin") == 0) return cfg->admin_list;
	} else if (strcmp(section, "face") == 0) {
		if (strcmp(key, "default") == 0) return cfg->face_default;
		if (strcmp(key, "font") == 0) return cfg->font_path;
	} else if (strcmp(section, "transport") == 0) {
		if (strcmp(key, "quic_listen") == 0) return cfg->quic_listen;
		if (strcmp(key, "quic_cert") == 0) return cfg->quic_cert;
		if (strcmp(key, "quic_key") == 0) return cfg->quic_key;
		if (strcmp(key, "quic_psk") == 0) return cfg->quic_psk;
	} else if (strcmp(section, "peers") == 0) {
		if (strcmp(key, "peer") == 0) return cfg->peers;
		if (strcmp(key, "share") == 0) return cfg->share;
	}

	return NULL;
}

int config_admin_allowed(facade_config_t *cfg, const char *logic_name) {
	if (!cfg || !cfg->admin_list || !*cfg->admin_list || !logic_name) return 0;

	char *list = strdup(cfg->admin_list);
	char *tok = strtok(list, ",");
	while (tok) {
		while (*tok && isspace((unsigned char)*tok)) tok++;
		char *end = tok + strlen(tok);
		while (end > tok && isspace((unsigned char)end[-1])) end--;
		*end = '\0';
		if (strcmp(tok, logic_name) == 0) {
			free(list);
			return 1;
		}
		tok = strtok(NULL, ",");
	}
	free(list);
	return 0;
}
