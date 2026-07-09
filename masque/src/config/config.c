/* config.c */
/* INI-style config parser for ~/.masque/config */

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

masque_config_t *config_load(const char *path) {
	masque_config_t *cfg = calloc(1, sizeof(*cfg));
	if (!cfg) return NULL;

	/* defaults */
	const char *home = getenv("HOME");
	if (!home) home = "/tmp";

	char buf[512];
	snprintf(buf, sizeof(buf), "unix://%s/.masque/sock/broker.sock", home);
	cfg->listen_uri = strdup(buf);

	snprintf(buf, sizeof(buf), "unix://%s/.masque/sock/face.sock", home);
	cfg->face_uri = strdup(buf);

	snprintf(buf, sizeof(buf), "%s/.masque/db/broker.db", home);
	cfg->db_path = strdup(buf);

	snprintf(buf, sizeof(buf), "%s/.masque/blueprints", home);
	cfg->blueprint_dir = strdup(buf);

	cfg->admin_list = strdup("");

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
