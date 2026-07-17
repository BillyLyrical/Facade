/* squiz.c */
/* One-shot masque runtime: parse blueprint, spawn facade, spawn logic, bridge */

#define _POSIX_C_SOURCE 200809L
#define MASQUE_LOG_FILE
#include "../log.h"
#include "../com/ipc.h"
#include "../com/ipc_server.h"
#include "../com/wire.h"
#include "../masqued/parse/parser.h"
#include "../masqued/parse/lint.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <spawn.h>
#include <poll.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>

extern char **environ;

/* --- Pack helpers --- */

static void pack_u16(uint8_t *buf, uint16_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
}

static void pack_u32(uint8_t *buf, uint32_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
	buf[2] = (uint8_t)((val >> 16) & 0xFF);
	buf[3] = (uint8_t)((val >> 24) & 0xFF);
}

static uint16_t unpack_u16(const uint8_t *buf) {
	return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

static uint32_t unpack_u32(const uint8_t *buf) {
	return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
	       ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

/* --- Read str from wire: [uint16 len][char[] data] --- */

static char *read_str(const uint8_t *payload, uint16_t len, uint16_t *off) {
	if (*off + 2 > len) return NULL;
	uint16_t slen = unpack_u16(payload + *off);
	*off += 2;
	if (*off + slen > len) return NULL;
	char *s = malloc(slen + 1);
	if (!s) return NULL;
	memcpy(s, payload + *off, slen);
	s[slen] = '\0';
	*off += slen;
	return s;
}

/* --- File-based i18n lookup (no DB needed) --- */

#define I18N_MAX_KEY 256
#define I18N_MAX_VAL 2048

typedef struct {
	char **keys;
	char **values;
	uint32_t count;
	uint32_t cap;
} i18n_map_t;

static void i18n_map_init(i18n_map_t *m) {
	m->keys = NULL;
	m->values = NULL;
	m->count = 0;
	m->cap = 0;
}

static void i18n_map_add(i18n_map_t *m, const char *key, const char *val) {
	if (m->count >= m->cap) {
		uint32_t cap = m->cap ? m->cap * 2 : 16;
		char **kk = realloc(m->keys, cap * sizeof(char *));
		char **vv = realloc(m->values, cap * sizeof(char *));
		if (!kk || !vv) { free(kk); free(vv); return; }
		m->keys = kk;
		m->values = vv;
		m->cap = cap;
	}
	m->keys[m->count] = strdup(key);
	m->values[m->count] = strdup(val);
	m->count++;
}

static const char *i18n_map_lookup(const i18n_map_t *m, const char *key) {
	for (uint32_t i = 0; i < m->count; i++) {
		if (strcmp(m->keys[i], key) == 0)
			return m->values[i];
	}
	return NULL;
}

static void i18n_map_free(i18n_map_t *m) {
	for (uint32_t i = 0; i < m->count; i++) {
		free(m->keys[i]);
		free(m->values[i]);
	}
	free(m->keys);
	free(m->values);
}

/* TranslationLookupFn-compatible wrapper for i18n_map_t */
static const char *i18n_file_lookup(const char *source_lang, const char *target_lang,
                                    const char *string, void *ud) {
	(void)source_lang; (void)target_lang;
	const i18n_map_t *m = (const i18n_map_t *)ud;
	return i18n_map_lookup(m, string);
}

/* Parse a .i18n file into an i18n_map_t. Format:
 * [translations]
 * key = value
 * key += plural_value   (stored as "key+" → value)
 * Lines starting with # are comments.
 */
static int i18n_load_file(i18n_map_t *m, const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return -1;

	char line[4096];
	int section = -1;
	int count = 0;

	while (fgets(line, sizeof(line), f)) {
		char *p = line;
		while (*p && (*p == ' ' || *p == '\t')) p++;
		if (*p == '\0' || *p == '#') continue;

		if (*p == '[') {
			if (strstr(p, "[translations]")) section = 1;
			else if (strstr(p, "[locale]")) section = 0;
			continue;
		}

		if (section != 1) continue;

		/* Find += first (plural), then = */
		const char *plus_eq = strstr(p, "+=");
		const char *eq = strchr(p, '=');
		const char *op = NULL;
		int is_plural = 0;

		if (plus_eq && (!eq || plus_eq < eq)) {
			op = plus_eq;
			is_plural = 1;
		} else if (eq) {
			op = eq;
			is_plural = 0;
		} else {
			continue;
		}

		/* Extract key */
		int klen = (int)(op - p);
		while (klen > 0 && (p[klen-1] == ' ' || p[klen-1] == '\t')) klen--;
		if (klen <= 0 || klen >= I18N_MAX_KEY) continue;

		char key[I18N_MAX_KEY];
		memcpy(key, p, klen);
		if (is_plural) key[klen++] = '+';
		key[klen] = '\0';

		/* Extract value */
		const char *val = op + (is_plural ? 2 : 1);
		while (*val == ' ' || *val == '\t') val++;
		int vlen = (int)strlen(val);
		while (vlen > 0 && (val[vlen-1] == '\n' || val[vlen-1] == '\r'
		      || val[vlen-1] == ' ' || val[vlen-1] == '\t')) vlen--;
		if (vlen <= 0 || vlen >= I18N_MAX_VAL) continue;

		char value[I18N_MAX_VAL];
		memcpy(value, val, vlen);
		value[vlen] = '\0';

		i18n_map_add(m, key, value);
		count++;
	}

	fclose(f);
	return count;
}

/* Scan ~/.masque/styles/ for .masque-kv files and print to stderr */
static void show_stylesheets(void) {
	const char *home = getenv("HOME");
	if (!home) { fprintf(stderr, "no HOME set\n"); return; }

	char styles_dir[1024];
	snprintf(styles_dir, sizeof(styles_dir), "%s/.masque/styles", home);

	DIR *d = opendir(styles_dir);
	if (!d) {
		fprintf(stderr, "no stylesheets found at %s/\n", styles_dir);
		return;
	}

	int found = 0;
	struct dirent *ent;
	char path[2048];

	while ((ent = readdir(d)) != NULL) {
		if (ent->d_name[0] == '.') continue;

		/* Check if it's a directory (dialect) */
		snprintf(path, sizeof(path), "%s/%s", styles_dir, ent->d_name);
		struct stat st;
				if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;

		/* Scan for stylesheet files in dialect subdir */
		DIR *dd = opendir(path);
		if (!dd) continue;

		struct dirent *file;
		while ((file = readdir(dd)) != NULL) {
			if (file->d_name[0] == '.') continue;
			fprintf(stderr, "  %s/%s/%s\n", styles_dir, ent->d_name, file->d_name);
			found++;
		}
		closedir(dd);
	}

	closedir(d);

	if (!found)
		fprintf(stderr, "no .masque-kv files found in %s/\n", styles_dir);
}

/* --- Message builder --- */

typedef struct {
	uint8_t *data;
	uint32_t len;
} sq_buf_t;

static sq_buf_t sq_begin(uint8_t msg_type, uint16_t surface_id) {
	sq_buf_t m = {0};
	m.len = 3;
	m.data = malloc(3);
	if (m.data) {
		m.data[0] = msg_type;
		pack_u16(m.data + 1, surface_id);
	}
	return m;
}

static int sq_append_u8(sq_buf_t *m, uint8_t val) {
	uint8_t *tmp = realloc(m->data, m->len + 1);
	if (!tmp) return -1;
	tmp[m->len] = val;
	m->data = tmp;
	m->len++;
	return 0;
}

static int sq_append_u32(sq_buf_t *m, uint32_t val) {
	uint8_t *tmp = realloc(m->data, m->len + 4);
	if (!tmp) return -1;
	pack_u32(tmp + m->len, val);
	m->data = tmp;
	m->len += 4;
	return 0;
}

static int sq_append_str(sq_buf_t *m, const char *s) {
	uint16_t slen = s ? (uint16_t)strlen(s) : 0;
	uint8_t *tmp = realloc(m->data, m->len + 2 + slen);
	if (!tmp) return -1;
	pack_u16(tmp + m->len, slen);
	if (slen) memcpy(tmp + m->len + 2, s, slen);
	m->data = tmp;
	m->len += 2 + slen;
	return 0;
}

static int sq_append_raw(sq_buf_t *m, const void *data, uint32_t len) {
	uint8_t *tmp = realloc(m->data, m->len + len);
	if (!tmp) return -1;
	memcpy(tmp + m->len, data, len);
	m->data = tmp;
	m->len += len;
	return 0;
}

/* --- Globals --- */

static volatile int g_running = 1;
static void sighandler(int sig) { (void)sig; g_running = 0; }

static pid_t g_facade_pid = 0;
static pid_t g_logic_pid = 0;

/* --- Read file into malloc'd buffer --- */

static char *read_file(const char *path, uint32_t *out_len) {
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
	*out_len = (uint32_t)n;
	return buf;
}

/* --- Usage --- */

static void usage(const char *prog) {
	fprintf(stderr,
		"usage: %s -f <facade> -b <blueprint.masque> [-l <logic>] [-s <style.masque-kv>] [-i <lang>] [-t <timeout_ms>] [-r] [-v] [--lint] [--show-stylesheets] [-- <logic-args...>]\n"
		"  -i <lang>       language for i18n (loads ~/.masque/i18n/<lang>.i18n)\n"
		"  --show-stylesheets  list available .masque-kv stylesheets\n"
		"  -v              verbose: show log output on stderr\n",
		prog);
}

/* --- Spawn child --- */

static pid_t spawn_child(const char *path, char **argv) {
	pid_t pid;
	int rc = posix_spawn(&pid, path, NULL, NULL, argv, environ);
	if (rc != 0) {
		log_error("spawn %s: %s", path, strerror(rc));
		return -1;
	}
	return pid;
}

/* --- Main --- */

int main(int argc, char **argv) {
	const char *facade_path = NULL;
	const char *blueprint_path = NULL;
	const char *logic_path = NULL;
	const char *style_path = NULL;
	const char *i18n_lang = NULL;
	int timeout_ms = -1;
	int lint_only = 0;
	int report = 0;
	int verbose = 0;
	int show_styles = 0;
	int logic_argc = 0;
	char **logic_argv = NULL;

	/* Parse args */
	int logic_sep = 0;
	for (int i = 1; i < argc; i++) {
		if (logic_sep) {
			logic_argv = &argv[i];
			logic_argc = argc - i;
			break;
		}
		if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
			facade_path = argv[++i];
		} else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
			blueprint_path = argv[++i];
		} else if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) {
			logic_path = argv[++i];
		} else 		if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
			style_path = argv[++i];
		} else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
			i18n_lang = argv[++i];
		} else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
			timeout_ms = atoi(argv[++i]);
		} else if (strcmp(argv[i], "-r") == 0) {
			report = 1;
		} else if (strcmp(argv[i], "--lint") == 0) {
			lint_only = 1;
		} else if (strcmp(argv[i], "--show-stylesheets") == 0) {
			show_styles = 1;
		} else if (strcmp(argv[i], "--") == 0) {
			logic_sep = 1;
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "unknown option: %s\n", argv[i]);
			usage(argv[0]);
			return 1;
		}
	}

	/* Show stylesheets and exit */
	if (show_styles) {
		show_stylesheets();
		return 0;
	}

	if (!facade_path || !blueprint_path) {
		if (lint_only && blueprint_path) {
			/* lint mode: facade not needed */
		} else {
			fprintf(stderr, "error: -f and -b are required\n");
			usage(argv[0]);
			return 1;
		}
	}

	/* Init logging */
	log_init("/dev/stderr");
	log_info("squiz starting");

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	/* Read blueprint */
	uint32_t bp_len = 0;
	char *bp_text = read_file(blueprint_path, &bp_len);
	if (!bp_text) {
		log_error("cannot read blueprint: %s", blueprint_path);
		return 1;
	}
	log_info("blueprint: %s (%u bytes)", blueprint_path, bp_len);

	/* Parse */
	const char *parse_err = NULL;
	int parse_line = 0, parse_col = 0;
	MasqueTree *tree = masque_parse(bp_text, NULL, &parse_err, &parse_line, &parse_col);
	if (!tree) {
		free(bp_text);
		log_error("parse: %s at %d:%d", parse_err ? parse_err : "unknown",
		          parse_line, parse_col);
		return 1;
	}

	/* Validate */
	MasqueErrorList errors = masque_validate(tree);
	if (errors.count > 0) {
		log_error("validate: %u errors, first at %d:%d", errors.count,
		          errors.errors[0].line, errors.errors[0].col);
		masque_error_free(errors);
		masque_tree_free(tree);
		free(bp_text);
		return 1;
	}
	masque_error_free(errors);

	/* Lint */
	MasqueErrorList warnings = masque_lint(tree, bp_text);
	free(bp_text);
	if (warnings.count > 0) {
		for (uint32_t i = 0; i < warnings.count; i++) {
			if (warnings.errors[i].line > 0)
				fprintf(stderr, "WARN %d:%d: %s\n",
				        warnings.errors[i].line, warnings.errors[i].col,
				        warnings.errors[i].msg);
			else
				fprintf(stderr, "WARN: %s\n", warnings.errors[i].msg);
		}
		if (lint_only) {
			masque_error_free(warnings);
			masque_tree_free(tree);
			return warnings.count > 0 ? 1 : 0;
		}
	}
	masque_error_free(warnings);

	/* Translate: resolve @key references from .i18n files or Blueprint maps */
	i18n_map_t i18n_map;
	i18n_map_init(&i18n_map);
	if (i18n_lang) {
		char i18n_path[512];
		const char *home = getenv("HOME");
		if (home) {
			snprintf(i18n_path, sizeof(i18n_path), "%s/.masque/i18n/%s.i18n", home, i18n_lang);
			int n = i18n_load_file(&i18n_map, i18n_path);
			if (n > 0)
				log_info("i18n: loaded %d entries from %s", n, i18n_path);
			else
				log_info("i18n: no entries from %s", i18n_path);
		}
	}
	/* Always run masque_translate — resolves Blueprint Translate[...] blocks
	   even without external i18n files (lookup=NULL means Blueprint-only) */
	masque_translate(tree, "en", i18n_lang ? i18n_lang : "en",
	                 i18n_map.count > 0 ? i18n_file_lookup : NULL,
	                 i18n_map.count > 0 ? &i18n_map : NULL);
	i18n_map_free(&i18n_map);

	/* Emit */
	MasqueStream stream = masque_emit(tree);
	masque_tree_free(tree);
	if (!stream.bytes || stream.size == 0) {
		log_error("emit: empty stream");
		return 1;
	}
	log_info("emit: %u bytes", stream.size);

	/* Read stylesheet (optional) */
	uint32_t style_len = 0;
	char *style_text = NULL;
	if (style_path) {
		style_text = read_file(style_path, &style_len);
		if (!style_text) {
			log_error("cannot read stylesheet: %s", style_path);
			masque_stream_free(stream);
			return 1;
		}
		log_info("stylesheet: %s (%u bytes)", style_path, style_len);
	}

	/* Create temp dir */
	char tmpdir[] = "/tmp/squiz-XXXXXX";
	if (!mkdtemp(tmpdir)) {
		log_error("mkdtemp: %s", strerror(errno));
		free(style_text);
		masque_stream_free(stream);
		return 1;
	}
	log_info("tmpdir: %s", tmpdir);

	/* Build face socket URI */
	char face_sock_path[512];
	snprintf(face_sock_path, sizeof(face_sock_path), "%s/face.sock", tmpdir);
	char face_uri[512];
	snprintf(face_uri, sizeof(face_uri), "unix://%s", face_sock_path);

	/* Build bind socket URI */
	char bind_sock_path[512];
	snprintf(bind_sock_path, sizeof(bind_sock_path), "%s/bind.sock", tmpdir);
	char bind_uri[512];
	snprintf(bind_uri, sizeof(bind_uri), "unix://%s", bind_sock_path);

	/* Create face server (facade connects here) */
	ipc_server_t *face_srv = ipc_server_init(face_sock_path, 0);
	if (!face_srv) {
		log_error("face server init failed: %s", face_sock_path);
		goto cleanup;
	}
	log_info("face server listening on %s", face_uri);

	/* Create bind server (logic connects here) */
	ipc_server_t *bind_srv = NULL;
	if (logic_path) {
		bind_srv = ipc_server_init(bind_sock_path, 0);
		if (!bind_srv) {
			log_error("bind server init failed: %s", bind_sock_path);
			ipc_server_destroy(face_srv);
			goto cleanup;
		}
		log_info("bind server listening on %s", bind_uri);
	}

	/* Set LD_LIBRARY_PATH for child processes */
	const char *existing_ld = getenv("LD_LIBRARY_PATH");
	char ld_path[2048];
	snprintf(ld_path, sizeof(ld_path),
	         "/home/masque/dev/nng/build:/home/masque/dev/Masque/masque/lib:%s",
	         existing_ld ? existing_ld : "");
	setenv("LD_LIBRARY_PATH", ld_path, 1);

	/* Spawn facade */
	char session_id_str[16];
	snprintf(session_id_str, sizeof(session_id_str), "1");
	char *facade_argv[] = {
		(char *)facade_path,
		"--masqued-socket", face_uri,
		"--session-id", session_id_str,
		NULL
	};
	g_facade_pid = spawn_child(facade_path, facade_argv);
	if (g_facade_pid < 0) {
		log_error("failed to spawn facade: %s", facade_path);
		if (bind_srv) ipc_server_destroy(bind_srv);
		ipc_server_destroy(face_srv);
		goto cleanup;
	}
	log_info("facade: pid=%d", g_facade_pid);

	/* Wait for facade to connect + send FACE_HELLO */
	int facade_handle = -1;
	char facade_app_uri[512] = {0};
	{
		int face_fd = ipc_server_get_event_fd(face_srv);
		struct pollfd pfd = { .fd = face_fd, .events = POLLIN };
		int got_hello = 0;

		while (g_running && !got_hello) {
			int n = poll(&pfd, 1, 5000);
			if (n <= 0) {
				log_error("timeout waiting for facade connection");
				kill(g_facade_pid, SIGTERM);
				if (bind_srv) ipc_server_destroy(bind_srv);
				ipc_server_destroy(face_srv);
				goto cleanup;
			}
			ipc_event_t *evt = ipc_server_read_event(face_srv);
			if (!evt) continue;

			if (evt->type == IPC_EVENT_CONNECT) {
				facade_handle = evt->client_handle;
				log_info("facade connected (handle=%d)", facade_handle);
			} else if (evt->type == IPC_EVENT_MSG) {
				const uint8_t *p = (const uint8_t *)evt->data;
				uint16_t plen = (uint16_t)evt->len;
				if (plen >= 3 && p[0] == MSG_FACE_HELLO) {
					/* Payload: [session_id(4)][uri_str] */
					const uint8_t *payload = p + 3;
					uint16_t payload_len = plen - 3;
					if (payload_len >= 4) {
						uint16_t off = 4; /* skip session_id */
						char *uri = read_str(payload, payload_len, &off);
						if (uri) {
							snprintf(facade_app_uri, sizeof(facade_app_uri), "%s", uri);
							free(uri);
						}
					}
					log_info("FACE_HELLO received, app_uri=%s", facade_app_uri);
					got_hello = 1;
				}
			}
			ipc_event_free(evt);
		}

		if (!got_hello || facade_handle < 0) {
			log_error("no FACE_HELLO received");
			kill(g_facade_pid, SIGTERM);
			if (bind_srv) ipc_server_destroy(bind_srv);
			ipc_server_destroy(face_srv);
			goto cleanup;
		}
	}

	/* Send NEW_SURFACE back on the face server connection */
	{
		sq_buf_t msg = sq_begin(MSG_NEW_SURFACE, 1);
		sq_append_u8(&msg, style_text ? 1 : 0);
		if (style_text) {
			/* Detect dialect from file extension */
			uint8_t dialect = STYLE_DIALECT_MASQUE_KV;
			if (style_path) {
				const char *ext = strrchr(style_path, '.');
				if (ext && strcmp(ext, ".css") == 0)
					dialect = STYLE_DIALECT_CSS;
				else if (ext && strcmp(ext, ".qss") == 0)
					dialect = STYLE_DIALECT_QSS;
			}
			sq_append_u8(&msg, dialect);
			sq_append_u32(&msg, style_len);
			sq_append_raw(&msg, style_text, style_len);
		}
		sq_append_u32(&msg, stream.size);
		sq_append_raw(&msg, stream.bytes, stream.size);

		ipc_server_send(face_srv, facade_handle, msg.data, msg.len);
		free(msg.data);
		log_info("NEW_SURFACE sent (tree=%u, style=%s)", stream.size,
		         style_text ? "yes" : "no");
	}

	masque_stream_free(stream);
	free(style_text);

	/* If no logic, wait for facade to exit */
	if (!logic_path) {
		log_info("preview mode — waiting for facade");
		int face_fd = ipc_server_get_event_fd(face_srv);
		int preview_ms = timeout_ms > 0 ? timeout_ms : 5000;  /* default 5s */
		int elapsed = 0;
		while (g_running && elapsed < preview_ms) {
			int status;
			pid_t p = waitpid(g_facade_pid, &status, WNOHANG);
			if (p > 0) {
				log_info("facade exited (status=%d)", WEXITSTATUS(status));
				break;
			}
			struct pollfd pfd = { .fd = face_fd, .events = POLLIN };
			int n = poll(&pfd, 1, 50);
			elapsed += 50;
			if (n > 0 && (pfd.revents & POLLIN)) {
				ipc_event_t *evt = ipc_server_read_event(face_srv);
				if (evt) {
					if (evt->type == IPC_EVENT_DISCONNECT) {
						log_info("facade disconnected");
						ipc_event_free(evt);
						break;
					}
					ipc_event_free(evt);
				}
			}
		}
		if (elapsed >= preview_ms)
			log_info("preview timeout after %dms", preview_ms);
		goto cleanup;
	}

	/* Set MASQUE_BROKER_URI for logic */
	setenv("MASQUE_BROKER_URI", bind_uri, 1);

	/* Spawn logic */
	{
		char **argv = malloc((logic_argc + 2) * sizeof(char *));
		argv[0] = strdup(logic_path);
		for (int i = 0; i < logic_argc; i++)
			argv[i + 1] = strdup(logic_argv[i]);
		argv[logic_argc + 1] = NULL;
		g_logic_pid = spawn_child(logic_path, argv);
		for (int i = 0; argv[i]; i++) free(argv[i]);
		free(argv);
	}

	if (g_logic_pid < 0) {
		log_error("failed to spawn logic: %s", logic_path);
		kill(g_facade_pid, SIGTERM);
		if (bind_srv) ipc_server_destroy(bind_srv);
		ipc_server_destroy(face_srv);
		goto cleanup;
	}
	log_info("logic: pid=%d", g_logic_pid);

	/* Main loop — poll both face server and bind server */
	{
		int deadline_ms = timeout_ms;
		int face_fd = ipc_server_get_event_fd(face_srv);
		int bind_fd = bind_srv ? ipc_server_get_event_fd(bind_srv) : -1;

		/* Bind protocol state */
		int logic_handle = -1;
		int got_hello = 0;
		int got_register = 0;
		int got_ready = 0;

		struct pollfd fds[2];
		fds[0].fd = face_fd;
		fds[0].events = POLLIN;
		fds[1].fd = bind_fd;
		fds[1].events = POLLIN;

		while (g_running) {
			/* Check child exits */
			int status;
			pid_t p = waitpid(-1, &status, WNOHANG);
			if (p == g_logic_pid) {
				log_info("logic exited (status=%d)", WEXITSTATUS(status));
				break;
			}
			if (p == g_facade_pid) {
				log_info("facade exited (status=%d)", WEXITSTATUS(status));
				break;
			}

			int nfds = bind_fd >= 0 ? 2 : 1;
			int n = poll(fds, nfds, 100);
			if (n <= 0) goto tick;

		 /* Process face server events */
			if (fds[0].revents & POLLIN) {
				ipc_event_t *evt = ipc_server_read_event(face_srv);
				if (evt) {
					if (evt->type == IPC_EVENT_MSG) {
						const uint8_t *p = (const uint8_t *)evt->data;
						uint16_t plen = (uint16_t)evt->len;
						if (plen >= 3) {
							uint8_t msg_type = p[0];
							if (msg_type == MSG_FACE_READY) {
								got_ready = 1;
								log_info("FACE_READY received");
								/* If logic already registered, send OK_SURFACE now */
								if (got_register && logic_handle >= 0) {
									sq_buf_t msg = sq_begin(MSG_OK_SURFACE, 1);
									sq_append_str(&msg, facade_app_uri);
									ipc_server_send(bind_srv, logic_handle, msg.data, msg.len);
									free(msg.data);
									log_info("OK_SURFACE sent to logic (uri=%s)", facade_app_uri);
								}
							} else if (msg_type == MSG_FACE_SIGNAL || msg_type == MSG_FACE_VAR) {
								log_debug("face msg type=%d (logic handles directly)", msg_type);
							}
						}
					} else if (evt->type == IPC_EVENT_DISCONNECT) {
						log_info("facade disconnected");
						ipc_event_free(evt);
						break;
					}
					ipc_event_free(evt);
				}
			}

		 /* Process bind server events (logic app) */
			if (bind_fd >= 0 && (fds[1].revents & POLLIN)) {
				ipc_event_t *evt = ipc_server_read_event(bind_srv);
				if (evt) {
					if (evt->type == IPC_EVENT_CONNECT) {
						logic_handle = evt->client_handle;
						log_info("logic connected (handle=%d)", logic_handle);
					} else if (evt->type == IPC_EVENT_MSG) {
						const uint8_t *p = (const uint8_t *)evt->data;
						uint16_t plen = (uint16_t)evt->len;
						if (plen >= 3) {
							uint8_t msg_type = p[0];
							const uint8_t *payload = p + 3;
							uint16_t payload_len = plen - 3;

							if (msg_type == MSG_HELLO && !got_hello) {
								/* Extract app name */
								uint16_t off = 0;
								char *name = read_str(payload, payload_len, &off);
								log_info("HELLO: app='%s'", name ? name : "?");
								free(name);

								/* Send OK_GET_READY with session_id=1 */
								sq_buf_t msg = sq_begin(MSG_OK_GET_READY, 0);
								sq_append_u32(&msg, 1);
								ipc_server_send(bind_srv, logic_handle, msg.data, msg.len);
								free(msg.data);
								got_hello = 1;
								log_info("OK_GET_READY sent");
							} else if (msg_type == MSG_REGISTER && got_hello && !got_register) {
								/* Extract blueprint (ignore — we already have it) */
								uint16_t off = 0;
								char *bp = read_str(payload, payload_len, &off);
								log_info("REGISTER: blueprint='%s'", bp ? bp : "(text)");
								free(bp);
								got_register = 1;

								/* If facade already ready, send OK_SURFACE now */
								if (got_ready) {
									sq_buf_t msg = sq_begin(MSG_OK_SURFACE, 1);
									sq_append_str(&msg, facade_app_uri);
									ipc_server_send(bind_srv, logic_handle, msg.data, msg.len);
									free(msg.data);
									log_info("OK_SURFACE sent (uri=%s)", facade_app_uri);
								} else {
									log_info("REGISTER received, waiting for FACE_READY");
								}
							}
						}
					} else if (evt->type == IPC_EVENT_DISCONNECT) {
						log_info("logic disconnected");
						/* Don't break — logic may reconnect or we may still be running */
					}
					ipc_event_free(evt);
				}
			}

tick:
			/* Timeout */
			if (deadline_ms >= 0) {
				deadline_ms -= 100;
				if (deadline_ms <= 0) {
					log_info("timeout reached");
					break;
				}
			}
		}
	}

cleanup:
	/* Kill children */
	if (g_logic_pid > 0) {
		kill(g_logic_pid, SIGTERM);
		waitpid(g_logic_pid, NULL, 0);
	}
	if (g_facade_pid > 0) {
		kill(g_facade_pid, SIGTERM);
		waitpid(g_facade_pid, NULL, 0);
	}

	/* Report logs */
	if (report) {
		char log_path[512];
		snprintf(log_path, sizeof(log_path), "%s/log/masqued.log", tmpdir);
		FILE *lf = fopen(log_path, "r");
		if (lf) {
			fprintf(stderr, "--- squiz logs ---\n");
			char line[1024];
			while (fgets(line, sizeof(line), lf))
				fputs(line, stderr);
			fclose(lf);
		}
	}

	if (face_srv)
		ipc_server_destroy(face_srv);

	/* Remove tmpdir */
	char cmd[600];
	snprintf(cmd, sizeof(cmd), "rm -rf %s", tmpdir);
	system(cmd);

	log_info("squiz exiting");
	log_close();
	return 0;
}
