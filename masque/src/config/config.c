/* config.c */
/* INI-style config parser for $MASQUE_HOME/config or ~/.masque/config */

#define _POSIX_C_SOURCE 200809L
#include "config.h"
#include "../log.h"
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

const char *masque_home(void) {
	const char *home = getenv("MASQUE_HOME");
	if (home && *home) return home;
	const char *h = getenv("HOME");
	if (!h) h = "/tmp";
	static char buf[512];
	snprintf(buf, sizeof(buf), "%s/.masque", h);
	return buf;
}

masque_config_t *config_load(const char *path) {
	masque_config_t *cfg = calloc(1, sizeof(*cfg));
	if (!cfg) return NULL;

	/* defaults from MASQUE_HOME */
	const char *home = masque_home();

	char buf[512];
	snprintf(buf, sizeof(buf), "unix://%s/sock/masqued.sock", home);
	cfg->listen_uri = strdup(buf);

	snprintf(buf, sizeof(buf), "unix://%s/sock/face.sock", home);
	cfg->face_uri = strdup(buf);

	snprintf(buf, sizeof(buf), "%s/db/broker.db", home);
	cfg->db_path = strdup(buf);

	snprintf(buf, sizeof(buf), "%s/apps", home);
	cfg->blueprint_dir = strdup(buf);

	cfg->admin_list = strdup("");
	cfg->facade_default = strdup("");
	cfg->font_path = strdup("");
	cfg->font_size = 14;
	cfg->facade_style = strdup("");

	/* If no explicit path, derive from MASQUE_HOME */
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
		} else if (strcmp(section, "auth") == 0) {
			if (strcmp(key, "login") == 0) { free(cfg->login); cfg->login = strdup(val); }
			else if (strcmp(key, "password") == 0) { free(cfg->password); cfg->password = strdup(val); }
		} else if (strcmp(section, "prefs") == 0) {
			if (strcmp(key, "admin") == 0) { free(cfg->admin_list); cfg->admin_list = strdup(val); }
		} else if (strcmp(section, "facade") == 0) {
			if (strcmp(key, "default") == 0) { free(cfg->facade_default); cfg->facade_default = strdup(val); }
			else if (strcmp(key, "font") == 0) { free(cfg->font_path); cfg->font_path = strdup(val); }
			else if (strcmp(key, "font_size") == 0) { cfg->font_size = atoi(val); }
			/* accumulate all [facade] pairs as masque-kv stylesheet */
			{
				int need = strlen(cfg->facade_style) + strlen(key) + strlen(val) + 5;
				cfg->facade_style = realloc(cfg->facade_style, need);
				strcat(cfg->facade_style, key);
				strcat(cfg->facade_style, " = ");
				strcat(cfg->facade_style, val);
				strcat(cfg->facade_style, "\n");
			}
		} else if (strcmp(section, "transport") == 0) {
			if (strcmp(key, "quic_listen") == 0) { free(cfg->quic_listen); cfg->quic_listen = strdup(val); }
			else if (strcmp(key, "quic_cert") == 0) { free(cfg->quic_cert); cfg->quic_cert = strdup(val); }
			else if (strcmp(key, "quic_key") == 0) { free(cfg->quic_key); cfg->quic_key = strdup(val); }
			else if (strcmp(key, "quic_psk") == 0) { free(cfg->quic_psk); cfg->quic_psk = strdup(val); }
		}
	}

	fclose(f);
	log_info("config: loaded from %s", path);
	return cfg;
}

void config_free(masque_config_t *cfg) {
	if (!cfg) return;
	free(cfg->listen_uri);
	free(cfg->face_uri);
	free(cfg->db_path);
	free(cfg->blueprint_dir);
	free(cfg->login);
	free(cfg->password);
	free(cfg->admin_list);
	free(cfg->facade_default);
	free(cfg->font_path);
	free(cfg->facade_style);
	free(cfg->quic_listen);
	free(cfg->quic_cert);
	free(cfg->quic_key);
	free(cfg->quic_psk);
	free(cfg);
}

const char *config_get(masque_config_t *cfg, const char *section, const char *key) {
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
	} else if (strcmp(section, "facade") == 0) {
		if (strcmp(key, "default") == 0) return cfg->facade_default;
		if (strcmp(key, "font") == 0) return cfg->font_path;
	} else if (strcmp(section, "transport") == 0) {
		if (strcmp(key, "quic_listen") == 0) return cfg->quic_listen;
		if (strcmp(key, "quic_cert") == 0) return cfg->quic_cert;
		if (strcmp(key, "quic_key") == 0) return cfg->quic_key;
		if (strcmp(key, "quic_psk") == 0) return cfg->quic_psk;
	}

	return NULL;
}

int config_admin_allowed(masque_config_t *cfg, const char *logic_name) {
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
