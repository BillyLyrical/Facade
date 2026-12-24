/* log_policy.c */
/* Debug-level + growth policy, one row per target (logging.md §Level).
 * v1 writes only the 'global' row. The schema carries `target` from day
 * one so per-app/face overrides can land without a migration. */

#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "../../log.h"
#include <string.h>
#include <sqlite3.h>

void schema_log_policy(sqlite3 *db) {
	store_exec(db,
		"CREATE TABLE IF NOT EXISTS log_policy ("
		"  target TEXT PRIMARY KEY,"     /* 'global', later 'app:N' / 'face:N' */
		"  level INTEGER NOT NULL DEFAULT 2,"
		"  rollover TEXT NOT NULL DEFAULT 'off',"  /* 'off' | 'daily' */
		"  retention INTEGER NOT NULL DEFAULT 0,"  /* days; 0 = forever */
		"  created_at TEXT DEFAULT (datetime('now'))"
		")");
}

/* Materialize the global row at startup so the demo is quiet (level 2)
 * with zero configuration. Never overwrites an admin change. */
int store_log_policy_ensure_global(facade_store_t *s, int level) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT OR IGNORE INTO log_policy (target, level) VALUES ('global', ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_int(stmt, 1, level);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* 1=found, 0=absent, -1=error. Rollover string is 'off' or 'daily'. */
int store_log_policy_get(facade_store_t *s, const char *target,
                         int *level, char *rollover, int rollover_cap,
                         int *retention)
{
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT level, rollover, retention FROM log_policy WHERE target = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, target, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		if (level) *level = sqlite3_column_int(stmt, 0);
		const char *r = (const char *)sqlite3_column_text(stmt, 1);
		if (r && rollover && rollover_cap > 0) {
			strncpy(rollover, r, (size_t)rollover_cap - 1);
			rollover[rollover_cap - 1] = '\0';
		}
		if (retention) *retention = sqlite3_column_int(stmt, 2);
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_log_policy_set(facade_store_t *s, const char *target,
                         int level, const char *rollover, int retention)
{
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT OR REPLACE INTO log_policy (target, level, rollover, retention) "
		"VALUES (?, ?, ?, ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, target, -1, SQLITE_STATIC);
	sqlite3_bind_int(stmt, 2, level);
	sqlite3_bind_text(stmt, 3, rollover ? rollover : "off", -1, SQLITE_STATIC);
	sqlite3_bind_int(stmt, 4, retention);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* Clear an override so the next-most-specific row (or global) wins. */
int store_log_policy_delete(facade_store_t *s, const char *target)
{
	if (!target || !target[0] || strcmp(target, "global") == 0) return -1;
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"DELETE FROM log_policy WHERE target = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, target, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

void store_log_policy_foreach(facade_store_t *s, log_policy_foreach_fn fn, void *ud)
{
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT target, level, rollover, retention FROM log_policy "
		"ORDER BY target",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return;
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *target = (const char *)sqlite3_column_text(stmt, 0);
		int level = sqlite3_column_int(stmt, 1);
		const char *roll = (const char *)sqlite3_column_text(stmt, 2);
		int keep = sqlite3_column_int(stmt, 3);
		fn(target ? target : "", level, roll ? roll : "off", keep, ud);
	}
	sqlite3_finalize(stmt);
}

/* face:<type> > app:<identity> > global. Each step is a row lookup;
 * missing row falls through. Always returns 0-5. */
int store_log_policy_resolve(facade_store_t *s, const char *app_identity,
                             const char *face_type)
{
	char target[256];
	int level = 2;

	if (face_type && face_type[0]) {
		snprintf(target, sizeof(target), "face:%s", face_type);
		if (store_log_policy_get(s, target, &level, NULL, 0, NULL) == 1)
			return level;
	}
	if (app_identity && app_identity[0]) {
		snprintf(target, sizeof(target), "app:%s", app_identity);
		if (store_log_policy_get(s, target, &level, NULL, 0, NULL) == 1)
			return level;
	}
	if (store_log_policy_get(s, "global", &level, NULL, 0, NULL) == 1)
		return level;
	return 2;
}
