/* blueprint.c */
/* Blueprints: schema + CRUD + foreach + save */

#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "../../log.h"
#include "../../sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void mkdir_p(const char *path) {
	char tmp[1024];
	snprintf(tmp, sizeof(tmp), "%s", path);
	for (char *p = tmp + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			mkdir(tmp, 0755);
			*p = '/';
		}
	}
	mkdir(tmp, 0755);
}

/* --- Schema --- */

void schema_blueprints(sqlite3 *db) {
	store_exec(db,
		"CREATE TABLE IF NOT EXISTS _blueprints_new ("
		"  app_identity TEXT NOT NULL,"
		"  bp_name TEXT NOT NULL,"
		"  file_path TEXT NOT NULL,"
		"  checksum TEXT,"
		"  face TEXT,"
		"  created_at TEXT DEFAULT (datetime('now')),"
		"  updated_at TEXT DEFAULT (datetime('now')),"
		"  PRIMARY KEY (app_identity, bp_name)"
		")");
	{
		sqlite3_stmt *chk;
		int has_old = 0;
		if (sqlite3_prepare_v2(db,
			"SELECT name FROM sqlite_master "
			"WHERE type='table' AND name='blueprints'", -1, &chk, NULL) == SQLITE_OK) {
			if (sqlite3_step(chk) == SQLITE_ROW) has_old = 1;
			sqlite3_finalize(chk);
		}
		if (has_old) {
			sqlite3_stmt *col;
			int has_logic_name = 0;
			if (sqlite3_prepare_v2(db,
				"PRAGMA table_info(blueprints)", -1, &col, NULL) == SQLITE_OK) {
				while (sqlite3_step(col) == SQLITE_ROW) {
					const char *cname = (const char *)sqlite3_column_text(col, 1);
					if (cname && strcmp(cname, "logic_name") == 0) has_logic_name = 1;
				}
				sqlite3_finalize(col);
			}
			if (has_logic_name) {
				store_exec(db,
					"INSERT OR REPLACE INTO _blueprints_new "
					"(app_identity, bp_name, file_path, created_at) "
					"SELECT logic_name, name, path, created_at FROM blueprints");
				store_exec(db, "DROP TABLE blueprints");
				store_exec(db, "ALTER TABLE _blueprints_new RENAME TO blueprints");
			} else {
				/* Already app_identity schema — keep it; discard empty temp.
				 * (Dropping blueprints here wiped pins on every store_open.) */
				store_exec(db, "DROP TABLE IF EXISTS _blueprints_new");
			}
		} else {
			store_exec(db, "ALTER TABLE _blueprints_new RENAME TO blueprints");
		}
	}
}

/* --- CRUD --- */

int store_blueprint_add(facade_store_t *s, const char *app_identity,
                        const char *bp_name, const char *file_path,
                        const char *checksum, const char *face) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT OR REPLACE INTO blueprints "
		"(app_identity, bp_name, file_path, checksum, face, updated_at) "
		"VALUES (?, ?, ?, ?, ?, datetime('now'))", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, file_path, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, checksum, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 5, face, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_blueprint_remove(facade_store_t *s, const char *app_identity,
                           const char *bp_name) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"DELETE FROM blueprints WHERE app_identity = ? AND bp_name = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_blueprint_count(facade_store_t *s) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s), "SELECT COUNT(*) FROM blueprints", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	int count = -1;
	if (sqlite3_step(stmt) == SQLITE_ROW)
		count = sqlite3_column_int(stmt, 0);
	sqlite3_finalize(stmt);
	return count;
}

int store_blueprint_get(facade_store_t *s, const char *app_identity,
                        const char *bp_name, char *path_out, int path_cap,
                        char *checksum_out, int checksum_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT file_path, checksum FROM blueprints "
		"WHERE app_identity = ? AND bp_name = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *path = (const char *)sqlite3_column_text(stmt, 0);
		const char *cs = (const char *)sqlite3_column_text(stmt, 1);
		if (path && path_out) { strncpy(path_out, path, path_cap - 1); path_out[path_cap - 1] = '\0'; }
		if (cs && checksum_out) { strncpy(checksum_out, cs, checksum_cap - 1); checksum_out[checksum_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_blueprint_save(facade_store_t *s, const char *app_identity,
                         const char *bp_name, const char *text,
                         const char *bp_dir, const char *face) {
	char dir[512];
	snprintf(dir, sizeof(dir), "%s/%s/blueprints", bp_dir, app_identity);
	mkdir_p(dir);

	char path[512];
	snprintf(path, sizeof(path), "%s/%s.face", dir, bp_name);

	FILE *f = fopen(path, "r");
	if (f) {
		fclose(f);
		log_info("store: blueprint %s exists, not overwriting", path);
	} else {
		f = fopen(path, "w");
		if (!f) return -1;
		fputs(text, f);
		fclose(f);
	}

	char *checksum = sha256_hex(text, strlen(text));
	int rc = store_blueprint_add(s, app_identity, bp_name, path, checksum, face);
	free(checksum);
	return rc;
}

/* --- Foreach --- */

struct bp_ctx { bp_foreach_fn fn; void *ud; };
static int bp_cb(void *arg, int argc, char **argv, char **col) {
	(void)arg; (void)argc; (void)col;
	struct bp_ctx *ctx = arg;
	ctx->fn(argv[0], argv[1], argv[2], ctx->ud);
	return 0;
}

void store_blueprint_foreach(facade_store_t *s, bp_foreach_fn fn, void *ud) {
	struct bp_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(store_db(s), "SELECT app_identity, bp_name, file_path FROM blueprints",
	             bp_cb, &ctx, &err);
	if (err) { log_error("store: blueprint_foreach: %s", err); sqlite3_free(err); }
}
