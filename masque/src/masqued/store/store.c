/* store.c */
/* SQLite store for masqued */

#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "../../log.h"
#include "../../sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sqlite3.h>

/* Create directory recursively (like mkdir -p) */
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

struct masque_store {
	sqlite3 *db;
	char *db_path;
};

static int exec_sql(sqlite3 *db, const char *sql) {
	char *err = NULL;
	int rc = sqlite3_exec(db, sql, NULL, NULL, &err);
	if (rc != SQLITE_OK) {
		log_error("sql error: %s", err ? err : "unknown");
		sqlite3_free(err);
	}
	return rc;
}

masque_store_t *store_open(const char *db_path) {
	masque_store_t *s = calloc(1, sizeof(*s));
	if (!s) return NULL;

	int rc = sqlite3_open(db_path, &s->db);
	if (rc != SQLITE_OK) {
		log_error("sqlite3_open failed: %s", sqlite3_errmsg(s->db));
		free(s);
		return NULL;
	}
	s->db_path = strdup(db_path);

	exec_sql(s->db, "PRAGMA journal_mode=WAL");
	exec_sql(s->db, "PRAGMA foreign_keys=ON");

	/* Blueprints: new schema with app_identity + checksum */
	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS _blueprints_new ("
		"  app_identity TEXT NOT NULL,"
		"  bp_name TEXT NOT NULL,"
		"  file_path TEXT NOT NULL,"
		"  checksum TEXT,"
		"  facade TEXT,"
		"  created_at TEXT DEFAULT (datetime('now')),"
		"  updated_at TEXT DEFAULT (datetime('now')),"
		"  PRIMARY KEY (app_identity, bp_name)"
		")");
	{
		sqlite3_stmt *chk;
		int has_old = 0;
		if (sqlite3_prepare_v2(s->db,
			"SELECT name FROM sqlite_master "
			"WHERE type='table' AND name='blueprints'", -1, &chk, NULL) == SQLITE_OK) {
			if (sqlite3_step(chk) == SQLITE_ROW) has_old = 1;
			sqlite3_finalize(chk);
		}
		if (has_old) {
			/* Check if old table has the old schema (logic_name column) */
			sqlite3_stmt *col;
			int has_logic_name = 0;
			if (sqlite3_prepare_v2(s->db,
				"PRAGMA table_info(blueprints)", -1, &col, NULL) == SQLITE_OK) {
				while (sqlite3_step(col) == SQLITE_ROW) {
					const char *cname = (const char *)sqlite3_column_text(col, 1);
					if (cname && strcmp(cname, "logic_name") == 0) has_logic_name = 1;
				}
				sqlite3_finalize(col);
			}
			if (has_logic_name) {
				/* Old schema: migrate data — logic_name becomes app_identity, path becomes file_path */
				exec_sql(s->db,
					"INSERT OR REPLACE INTO _blueprints_new "
					"(app_identity, bp_name, file_path, created_at) "
					"SELECT logic_name, name, path, created_at FROM blueprints");
				exec_sql(s->db, "DROP TABLE blueprints");
			} else {
				exec_sql(s->db, "DROP TABLE blueprints");
			}
		}
		exec_sql(s->db, "ALTER TABLE _blueprints_new RENAME TO blueprints");
	}

	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS facades ("
		"  id TEXT PRIMARY KEY,"
		"  path TEXT NOT NULL,"
		"  name TEXT,"
		"  capabilities_widget BLOB,"
		"  capabilities_props BLOB,"
		"  is_default INTEGER DEFAULT 0,"
		"  created_at TEXT DEFAULT (datetime('now'))"
		")");

	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS logic_registrations ("
		"  logic_name TEXT PRIMARY KEY,"
		"  blueprint_name TEXT,"
		"  blueprint_path TEXT,"
		"  facade_id TEXT,"
		"  auto_launch INTEGER DEFAULT 0,"
		"  created_at TEXT DEFAULT (datetime('now'))"
		")");

	/* user_prefs: migrate from (facade_id,language) to (facade_id,key,value) */
	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS _prefs_new ("
		"  facade_id TEXT NOT NULL,"
		"  key TEXT NOT NULL,"
		"  value TEXT NOT NULL,"
		"  PRIMARY KEY (facade_id, key)"
		")");
	{
		sqlite3_stmt *chk;
		int has_old = 0;
		if (sqlite3_prepare_v2(s->db,
			"SELECT name FROM sqlite_master "
			"WHERE type='table' AND name='user_prefs'", -1, &chk, NULL) == SQLITE_OK) {
			if (sqlite3_step(chk) == SQLITE_ROW) has_old = 1;
			sqlite3_finalize(chk);
		}
		if (has_old) {
			sqlite3_stmt *mig;
			if (sqlite3_prepare_v2(s->db,
				"SELECT facade_id, language FROM user_prefs", -1, &mig, NULL) == SQLITE_OK) {
				while (sqlite3_step(mig) == SQLITE_ROW) {
					const char *fac = (const char *)sqlite3_column_text(mig, 0);
					const char *lang = (const char *)sqlite3_column_text(mig, 1);
					if (fac && lang) {
						sqlite3_stmt *ins;
						if (sqlite3_prepare_v2(s->db,
							"INSERT OR REPLACE INTO _prefs_new "
							"(facade_id, key, value) VALUES (?, 'language', ?)",
							-1, &ins, NULL) == SQLITE_OK) {
							sqlite3_bind_text(ins, 1, fac, -1, SQLITE_STATIC);
							sqlite3_bind_text(ins, 2, lang, -1, SQLITE_STATIC);
							sqlite3_step(ins);
							sqlite3_finalize(ins);
						}
					}
				}
				sqlite3_finalize(mig);
			}
			exec_sql(s->db, "DROP TABLE user_prefs");
		}
		exec_sql(s->db, "ALTER TABLE _prefs_new RENAME TO user_prefs");
	}

	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS translations ("
		"  source_lang TEXT NOT NULL,"
		"  target_lang TEXT NOT NULL,"
		"  source_string TEXT NOT NULL,"
		"  target_string TEXT NOT NULL,"
		"  is_global INTEGER DEFAULT 0,"
		"  PRIMARY KEY (source_lang, target_lang, source_string)"
		")");

	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS i18n ("
		"  symbol TEXT NOT NULL,"
		"  language TEXT NOT NULL,"
		"  output_string TEXT NOT NULL,"
		"  app_identity TEXT,"
		"  override_level INT DEFAULT 0,"
		"  PRIMARY KEY (symbol, language, app_identity)"
		")");

	/* Migrate old i18n table: add app_identity and override_level columns */
	{
		sqlite3_stmt *chk;
		int has_old = 0;
		if (sqlite3_prepare_v2(s->db,
			"PRAGMA table_info(i18n)", -1, &chk, NULL) == SQLITE_OK) {
			while (sqlite3_step(chk) == SQLITE_ROW) {
				const char *col = (const char *)sqlite3_column_text(chk, 1);
				if (col && strcmp(col, "app_identity") == 0) has_old = 1;
			}
			sqlite3_finalize(chk);
		}
		/* If has_old is still 0, the column doesn't exist — need migration */
		if (!has_old) {
			exec_sql(s->db, "ALTER TABLE i18n ADD COLUMN app_identity TEXT");
			exec_sql(s->db, "ALTER TABLE i18n ADD COLUMN override_level INT DEFAULT 0");
			/* Rebuild primary key by recreating the table */
			exec_sql(s->db,
				"CREATE TABLE IF NOT EXISTS _i18n_new ("
				"  symbol TEXT NOT NULL,"
				"  language TEXT NOT NULL,"
				"  output_string TEXT NOT NULL,"
				"  app_identity TEXT,"
				"  override_level INT DEFAULT 0,"
				"  PRIMARY KEY (symbol, language, app_identity)"
				")");
			exec_sql(s->db,
				"INSERT OR REPLACE INTO _i18n_new "
				"(symbol, language, output_string, app_identity, override_level) "
				"SELECT symbol, language, output_string, NULL, 0 FROM i18n");
			exec_sql(s->db, "DROP TABLE i18n");
			exec_sql(s->db, "ALTER TABLE _i18n_new RENAME TO i18n");
		}
	}

	/* Create i18n_resolved VIEW: picks highest override_level per scope */
	exec_sql(s->db,
		"CREATE VIEW IF NOT EXISTS i18n_resolved AS "
		"SELECT i.symbol, i.language, i.output_string, i.app_identity "
		"FROM i18n i "
		"INNER JOIN ("
		"  SELECT symbol, language, app_identity, MAX(override_level) as lvl "
		"  FROM i18n "
		"  GROUP BY symbol, language, app_identity"
		") best ON i.symbol = best.symbol "
		"      AND i.language = best.language "
		"      AND i.app_identity = best.app_identity "
		"      AND i.override_level = best.lvl");

	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS surfaces ("
		"  surface_id INTEGER PRIMARY KEY,"
		"  facade_id TEXT NOT NULL,"
		"  logic_pid INTEGER,"
		"  logic_name TEXT,"
		"  blueprint_name TEXT,"
		"  created_at TEXT DEFAULT (datetime('now'))"
		")");

	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS style_prefs ("
		"  facade_id TEXT NOT NULL,"
		"  app_identity TEXT,"
		"  stylesheet_path TEXT NOT NULL,"
		"  PRIMARY KEY (facade_id, app_identity)"
		")");

	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS broker_config ("
		"  key TEXT PRIMARY KEY,"
		"  value TEXT NOT NULL"
		")");

	/* Cache entries: maps source file → cache file with checksum for invalidation */
	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS cache_entries ("
		"  app_identity TEXT NOT NULL,"
		"  source_path TEXT NOT NULL,"
		"  source_checksum TEXT NOT NULL,"
		"  cache_path TEXT NOT NULL,"
		"  cache_type TEXT NOT NULL,"
		"  created_at TEXT DEFAULT (datetime('now')),"
		"  PRIMARY KEY (app_identity, source_path)"
		")");

	exec_sql(s->db,
		"CREATE TABLE IF NOT EXISTS recent_apps ("
		"  id INTEGER PRIMARY KEY AUTOINCREMENT,"
		"  logic_name TEXT NOT NULL,"
		"  blueprint_name TEXT,"
		"  facade_id TEXT,"
		"  last_used TEXT DEFAULT (datetime('now')),"
		"  use_count INTEGER DEFAULT 1"
		")");

	log_info("store: opened %s", db_path);
	return s;
}

void store_close(masque_store_t *s) {
	if (!s) return;
	sqlite3_close(s->db);
	free(s->db_path);
	free(s);
}

/* --- Blueprints --- */

int store_blueprint_add(masque_store_t *s, const char *app_identity,
                        const char *bp_name, const char *file_path,
                        const char *checksum, const char *facade) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO blueprints "
		"(app_identity, bp_name, file_path, checksum, facade, updated_at) "
		"VALUES (?, ?, ?, ?, ?, datetime('now'))", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, file_path, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, checksum, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 5, facade, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_blueprint_remove(masque_store_t *s, const char *app_identity,
                           const char *bp_name) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"DELETE FROM blueprints WHERE app_identity = ? AND bp_name = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_blueprint_count(masque_store_t *s) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db, "SELECT COUNT(*) FROM blueprints", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	int count = -1;
	if (sqlite3_step(stmt) == SQLITE_ROW)
		count = sqlite3_column_int(stmt, 0);
	sqlite3_finalize(stmt);
	return count;
}

int store_blueprint_get(masque_store_t *s, const char *app_identity,
                        const char *bp_name, char *path_out, int path_cap,
                        char *checksum_out, int checksum_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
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

int store_blueprint_save(masque_store_t *s, const char *app_identity,
                         const char *bp_name, const char *text,
                         const char *bp_dir, const char *facade) {
	char dir[512];
	snprintf(dir, sizeof(dir), "%s/%s/blueprints", bp_dir, app_identity);

	/* Create directory if it doesn't exist */
	mkdir_p(dir);

	char path[512];
	snprintf(path, sizeof(path), "%s/%s.masque", dir, bp_name);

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

	/* Compute checksum of the text */
	char *checksum = sha256_hex(text, strlen(text));
	int rc = store_blueprint_add(s, app_identity, bp_name, path, checksum, facade);
	free(checksum);
	return rc;
}

/* --- Facades --- */

int store_facade_add(masque_store_t *s, const char *id, const char *path,
                     const char *name, int is_default) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO facades (id, path, name, is_default) "
		"VALUES (?, ?, ?, ?)", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, path, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, name, -1, SQLITE_STATIC);
	sqlite3_bind_int(stmt, 4, is_default);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_facade_remove(masque_store_t *s, const char *id) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"DELETE FROM facades WHERE id = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, id, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_facade_count(masque_store_t *s) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db, "SELECT COUNT(*) FROM facades", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	int count = -1;
	if (sqlite3_step(stmt) == SQLITE_ROW)
		count = sqlite3_column_int(stmt, 0);
	sqlite3_finalize(stmt);
	return count;
}

int store_facade_get_default(masque_store_t *s, char *id_out, int id_cap,
                             char *path_out, int path_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT id, path FROM facades WHERE is_default = 1 LIMIT 1", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *id = (const char *)sqlite3_column_text(stmt, 0);
		const char *path = (const char *)sqlite3_column_text(stmt, 1);
		if (id && id_out) { strncpy(id_out, id, id_cap - 1); id_out[id_cap - 1] = '\0'; }
		if (path && path_out) { strncpy(path_out, path, path_cap - 1); path_out[path_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_facade_get(masque_store_t *s, const char *id, char *path_out, int path_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT path FROM facades WHERE id = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, id, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *path = (const char *)sqlite3_column_text(stmt, 0);
		if (path && path_out) { strncpy(path_out, path, path_cap - 1); path_out[path_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

/* --- Logic registrations --- */

int store_logic_register(masque_store_t *s, const char *logic_name,
                         const char *bp_name, const char *bp_path,
                         const char *facade_id, int auto_launch) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO logic_registrations "
		"(logic_name, blueprint_name, blueprint_path, facade_id, auto_launch) "
		"VALUES (?, ?, ?, ?, ?)", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, logic_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, bp_path, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, facade_id, -1, SQLITE_STATIC);
	sqlite3_bind_int(stmt, 5, auto_launch);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_logic_get(masque_store_t *s, const char *logic_name,
                    char *bp_name_out, int bp_name_cap,
                    char *facade_id_out, int facade_id_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT blueprint_name, facade_id FROM logic_registrations WHERE logic_name = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, logic_name, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *bp = (const char *)sqlite3_column_text(stmt, 0);
		const char *fac = (const char *)sqlite3_column_text(stmt, 1);
		if (bp && bp_name_out) { strncpy(bp_name_out, bp, bp_name_cap - 1); bp_name_out[bp_name_cap - 1] = '\0'; }
		if (fac && facade_id_out) { strncpy(facade_id_out, fac, facade_id_cap - 1); facade_id_out[facade_id_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_logic_remove(masque_store_t *s, const char *logic_name) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"DELETE FROM logic_registrations WHERE logic_name = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, logic_name, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- User preferences --- */

int store_pref_get(masque_store_t *s, const char *facade_id,
                   const char *key, char *val_out, int val_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT value FROM user_prefs WHERE facade_id = ? AND key = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, facade_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, key, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *val = (const char *)sqlite3_column_text(stmt, 0);
		if (val && val_out) { strncpy(val_out, val, val_cap - 1); val_out[val_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_pref_set(masque_store_t *s, const char *facade_id,
                   const char *key, const char *val) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO user_prefs (facade_id, key, value) VALUES (?, ?, ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, facade_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, key, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, val, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- Translations --- */

int store_translation_add(masque_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src, const char *dst) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO translations "
		"(source_lang, target_lang, source_string, target_string) "
		"VALUES (?, ?, ?, ?)", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, src_lang, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, dst_lang, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, src, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, dst, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_translation_get(masque_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src,
                          char *dst_out, int dst_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT target_string FROM translations "
		"WHERE source_lang = ? AND target_lang = ? AND source_string = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, src_lang, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, dst_lang, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, src, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *val = (const char *)sqlite3_column_text(stmt, 0);
		if (val && dst_out) { strncpy(dst_out, val, dst_cap - 1); dst_out[dst_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

/* --- I18n symbols --- */

int store_i18n_add(masque_store_t *s, const char *symbol,
                   const char *lang, const char *output) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO i18n (symbol, language, output_string) "
		"VALUES (?, ?, ?)", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, symbol, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, lang, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, output, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_i18n_get(masque_store_t *s, const char *symbol,
                   const char *lang, char *output_out, int output_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT output_string FROM i18n WHERE symbol = ? AND language = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, symbol, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, lang, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *val = (const char *)sqlite3_column_text(stmt, 0);
		if (val && output_out) { strncpy(output_out, val, output_cap - 1); output_out[output_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_i18n_add_scoped(masque_store_t *s, const char *symbol,
                          const char *lang, const char *output,
                          const char *app_identity, int override_level) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO i18n "
		"(symbol, language, output_string, app_identity, override_level) "
		"VALUES (?, ?, ?, ?, ?)", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, symbol, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, lang, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, output, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_int(stmt, 5, override_level);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_i18n_get_scoped(masque_store_t *s, const char *symbol,
                          const char *lang, const char *app_identity,
                          char *output_out, int output_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT output_string FROM i18n_resolved "
		"WHERE symbol = ? AND language = ? "
		"AND (app_identity = ? OR app_identity IS NULL) "
		"ORDER BY app_identity DESC NULLS LAST "
		"LIMIT 1", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, symbol, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, lang, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, app_identity, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *val = (const char *)sqlite3_column_text(stmt, 0);
		if (val && output_out) { strncpy(output_out, val, output_cap - 1); output_out[output_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_i18n_import_file(masque_store_t *s, const char *path,
                           const char *app_identity, int override_level) {
	FILE *f = fopen(path, "r");
	if (!f) return -1;

	char line[2048];
	char section[64] = "";
	int count = 0;

	while (fgets(line, sizeof(line), f)) {
		/* Trim leading whitespace */
		char *ln = line;
		while (*ln && (*ln == ' ' || *ln == '\t')) ln++;
		if (*ln == '\0' || *ln == '#') continue;

		/* Section header [lang] */
		if (*ln == '[') {
			char *end = strchr(ln, ']');
			if (end) {
				*end = '\0';
				strncpy(section, ln + 1, sizeof(section) - 1);
			}
			continue;
		}

		/* Skip if no section */
		if (!section[0]) continue;

		/* key = value */
		char *eq = strchr(ln, '=');
		if (!eq) continue;

		*eq = '\0';
		char *key = ln;
		char *val = eq + 1;

		/* Trim key */
		char *kend = key + strlen(key);
		while (kend > key && (*(kend-1) == ' ' || *(kend-1) == '\t' || *(kend-1) == '\n'))
			*(--kend) = '\0';

		/* Trim value */
		while (*val == ' ' || *val == '\t') val++;
		char *vend = val + strlen(val);
		while (vend > val && (*(vend-1) == ' ' || *(vend-1) == '\t' || *(vend-1) == '\n'))
			*(--vend) = '\0';

		if (key[0] && val[0]) {
			store_i18n_add_scoped(s, key, section, val, app_identity, override_level);
			count++;
		}
	}

	fclose(f);
	log_info("i18n: imported %d entries from %s (identity=%s, level=%d)",
	         count, path, app_identity ? app_identity : "global", override_level);
	return count;
}

/* --- Config (broker_config) --- */

int store_config_get(masque_store_t *s, const char *key, char *val_out, int val_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT value FROM broker_config WHERE key = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, key, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *val = (const char *)sqlite3_column_text(stmt, 0);
		if (val && val_out) { strncpy(val_out, val, val_cap - 1); val_out[val_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_config_set(masque_store_t *s, const char *key, const char *val) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO broker_config (key, value) VALUES (?, ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, key, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, val, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- Recent apps --- */

int store_recent_add(masque_store_t *s, const char *logic_name,
                     const char *bp_name, const char *facade_id) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT INTO recent_apps (logic_name, blueprint_name, facade_id) "
		"VALUES (?, ?, ?)", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, logic_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, facade_id, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_recent_list(masque_store_t *s, char *buf, int buf_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT logic_name, blueprint_name, facade_id FROM recent_apps "
		"ORDER BY last_used DESC LIMIT 20", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;

	int pos = 0;
	buf[0] = '\0';
	while (sqlite3_step(stmt) == SQLITE_ROW && pos < buf_cap - 1) {
		const char *logic = (const char *)sqlite3_column_text(stmt, 0);
		const char *bp = (const char *)sqlite3_column_text(stmt, 1);
		const char *fac = (const char *)sqlite3_column_text(stmt, 2);
		int n = snprintf(buf + pos, buf_cap - pos, "%s %s %s\n",
		                 logic ? logic : "-", bp ? bp : "-", fac ? fac : "-");
		if (n > 0) pos += n;
	}
	sqlite3_finalize(stmt);
	return pos;
}

/* --- Iteration (admin queries) --- */

struct bp_ctx { bp_foreach_fn fn; void *ud; };
static int bp_cb(void *arg, int argc, char **argv, char **col) {
	(void)arg; (void)argc; (void)col;
	struct bp_ctx *ctx = arg;
	ctx->fn(argv[0], argv[1], argv[2], ctx->ud);
	return 0;
}

void store_blueprint_foreach(masque_store_t *s, bp_foreach_fn fn, void *ud) {
	struct bp_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(s->db, "SELECT app_identity, bp_name, file_path FROM blueprints",
	             bp_cb, &ctx, &err);
	if (err) { log_error("store: blueprint_foreach: %s", err); sqlite3_free(err); }
}

struct facade_ctx { facade_foreach_fn fn; void *ud; };
static int facade_cb(void *arg, int argc, char **argv, char **col) {
	(void)arg; (void)argc; (void)col;
	struct facade_ctx *ctx = arg;
	int is_default = argv[3] ? atoi(argv[3]) : 0;
	ctx->fn(argv[0], argv[1], argv[2], is_default, ctx->ud);
	return 0;
}

void store_facade_foreach(masque_store_t *s, facade_foreach_fn fn, void *ud) {
	struct facade_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(s->db, "SELECT id, path, name, is_default FROM facades",
	             facade_cb, &ctx, &err);
	if (err) { log_error("store: facade_foreach: %s", err); sqlite3_free(err); }
}

struct logic_ctx { logic_foreach_fn fn; void *ud; };
static int logic_cb(void *arg, int argc, char **argv, char **col) {
	(void)arg; (void)argc; (void)col;
	struct logic_ctx *ctx = arg;
	int auto_launch = argv[3] ? atoi(argv[3]) : 0;
	ctx->fn(argv[0], argv[1], argv[2], auto_launch, ctx->ud);
	return 0;
}

void store_logic_foreach(masque_store_t *s, logic_foreach_fn fn, void *ud) {
	struct logic_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(s->db,
		"SELECT logic_name, blueprint_name, facade_id, auto_launch "
		"FROM logic_registrations",
		logic_cb, &ctx, &err);
	if (err) { log_error("store: logic_foreach: %s", err); sqlite3_free(err); }
}

void store_pref_foreach(masque_store_t *s, const char *facade_id,
                        pref_foreach_fn fn, void *ud) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT key, value FROM user_prefs WHERE facade_id = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) {
		log_error("store: pref_foreach prepare failed");
		return;
	}
	sqlite3_bind_text(stmt, 1, facade_id, -1, SQLITE_STATIC);
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *key = (const char *)sqlite3_column_text(stmt, 0);
		const char *val = (const char *)sqlite3_column_text(stmt, 1);
		fn(key, val, ud);
	}
	sqlite3_finalize(stmt);
}

int store_facade_set_default(masque_store_t *s, const char *id) {
	exec_sql(s->db, "UPDATE facades SET is_default = 0 WHERE is_default = 1");
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"UPDATE facades SET is_default = 1 WHERE id = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, id, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- Style preferences --- */

int store_style_set(masque_store_t *s, const char *facade_id,
                    const char *app_identity, const char *stylesheet_path) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO style_prefs "
		"(facade_id, app_identity, stylesheet_path) VALUES (?, ?, ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, facade_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, stylesheet_path, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_style_get(masque_store_t *s, const char *facade_id,
                    const char *app_identity, char *path_out, int path_cap) {
	sqlite3_stmt *stmt;
	/* Try app-specific first, then global (NULL identity) */
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT stylesheet_path FROM style_prefs "
		"WHERE facade_id = ? AND (app_identity = ? OR app_identity IS NULL) "
		"ORDER BY app_identity DESC NULLS LAST LIMIT 1",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, facade_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, app_identity, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *path = (const char *)sqlite3_column_text(stmt, 0);
		if (path && path_out) { strncpy(path_out, path, path_cap - 1); path_out[path_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_style_remove(masque_store_t *s, const char *facade_id,
                       const char *app_identity) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"DELETE FROM style_prefs WHERE facade_id = ? AND app_identity = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, facade_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, app_identity, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- Languages --- */

struct lang_ctx { language_foreach_fn fn; void *ud; };
static int lang_cb(void *arg, int argc, char **argv, char **col) {
	(void)argc; (void)col;
	struct lang_ctx *ctx = arg;
	if (argv[0] && argv[0][0])
		ctx->fn(argv[0], ctx->ud);
	return 0;
}

void store_language_foreach(masque_store_t *s, language_foreach_fn fn, void *ud) {
	struct lang_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(s->db,
		"SELECT DISTINCT language FROM i18n "
		"UNION "
		"SELECT DISTINCT source_lang FROM translations "
		"UNION "
		"SELECT DISTINCT target_lang FROM translations "
		"ORDER BY 1",
		lang_cb, &ctx, &err);
	if (err) { log_error("store: language_foreach: %s", err); sqlite3_free(err); }
}

/* --- Translations iteration --- */

struct trans_ctx { translation_foreach_fn fn; void *ud; };
static int trans_cb(void *arg, int argc, char **argv, char **col) {
	(void)argc; (void)col;
	struct trans_ctx *ctx = arg;
	ctx->fn(argv[0], argv[1], argv[2], argv[3], ctx->ud);
	return 0;
}

void store_translation_foreach(masque_store_t *s, translation_foreach_fn fn, void *ud) {
	struct trans_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(s->db,
		"SELECT source_lang, target_lang, source_string, target_string "
		"FROM translations ORDER BY target_lang, source_lang",
		trans_cb, &ctx, &err);
	if (err) { log_error("store: translation_foreach: %s", err); sqlite3_free(err); }
}

/* --- Cache entries --- */

int store_cache_get(masque_store_t *s, const char *app_identity,
                    const char *source_path, char *cache_path_out, int cap,
                    char *checksum_out, int cs_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"SELECT cache_path, source_checksum FROM cache_entries "
		"WHERE app_identity = ? AND source_path = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, source_path, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *cp = (const char *)sqlite3_column_text(stmt, 0);
		const char *cs = (const char *)sqlite3_column_text(stmt, 1);
		if (cp && cache_path_out) { strncpy(cache_path_out, cp, cap - 1); cache_path_out[cap - 1] = '\0'; }
		if (cs && checksum_out) { strncpy(checksum_out, cs, cs_cap - 1); checksum_out[cs_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_cache_put(masque_store_t *s, const char *app_identity,
                    const char *source_path, const char *source_checksum,
                    const char *cache_path, const char *cache_type) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"INSERT OR REPLACE INTO cache_entries "
		"(app_identity, source_path, source_checksum, cache_path, cache_type, created_at) "
		"VALUES (?, ?, ?, ?, ?, datetime('now'))",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, source_path, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, source_checksum, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, cache_path, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 5, cache_type, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_cache_remove(masque_store_t *s, const char *app_identity,
                       const char *source_path) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(s->db,
		"DELETE FROM cache_entries WHERE app_identity = ? AND source_path = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, source_path, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_cache_clear(masque_store_t *s, const char *app_identity) {
	sqlite3_stmt *stmt;
	int rc;
	if (app_identity) {
		rc = sqlite3_prepare_v2(s->db,
			"SELECT cache_path FROM cache_entries WHERE app_identity = ?",
			-1, &stmt, NULL);
		if (rc == SQLITE_OK) sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	} else {
		rc = sqlite3_prepare_v2(s->db,
			"SELECT cache_path FROM cache_entries", -1, &stmt, NULL);
	}
	if (rc != SQLITE_OK) return -1;

	/* Delete cache files from disk */
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *cp = (const char *)sqlite3_column_text(stmt, 0);
		if (cp) remove(cp);
	}
	sqlite3_finalize(stmt);

	/* Delete DB entries */
	if (app_identity) {
		rc = sqlite3_prepare_v2(s->db,
			"DELETE FROM cache_entries WHERE app_identity = ?",
			-1, &stmt, NULL);
		if (rc == SQLITE_OK) sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	} else {
		rc = sqlite3_prepare_v2(s->db,
			"DELETE FROM cache_entries", -1, &stmt, NULL);
	}
	if (rc != SQLITE_OK) return -1;
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}
