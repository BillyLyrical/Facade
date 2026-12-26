/* main.c */
/* facaded entry point */

#define _POSIX_C_SOURCE 200809L
#include "facaded.h"
#include "../log.h"
#include "../admin/config/config.h"
#include "../com/transport.h"
#include "blueprint/blueprint.h"
#include "i18n/i18n.h"
#include "admin/admin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>

extern char **environ;

#ifdef HAVE_QUIC
/* Host-linked transport: picoquic is not PIC, so QUIC lives in the
 * executable and is registered into the .so's table via
 * facade_broker_register_transport (see transport_bridge.c). */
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

/* --- Policy hooks (facaded's implementations of facade_broker_ops_t) ---
 * The mechanism asks; these decide — store, filesystem, config, spawn. */

static int op_resolve_blueprint(void *ud, const char *app_identity,
                                const char *bp_name, char **out_text) {
	facaded_t *m = ud;
	const char *bp_dir = m->config ? m->config->blueprint_dir : NULL;
	char *text = bp_resolve(m->store, bp_dir, app_identity, bp_name, NULL);
	if (!text) return -1;
	*out_text = text;
	return 0;
}

static char *op_resolve_stylesheet(void *ud, const char *app_identity,
                                   const char *face_type,
                                   const uint8_t *dialects,
                                   uint8_t dialect_count,
                                   uint8_t *out_dialect,
                                   char *path_out, size_t path_cap) {
	facaded_t *m = ud;
	const char *global_style = (m->config && m->config->face_style &&
	                            m->config->face_style[0])
	                               ? m->config->face_style : NULL;
	return bp_resolve_stylesheet(m->store, app_identity, face_type,
	                             dialects, dialect_count,
	                             global_style, out_dialect,
	                             path_out, path_cap);
}

static void op_apply_i18n(void *ud, const char *app_name,
                          const char *app_identity,
                          const char *face_type, void *tree) {
	facaded_t *m = ud;
	const char *bp_dir = m->config ? m->config->blueprint_dir : NULL;
	facade_i18n_t *i18n = i18n_create(m->store);
	if (i18n) {
		const char *lang = bp_pref_get(bp_dir, app_name, app_identity,
		                              m->store, face_type, "language");
		if (lang && lang[0])
			i18n_set_target_lang(i18n, lang);
		i18n_set_app_name(i18n, app_name);
		i18n_set_app_identity(i18n, app_identity);
	}
	i18n_translate_tree(i18n, tree);
	if (i18n) i18n_free(i18n);
}

/* Borrowed until the next call (broker.h contract). */
static const char *op_resolve_face(void *ud, const char *face_type) {
	facaded_t *m = ud;
	static char path[1024];
	/* store_face_get: 1=found, 0=miss, -1=error (not 0=found). */
	if (m->store &&
	    store_face_get(m->store, face_type, path, sizeof(path)) > 0 &&
	    path[0])
		return path;
	return NULL;
}

/* Borrowed until the next call (broker.h contract). */
static const char *op_resolve_app_face(void *ud, const char *app_name) {
	facaded_t *m = ud;
	static char face[128];
	if (m->store && app_name &&
	    store_logic_get(m->store, app_name, NULL, 0, face, sizeof(face)) > 0
	    && face[0])
		return face;
	return NULL;
}

/* Per-target log level from the store (face:N > app:N > global).
 * Mechanism calls this; the store lives here in the host. */
static int op_log_level_for(facaded_t *m, const char *app_identity,
                            const char *face_type) {
	if (!m->store) return facade_log_get_level();
	return store_log_policy_resolve(m->store, app_identity, face_type);
}

static pid_t op_spawn_face(void *ud, const char *face_path,
                           char *const argv[]) {
	(void)ud;
	pid_t pid = -1;
	int rc = posix_spawn(&pid, face_path, NULL, NULL, argv, environ);
	if (rc != 0) {
		log_error("SPAWN: posix_spawn failed: %s", strerror(rc));
		return -1;
	}
	return pid;
}

static int op_admin_allowed(void *ud, const char *app_name) {
	facaded_t *m = ud;
	/* N3 fail-closed: no config → no allowlist → deny admin. */
	return (m && m->config) ? config_admin_allowed(m->config, app_name) : 0;
}

static int op_on_admin(void *ud, int handle, uint8_t cmd,
                       const uint8_t *payload, uint16_t len) {
	return admin_handle((facaded_t *)ud, handle, cmd, payload, len);
}

int main(int argc, char **argv) {
#ifdef HAVE_QUIC
	facade_broker_register_transport(&quic_server_ops, &quic_client_ops);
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

	/* Path policy lives only in log_init(NULL): $FACADE_HOME/log/facaded.log.
	 * The log leaf is shared with the mechanism .so — no bridge copy. */
	log_init(NULL);

	char sock_dir[512];
	snprintf(sock_dir, sizeof(sock_dir), "%s/sock", home);
	mkdir_p(sock_dir, 0755);

	/* Tidy-up: sweep stale app-channel socks (stem-sid-nonce.sock).
	 * Keeps facaded.sock / face.sock / squiz-* — only the per-session
	 * face pattern. Covers SIGKILL'd faces that never unlinked. */
	{
		DIR *d = opendir(sock_dir);
		if (d) {
			struct dirent *de;
			while ((de = readdir(d)) != NULL) {
				const char *n = de->d_name;
				size_t len = strlen(n);
				if (len < 12 || strcmp(n + len - 5, ".sock") != 0)
					continue;
				if (!strcmp(n, "facaded.sock") || !strncmp(n, "squiz-", 6))
					continue;
				/* app-channel: <stem>-<digits>-<hex>.sock */
				const char *p = n;
				int hyphens = 0, ok = 1;
				for (; *p && p < n + len - 5; p++) {
					if (*p == '-') hyphens++;
					else if (!((*p >= 'a' && *p <= 'z') ||
					           (*p >= '0' && *p <= '9') ||
					           *p == '_'))
						ok = 0;
				}
				if (!ok || hyphens < 2)
					continue;
				char path[600];
				snprintf(path, sizeof(path), "%s/%s", sock_dir, n);
				if (unlink(path) == 0)
					log_info("SWEEP: removed stale sock %s", path);
			}
			closedir(d);
		}
	}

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

	/* facaded is just another host of the mechanism: uris + graces +
	 * policy hooks in, pump until done. */
	facade_broker_config_t bcfg;
	memset(&bcfg, 0, sizeof(bcfg));
	bcfg.cb_size = sizeof(bcfg);
	bcfg.bind_uri = bind_path;
	bcfg.face_uri = face_path;
	bcfg.close_grace_ms = cfg->close_grace_ms;
	bcfg.prompt_grace_ms = cfg->prompt_grace_ms;
	bcfg.face_kill_ms = cfg->face_kill_ms;
	bcfg.ops.resolve_blueprint = op_resolve_blueprint;
	bcfg.ops.resolve_stylesheet = op_resolve_stylesheet;
	bcfg.ops.apply_i18n = op_apply_i18n;
	bcfg.ops.resolve_face = op_resolve_face;
	bcfg.ops.resolve_app_face = op_resolve_app_face;
	bcfg.ops.spawn_face = op_spawn_face;
	bcfg.ops.admin_allowed = op_admin_allowed;
	bcfg.ops.on_admin = op_on_admin;
	/* ud = the broker itself (set after create — hooks get it back) */

	facaded_t *m = (facaded_t *)facade_broker_create(&bcfg);
	if (!m) {
		log_error("failed to create facaded");
		config_free(cfg);
		return 1;
	}
	m->ops.ud = m;

	/* Host scratch for admin + policy hooks (mechanism never reads these) */
	m->config = cfg;
	m->log_level_for = op_log_level_for;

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
		config_free(cfg);
		facade_broker_free((facade_broker_t *)m);
		return 1;
	}

	/* Log policy (logging.md §Level): materialize the global row, apply
	 * it to ourselves. v1 writes only 'global'; target column is ready
	 * for per-app/face rows. DB is truth — push is the live channel. */
	store_log_policy_ensure_global(m->store, 2);
	{
		int lv = 2, keep = 0;
		char roll[16] = "off";
		if (store_log_policy_get(m->store, "global", &lv, roll, sizeof(roll), &keep) == 1) {
			facade_log_set_level(lv);
			facade_log_set_rollover(roll[0] == 'd' ? 1 : 0, keep);
		}
	}

	if (facade_broker_start((facade_broker_t *)m) != 0) {
		log_error("failed to start facaded");
		store_close(m->store);
		config_free(cfg);
		facade_broker_free((facade_broker_t *)m);
		return 1;
	}

	log_info("facaded running (home=%s)", home);

	while (1) {
		int rc = facade_broker_poll((facade_broker_t *)m, 100);
		if (rc < 0) break;
	}

	facade_broker_stop((facade_broker_t *)m);
	facade_broker_free((facade_broker_t *)m);
	store_close(m->store);
	config_free(cfg);
	log_close();
	return 0;
}
