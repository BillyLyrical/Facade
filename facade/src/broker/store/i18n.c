/* i18n.c */
/* I18n + translations + languages */

#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sqlite3.h>

/* --- Schema --- */

void schema_i18n(sqlite3 *db) {
	store_exec(db,
		"CREATE TABLE IF NOT EXISTS translations ("
		"  source_lang TEXT NOT NULL,"
		"  target_lang TEXT NOT NULL,"
		"  source_string TEXT NOT NULL,"
		"  target_string TEXT NOT NULL,"
		"  is_global INTEGER DEFAULT 0,"
		"  PRIMARY KEY (source_lang, target_lang, source_string)"
		")");

	store_exec(db,
		"CREATE TABLE IF NOT EXISTS i18n ("
		"  symbol TEXT NOT NULL,"
		"  language TEXT NOT NULL,"
		"  output_string TEXT NOT NULL,"
		"  app_identity TEXT,"
		"  override_level INT DEFAULT 0,"
		"  PRIMARY KEY (symbol, language, app_identity, override_level)"
		")");

	/* Migrate old i18n table: add app_identity and override_level columns,
	 * and fix PRIMARY KEY if it doesn't include override_level */
	{
		sqlite3_stmt *chk;
		int has_old = 0;
		if (sqlite3_prepare_v2(db,
			"PRAGMA table_info(i18n)", -1, &chk, NULL) == SQLITE_OK) {
			int col_count = 0;
			while (sqlite3_step(chk) == SQLITE_ROW) {
				const char *col = (const char *)sqlite3_column_text(chk, 1);
				col_count++;
				if (col && strcmp(col, "app_identity") == 0) has_old = 1;
			}
			sqlite3_finalize(chk);
			/* If table has 5 columns, PK doesn't include override_level */
			if (has_old && col_count <= 5) has_old = 2;
			/* If table has < 5 columns, missing app_identity entirely */
			if (!has_old && col_count < 5) has_old = 3;
		}
		if (has_old) {
			store_exec(db, "DROP VIEW IF EXISTS i18n_resolved");
			store_exec(db,
				"CREATE TABLE IF NOT EXISTS _i18n_new ("
				"  symbol TEXT NOT NULL,"
				"  language TEXT NOT NULL,"
				"  output_string TEXT NOT NULL,"
				"  app_identity TEXT,"
				"  override_level INT DEFAULT 0,"
				"  PRIMARY KEY (symbol, language, app_identity, override_level)"
				")");
			if (has_old == 3) {
				/* Old table has no app_identity/override_level — add defaults */
				store_exec(db,
					"INSERT OR REPLACE INTO _i18n_new "
					"(symbol, language, output_string, app_identity, override_level) "
					"SELECT symbol, language, output_string, NULL, 0 FROM i18n");
			} else {
				store_exec(db,
					"INSERT OR REPLACE INTO _i18n_new "
					"(symbol, language, output_string, app_identity, override_level) "
					"SELECT symbol, language, output_string, "
					"  COALESCE(app_identity, NULL), "
					"  COALESCE(override_level, 0) FROM i18n");
			}
			store_exec(db, "DROP TABLE i18n");
			store_exec(db, "ALTER TABLE _i18n_new RENAME TO i18n");
		}
	}

	/* Create i18n_resolved VIEW: picks highest override_level per scope.
	 * Join uses IS (not =) so app_identity NULL rows match — SQL NULL=NULL
	 * is never true, which silently dropped every unscoped pack row. */
	store_exec(db, "DROP VIEW IF EXISTS i18n_resolved");
	store_exec(db,
		"CREATE VIEW IF NOT EXISTS i18n_resolved AS "
		"SELECT i.symbol, i.language, i.output_string, i.app_identity "
		"FROM i18n i "
		"INNER JOIN ("
		"  SELECT symbol, language, app_identity, MAX(override_level) as lvl "
		"  FROM i18n "
		"  GROUP BY symbol, language, app_identity"
		") best ON i.symbol = best.symbol "
		"      AND i.language = best.language "
		"      AND i.app_identity IS best.app_identity "
		"      AND i.override_level = best.lvl");
}

/* --- I18n CRUD --- */

int store_i18n_add(facade_store_t *s, const char *symbol,
                   const char *lang, const char *output) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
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

int store_i18n_get(facade_store_t *s, const char *symbol,
                   const char *lang, char *output_out, int output_cap) {
	/* Global scope only, via resolved view so level-3 overrides beat
	 * pack rows. Raw table scan returned an arbitrary level. */
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT output_string FROM i18n_resolved "
		"WHERE symbol = ? AND language = ? AND app_identity IS NULL "
		"LIMIT 1",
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

int store_i18n_add_scoped(facade_store_t *s, const char *symbol,
                          const char *lang, const char *output,
                          const char *app_identity, int override_level) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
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

int store_i18n_get_scoped(facade_store_t *s, const char *symbol,
                          const char *lang, const char *app_identity,
                          char *output_out, int output_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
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

/* Layer 4: interactive override at level 3. Same table/view as file
 * imports — i18n_resolved picks MAX(override_level) per scope, so 3
 * beats pack(0) / global my_very_own(1) / app my_very_own(2). Import
 * never writes level 3, so reimport cannot clobber these rows. */
int store_i18n_set_override(facade_store_t *s, const char *symbol,
                            const char *lang, const char *output,
                            const char *app_identity) {
	if (!s || !symbol || !lang || !output) return -1;
	/* Empty output = clear (caller may pass "" as a convenience). */
	if (!output[0])
		return store_i18n_clear_override(s, symbol, lang, app_identity);
	return store_i18n_add_scoped(s, symbol, lang, output, app_identity, 3);
}

int store_i18n_clear_override(facade_store_t *s, const char *symbol,
                              const char *lang, const char *app_identity) {
	if (!s || !symbol || !lang) return -1;
	sqlite3_stmt *stmt;
	int rc;
	if (app_identity && app_identity[0]) {
		rc = sqlite3_prepare_v2(store_db(s),
			"DELETE FROM i18n WHERE symbol = ? AND language = ? "
			"AND app_identity = ? AND override_level = 3",
			-1, &stmt, NULL);
	} else {
		rc = sqlite3_prepare_v2(store_db(s),
			"DELETE FROM i18n WHERE symbol = ? AND language = ? "
			"AND app_identity IS NULL AND override_level = 3",
			-1, &stmt, NULL);
	}
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, symbol, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, lang, -1, SQLITE_STATIC);
	if (app_identity && app_identity[0])
		sqlite3_bind_text(stmt, 3, app_identity, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_i18n_import_file(facade_store_t *s, const char *path,
                           const char *app_identity, int override_level) {
	FILE *f = fopen(path, "r");
	if (!f) return -1;

	char line[2048];
	char section[64] = "";
	int count = 0;

	while (fgets(line, sizeof(line), f)) {
		char *ln = line;
		while (*ln && (*ln == ' ' || *ln == '\t')) ln++;
		if (*ln == '\0' || *ln == '#') continue;

		if (*ln == '[') {
			char *end = strchr(ln, ']');
			if (end) {
				*end = '\0';
				strncpy(section, ln + 1, sizeof(section) - 1);
			}
			continue;
		}

		if (!section[0]) continue;

		char *eq = strchr(ln, '=');
		if (!eq) continue;

		*eq = '\0';
		char *key = ln;
		char *val = eq + 1;

		char *kend = key + strlen(key);
		while (kend > key && (*(kend-1) == ' ' || *(kend-1) == '\t' || *(kend-1) == '\n'))
			*(--kend) = '\0';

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

/* --- Translations --- */

int store_translation_add(facade_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src, const char *dst) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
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

int store_translation_get(facade_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src,
                          char *dst_out, int dst_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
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

/* --- Foreach callbacks --- */

struct lang_ctx { language_foreach_fn fn; void *ud; };
static int lang_cb(void *arg, int argc, char **argv, char **col) {
	(void)argc; (void)col;
	struct lang_ctx *ctx = arg;
	if (argv[0] && argv[0][0])
		ctx->fn(argv[0], ctx->ud);
	return 0;
}

void store_language_foreach(facade_store_t *s, language_foreach_fn fn, void *ud) {
	struct lang_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(store_db(s),
		"SELECT DISTINCT language FROM i18n "
		"UNION "
		"SELECT DISTINCT source_lang FROM translations "
		"UNION "
		"SELECT DISTINCT target_lang FROM translations "
		"ORDER BY 1",
		lang_cb, &ctx, &err);
	if (err) { log_error("store: language_foreach: %s", err); sqlite3_free(err); }
}

struct i18n_ctx { i18n_foreach_fn fn; void *ud; };

void store_i18n_foreach_lang(facade_store_t *s, const char *lang,
                             const char *app_identity, i18n_foreach_fn fn, void *ud) {
	if (!lang || !fn) return;
	sqlite3_stmt *stmt;
	int rc;
	if (app_identity) {
		rc = sqlite3_prepare_v2(store_db(s),
			"SELECT symbol, output_string FROM i18n_resolved "
			"WHERE language = ? AND app_identity = ? "
			"ORDER BY symbol",
			-1, &stmt, NULL);
	} else {
		rc = sqlite3_prepare_v2(store_db(s),
			"SELECT symbol, output_string FROM i18n_resolved "
			"WHERE language = ? AND app_identity IS NULL "
			"ORDER BY symbol",
			-1, &stmt, NULL);
	}
	if (rc != SQLITE_OK) return;
	sqlite3_bind_text(stmt, 1, lang, -1, SQLITE_STATIC);
	if (app_identity)
		sqlite3_bind_text(stmt, 2, app_identity, -1, SQLITE_STATIC);
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *sym = (const char *)sqlite3_column_text(stmt, 0);
		const char *out = (const char *)sqlite3_column_text(stmt, 1);
		if (sym && out)
			fn(sym, out, ud);
	}
	sqlite3_finalize(stmt);
}

struct trans_ctx { translation_foreach_fn fn; void *ud; };
static int trans_cb(void *arg, int argc, char **argv, char **col) {
	(void)argc; (void)col;
	struct trans_ctx *ctx = arg;
	ctx->fn(argv[0], argv[1], argv[2], argv[3], ctx->ud);
	return 0;
}

void store_translation_foreach(facade_store_t *s, translation_foreach_fn fn, void *ud) {
	struct trans_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(store_db(s),
		"SELECT source_lang, target_lang, source_string, target_string "
		"FROM translations ORDER BY target_lang, source_lang",
		trans_cb, &ctx, &err);
	if (err) { log_error("store: translation_foreach: %s", err); sqlite3_free(err); }
}
