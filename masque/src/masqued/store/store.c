/* store.c */
/* SQLite store — core: open, close, internal accessors */

#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sqlite3.h>

struct masque_store {
	sqlite3 *db;
	char *db_path;
};

sqlite3 *store_db(masque_store_t *s) {
	return s ? s->db : NULL;
}

int store_exec(sqlite3 *db, const char *sql) {
	char *err = NULL;
	int rc = sqlite3_exec(db, sql, NULL, NULL, &err);
	if (rc != SQLITE_OK) {
		log_error("sql error: %s", err ? err : "unknown");
		sqlite3_free(err);
	}
	return rc;
}

/* Domain module schema init (defined in their own .c files) */
void schema_blueprints(sqlite3 *db);
void schema_facades(sqlite3 *db);
void schema_i18n(sqlite3 *db);
void schema_cache(sqlite3 *db);
void schema_font(sqlite3 *db);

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

	store_exec(s->db, "PRAGMA journal_mode=WAL");
	store_exec(s->db, "PRAGMA foreign_keys=ON");

	schema_blueprints(s->db);
	schema_facades(s->db);
	schema_i18n(s->db);
	schema_cache(s->db);
	schema_font(s->db);

	log_info("store: opened %s", db_path);
	return s;
}

void store_close(masque_store_t *s) {
	if (!s) return;
	sqlite3_close(s->db);
	free(s->db_path);
	free(s);
}
