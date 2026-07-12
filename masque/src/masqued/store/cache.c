/* cache.c */
/* Cache entries */

#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sqlite3.h>

/* --- Schema --- */

void schema_cache(sqlite3 *db) {
	store_exec(db,
		"CREATE TABLE IF NOT EXISTS cache_entries ("
		"  app_identity TEXT NOT NULL,"
		"  source_path TEXT NOT NULL,"
		"  source_checksum TEXT NOT NULL,"
		"  cache_path TEXT NOT NULL,"
		"  cache_type TEXT NOT NULL,"
		"  created_at TEXT DEFAULT (datetime('now')),"
		"  PRIMARY KEY (app_identity, source_path)"
		")");
}

/* --- CRUD --- */

int store_cache_get(masque_store_t *s, const char *app_identity,
                    const char *source_path, char *cache_path_out, int cap,
                    char *checksum_out, int cs_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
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
	int rc = sqlite3_prepare_v2(store_db(s),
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
	int rc = sqlite3_prepare_v2(store_db(s),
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
		rc = sqlite3_prepare_v2(store_db(s),
			"SELECT cache_path FROM cache_entries WHERE app_identity = ?",
			-1, &stmt, NULL);
		if (rc == SQLITE_OK) sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	} else {
		rc = sqlite3_prepare_v2(store_db(s),
			"SELECT cache_path FROM cache_entries", -1, &stmt, NULL);
	}
	if (rc != SQLITE_OK) return -1;

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *cp = (const char *)sqlite3_column_text(stmt, 0);
		if (cp) remove(cp);
	}
	sqlite3_finalize(stmt);

	if (app_identity) {
		rc = sqlite3_prepare_v2(store_db(s),
			"DELETE FROM cache_entries WHERE app_identity = ?",
			-1, &stmt, NULL);
		if (rc == SQLITE_OK) sqlite3_bind_text(stmt, 1, app_identity, -1, SQLITE_STATIC);
	} else {
		rc = sqlite3_prepare_v2(store_db(s),
			"DELETE FROM cache_entries", -1, &stmt, NULL);
	}
	if (rc != SQLITE_OK) return -1;
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}
