/* main.c */
/* facaded entry point */

#define _POSIX_C_SOURCE 200809L
#include "facaded.h"
#include "../log.h"
#include "../admin/config/config.h"
#include "../com/transport.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <errno.h>

#ifdef HAVE_QUIC
/* Host-linked transport: picoquic is not PIC, so QUIC lives in the
 * executable and is registered here (see com/transport.c). */
extern const facade_server_ops_t quic_server_ops;
extern const facade_client_ops_t quic_client_ops;
#endif

static void usage(const char *prog) {
	fprintf(stderr,
		"usage: %s [options]\n"
		"  --config <path>       config file (default: $FACADE_HOME/config)\n"
		"  --face <path>       default face binary (overrides config)\n"
		"  --bind <uri>          BIND socket URI (overrides config)\n"
		"  --blueprint <path>    default blueprint for testing\n"
		"  --home <path>         facade home directory (overrides FACADE_HOME)\n"
		"  --quic-listen <uri>   QUIC listener URI (e.g. quic://0.0.0.0:4433)\n"
		"  --quic-cert <path>    TLS certificate for QUIC\n"
		"  --quic-key <path>     TLS private key for QUIC\n"
		"  --quic-psk <key>      Pre-shared key for QUIC auth\n",
		prog);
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
#ifdef HAVE_QUIC
	transport_register(&quic_server_ops, &quic_client_ops);
#endif

	const char *config_path = NULL;
	const char *cli_face = NULL;
	const char *cli_bind = NULL;
	const char *cli_blueprint = NULL;
	const char *cli_home = NULL;
	const char *cli_quic_listen = NULL;
	const char *cli_quic_cert = NULL;
	const char *cli_quic_key = NULL;
	const char *cli_quic_psk = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
			config_path = argv[++i];
		} else if (strcmp(argv[i], "--face") == 0 && i + 1 < argc) {
			cli_face = argv[++i];
		} else if (strcmp(argv[i], "--bind") == 0 && i + 1 < argc) {
			cli_bind = argv[++i];
		} else if (strcmp(argv[i], "--blueprint") == 0 && i + 1 < argc) {
			cli_blueprint = argv[++i];
		} else if (strcmp(argv[i], "--home") == 0 && i + 1 < argc) {
			cli_home = argv[++i];
		} else if (strcmp(argv[i], "--quic-listen") == 0 && i + 1 < argc) {
			cli_quic_listen = argv[++i];
		} else if (strcmp(argv[i], "--quic-cert") == 0 && i + 1 < argc) {
			cli_quic_cert = argv[++i];
		} else if (strcmp(argv[i], "--quic-key") == 0 && i + 1 < argc) {
			cli_quic_key = argv[++i];
		} else if (strcmp(argv[i], "--quic-psk") == 0 && i + 1 < argc) {
			cli_quic_psk = argv[++i];
		} else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "unknown option: %s\n", argv[i]);
			usage(argv[0]);
			return 1;
		}
	}

	/* --home overrides FACADE_HOME env var */
	if (cli_home) setenv("FACADE_HOME", cli_home, 1);

	/* config_load derives from FACADE_HOME if no explicit path */
	facade_config_t *cfg = config_load(config_path);
	if (!cfg) {
		log_error("failed to load config: %s", config_path ? config_path : "(default)");
		return 1;
	}

	const char *home = facade_home();

	char log_dir[512];
	snprintf(log_dir, sizeof(log_dir), "%s/log", home);
	mkdir_p(log_dir, 0755);

	char log_path[512];
	snprintf(log_path, sizeof(log_path), "%s/log/facaded.log", home);
	log_init(log_path);

	char sock_dir[512];
	snprintf(sock_dir, sizeof(sock_dir), "%s/sock", home);
	mkdir_p(sock_dir, 0755);

	char db_dir[512];
	snprintf(db_dir, sizeof(db_dir), "%s/db", home);
	mkdir_p(db_dir, 0755);

	/* Resolve default face: CLI > config > error */
	const char *face_source = cli_face;
	if (!face_source || !*face_source)
		face_source = cfg->face_default;
	if (!face_source || !*face_source) {
		log_error("no face specified: use --face or [face] default in config");
		config_free(cfg);
		return 1;
	}

	/* Resolve bind URI: CLI > config */
	const char *bind_uri = cli_bind;
	if (!bind_uri || !*bind_uri)
		bind_uri = cfg->listen_uri;

	const char *face_uri = cfg->face_uri;

	const char *face_path = face_uri;
	if (strncmp(face_path, "unix://", 7) == 0)
		face_path += 7;

	const char *bind_path = bind_uri;
	if (strncmp(bind_path, "unix://", 7) == 0)
		bind_path += 7;

	facaded_t *m = facaded_create(bind_path, face_path);
	if (!m) {
		log_error("failed to create facaded");
		config_free(cfg);
		return 1;
	}

	m->config = cfg;

	/* Apply CLI overrides for QUIC */
	if (cli_quic_listen) { free(cfg->quic_listen); cfg->quic_listen = strdup(cli_quic_listen); }
	if (cli_quic_cert) { free(cfg->quic_cert); cfg->quic_cert = strdup(cli_quic_cert); }
	if (cli_quic_key) { free(cfg->quic_key); cfg->quic_key = strdup(cli_quic_key); }
	if (cli_quic_psk) { free(cfg->quic_psk); cfg->quic_psk = strdup(cli_quic_psk); }

	/* Store resolved face path */
	m->default_face = strdup(face_source);
	log_info("default face: %s", m->default_face);

	/* Store default blueprint if given */
	if (cli_blueprint) {
		/* Read blueprint file into memory for testing */
		FILE *f = fopen(cli_blueprint, "r");
		if (f) {
			fseek(f, 0, SEEK_END);
			long len = ftell(f);
			fseek(f, 0, SEEK_SET);
			if (len > 0) {
				char *buf = malloc(len + 1);
				if (buf) {
					size_t n = fread(buf, 1, len, f);
					buf[n] = '\0';
					/* Store in a temp field — for now log it */
					log_info("default blueprint: %s (%zu bytes)", cli_blueprint, strlen(buf));
					free(buf);
				}
			}
			fclose(f);
		}
	}

	m->store = store_open(cfg->db_path);
	if (!m->store) {
		log_error("failed to open store: %s", cfg->db_path);
		facaded_free(m);
		return 1;
	}

	if (facaded_start(m) != 0) {
		log_error("failed to start facaded");
		facaded_free(m);
		return 1;
	}

	log_info("facaded running (home=%s)", home);

	while (1) {
		int rc = facaded_poll(m, 100);
		if (rc < 0) break;
	}

	facaded_free(m);
	log_close();
	return 0;
}
