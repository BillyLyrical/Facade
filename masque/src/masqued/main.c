/* main.c */
/* masqued entry point */

#define MASQUE_LOG_FILE
#define _POSIX_C_SOURCE 200809L
#include "masqued.h"
#include "../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <errno.h>

static void usage(const char *prog) {
	fprintf(stderr, "usage: %s [--config <path>]\n", prog);
}

static int mkdir_p(const char *path, mode_t mode) {
	char tmp[512];
	char *p = NULL;

	snprintf(tmp, sizeof(tmp), "%s", path);
	for (p = tmp + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			if (mkdir(tmp, mode) != 0 && errno != EEXIST)
				return -1;
			*p = '/';
		}
	}
	return (mkdir(tmp, mode) != 0 && errno != EEXIST) ? -1 : 0;
}

int main(int argc, char **argv) {
	const char *config_path = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
			config_path = argv[++i];
		} else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "unknown option: %s\n", argv[i]);
			usage(argv[0]);
			return 1;
		}
	}

	if (!config_path) {
		const char *home = getenv("HOME");
		if (!home) home = "/tmp";
		char buf[512];
		snprintf(buf, sizeof(buf), "%s/.masque/config", home);
		config_path = strdup(buf);
	}

	masque_config_t *cfg = config_load(config_path);
	if (!cfg) {
		log_error("failed to load config: %s", config_path);
		return 1;
	}

	const char *home = getenv("HOME");
	if (!home) home = "/tmp";

	char log_dir[512];
	snprintf(log_dir, sizeof(log_dir), "%s/.masque/log", home);
	mkdir_p(log_dir, 0755);

	char log_path[512];
	snprintf(log_path, sizeof(log_path), "%s/.masque/log/masqued.log", home);
	log_init(log_path);

	char sock_dir[512];
	snprintf(sock_dir, sizeof(sock_dir), "%s/.masque/sock", home);
	mkdir_p(sock_dir, 0755);

	char db_dir[512];
	snprintf(db_dir, sizeof(db_dir), "%s/.masque/db", home);
	mkdir_p(db_dir, 0755);

	const char *face_path = cfg->face_uri;
	if (strncmp(face_path, "unix://", 7) == 0)
		face_path += 7;

	const char *bind_path = cfg->listen_uri;
	if (strncmp(bind_path, "unix://", 7) == 0)
		bind_path += 7;

	masqued_t *m = masqued_create(bind_path, face_path);
	if (!m) {
		log_error("failed to create masqued");
		config_free(cfg);
		return 1;
	}

	m->config = cfg;

	m->store = store_open(cfg->db_path);
	if (!m->store) {
		log_error("failed to open store: %s", cfg->db_path);
		masqued_free(m);
		return 1;
	}

	if (masqued_start(m) != 0) {
		log_error("failed to start masqued");
		masqued_free(m);
		return 1;
	}

	log_info("masqued running");

	while (1) {
		int rc = masqued_poll(m, 100);
		if (rc < 0) break;
	}

	masqued_free(m);
	log_close();
	return 0;
}
