/* font.c */
/* Font type assignments */

#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sqlite3.h>

/* --- Schema --- */

void schema_font(sqlite3 *db) {
	store_exec(db,
		"CREATE TABLE IF NOT EXISTS font_types ("
		"  facade TEXT,"
		"  theme TEXT,"
		"  app TEXT,"
		"  type TEXT NOT NULL,"
		"  font_path TEXT NOT NULL,"
		"  font_name TEXT,"
		"  PRIMARY KEY (facade, theme, app, type)"
		")");
}

/* --- CRUD --- */

int store_font_set(masque_store_t *s, const char *facade,
                   const char *theme, const char *app,
                   const char *type, const char *font_path,
                   const char *font_name) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT OR REPLACE INTO font_types "
		"(facade, theme, app, type, font_path, font_name) "
		"VALUES (?, ?, ?, ?, ?, ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, facade, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, theme, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, app, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, type, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 5, font_path, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 6, font_name, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_font_get(masque_store_t *s, const char *type,
                   char *path_out, int path_cap,
                   char *name_out, int name_cap) {
	sqlite3_stmt *stmt;
	/* Global default: facade=NULL, theme=NULL, app=NULL */
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT font_path, font_name FROM font_types "
		"WHERE facade IS NULL AND theme IS NULL AND app IS NULL "
		"AND type = ? LIMIT 1",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, type, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *p = (const char *)sqlite3_column_text(stmt, 0);
		const char *n = (const char *)sqlite3_column_text(stmt, 1);
		if (p && path_out) { strncpy(path_out, p, path_cap - 1); path_out[path_cap - 1] = '\0'; }
		if (n && name_out) { strncpy(name_out, n, name_cap - 1); name_out[name_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_font_remove(masque_store_t *s, const char *type) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"DELETE FROM font_types "
		"WHERE facade IS NULL AND theme IS NULL AND app IS NULL "
		"AND type = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, type, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_font_get_all(masque_store_t *s, char *buf, int buf_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT type, font_path, font_name FROM font_types "
		"WHERE facade IS NULL AND theme IS NULL AND app IS NULL",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;

	int pos = 0;
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *type = (const char *)sqlite3_column_text(stmt, 0);
		const char *path = (const char *)sqlite3_column_text(stmt, 1);
		const char *name = (const char *)sqlite3_column_text(stmt, 2);
		int w = snprintf(buf + pos, buf_cap - pos, "%s|%s|%s,",
		                 type ? type : "", path ? path : "", name ? name : "");
		if (w > 0 && pos + w < buf_cap) pos += w;
	}
	sqlite3_finalize(stmt);
	if (pos > 0) buf[--pos] = '\0';
	return pos;
}

void store_font_foreach(masque_store_t *s, font_foreach_fn fn, void *ud) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT type, font_path, font_name FROM font_types "
		"WHERE facade IS NULL AND theme IS NULL AND app IS NULL",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return;

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *type = (const char *)sqlite3_column_text(stmt, 0);
		const char *path = (const char *)sqlite3_column_text(stmt, 1);
		const char *name = (const char *)sqlite3_column_text(stmt, 2);
		fn(type, path, name, ud);
	}
	sqlite3_finalize(stmt);
}
