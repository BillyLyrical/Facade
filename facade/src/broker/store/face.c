/* face.c */
/* Faces + logic registrations + prefs + styles + config + recent */

#define _POSIX_C_SOURCE 200809L
#include "store.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sqlite3.h>

/* Pure helper defined below; used by the one-shot language-chain migrate. */
int store_lang_chain_normalize(const char *in, char *out, size_t out_cap,
                               int max_tokens);

/* --- Schema --- */

void schema_faces(sqlite3 *db) {
	store_exec(db,
		"CREATE TABLE IF NOT EXISTS faces ("
		"  id TEXT PRIMARY KEY,"
		"  path TEXT NOT NULL,"
		"  name TEXT,"
		"  capabilities_widget BLOB,"
		"  capabilities_props BLOB,"
		"  is_default INTEGER DEFAULT 0,"
		"  created_at TEXT DEFAULT (datetime('now'))"
		")");

	store_exec(db,
		"CREATE TABLE IF NOT EXISTS logic_registrations ("
		"  logic_name TEXT PRIMARY KEY,"
		"  blueprint_name TEXT,"
		"  blueprint_path TEXT,"
		"  face_id TEXT,"
		"  auto_launch INTEGER DEFAULT 0,"
		"  created_at TEXT DEFAULT (datetime('now'))"
		")");

	/* user_prefs: migrate from (face_id,language) to (face_id,key,value) */
	store_exec(db,
		"CREATE TABLE IF NOT EXISTS _prefs_new ("
		"  face_id TEXT NOT NULL,"
		"  key TEXT NOT NULL,"
		"  value TEXT NOT NULL,"
		"  PRIMARY KEY (face_id, key)"
		")");
	{
		sqlite3_stmt *chk;
		int has_old = 0;
		if (sqlite3_prepare_v2(db,
			"SELECT name FROM sqlite_master "
			"WHERE type='table' AND name='user_prefs'", -1, &chk, NULL) == SQLITE_OK) {
			if (sqlite3_step(chk) == SQLITE_ROW) has_old = 1;
			sqlite3_finalize(chk);
		}
		if (has_old) {
			/* Old schema has a language column; new has key/value. */
			sqlite3_stmt *col;
			int has_language = 0;
			if (sqlite3_prepare_v2(db,
				"PRAGMA table_info(user_prefs)", -1, &col, NULL) == SQLITE_OK) {
				while (sqlite3_step(col) == SQLITE_ROW) {
					const char *cname = (const char *)sqlite3_column_text(col, 1);
					if (cname && strcmp(cname, "language") == 0) has_language = 1;
				}
				sqlite3_finalize(col);
			}
			if (has_language) {
				sqlite3_stmt *mig;
				if (sqlite3_prepare_v2(db,
					"SELECT face_id, language FROM user_prefs", -1, &mig, NULL) == SQLITE_OK) {
					while (sqlite3_step(mig) == SQLITE_ROW) {
						const char *fac = (const char *)sqlite3_column_text(mig, 0);
						const char *lang = (const char *)sqlite3_column_text(mig, 1);
						if (fac && lang) {
							sqlite3_stmt *ins;
							if (sqlite3_prepare_v2(db,
								"INSERT OR REPLACE INTO _prefs_new "
								"(face_id, key, value) VALUES (?, 'language', ?)",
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
				store_exec(db, "DROP TABLE user_prefs");
				store_exec(db, "ALTER TABLE _prefs_new RENAME TO user_prefs");
			} else {
				/* Already key/value schema — keep it; discard empty temp.
				 * (Dropping here wiped prefs on every store_open.) */
				store_exec(db, "DROP TABLE IF EXISTS _prefs_new");
			}
		} else {
			store_exec(db, "ALTER TABLE _prefs_new RENAME TO user_prefs");
		}
	}

	/* One-shot: seed user-scope language chain from old face/app rows.
	 * Language is per-user (face_id='*'); never per face/app. Idempotent:
	 * only seeds when ('*','language') is absent, then always drops
	 * non-user language/fallback rows so old scopes cannot resurrect. */
	{
		sqlite3_stmt *has_user;
		int user_lang = 0;
		if (sqlite3_prepare_v2(db,
			"SELECT 1 FROM user_prefs WHERE face_id = '*' AND key = 'language'",
			-1, &has_user, NULL) == SQLITE_OK) {
			if (sqlite3_step(has_user) == SQLITE_ROW) user_lang = 1;
			sqlite3_finalize(has_user);
		}
		if (!user_lang) {
			/* Prefer groucho's language+fallback; else first known face. */
			char lang[128] = {0}, fb[512] = {0};
			sqlite3_stmt *q;
			if (sqlite3_prepare_v2(db,
				"SELECT value FROM user_prefs WHERE key = 'language' "
				"AND face_id LIKE 'groucho%' LIMIT 1",
				-1, &q, NULL) == SQLITE_OK) {
				if (sqlite3_step(q) == SQLITE_ROW) {
					const char *v = (const char *)sqlite3_column_text(q, 0);
					if (v) snprintf(lang, sizeof(lang), "%s", v);
				}
				sqlite3_finalize(q);
			}
			if (lang[0]) {
				if (sqlite3_prepare_v2(db,
					"SELECT value FROM user_prefs WHERE key = 'fallback' "
					"AND face_id LIKE 'groucho%' LIMIT 1",
					-1, &q, NULL) == SQLITE_OK) {
					if (sqlite3_step(q) == SQLITE_ROW) {
						const char *v = (const char *)sqlite3_column_text(q, 0);
						if (v) snprintf(fb, sizeof(fb), "%s", v);
					}
					sqlite3_finalize(q);
				}
			}
			if (!lang[0]) {
				static const char *seed[] = {
					"veneer", "countdown", "hello", NULL
				};
				for (int i = 0; seed[i] && !lang[0]; i++) {
					if (sqlite3_prepare_v2(db,
						"SELECT value FROM user_prefs WHERE face_id = ? "
						"AND key = 'language' LIMIT 1",
						-1, &q, NULL) == SQLITE_OK) {
						sqlite3_bind_text(q, 1, seed[i], -1, SQLITE_STATIC);
						if (sqlite3_step(q) == SQLITE_ROW) {
							const char *v = (const char *)sqlite3_column_text(q, 0);
							if (v && v[0]) snprintf(lang, sizeof(lang), "%s", v);
						}
						sqlite3_finalize(q);
					}
				}
			}
			if (!lang[0]) snprintf(lang, sizeof(lang), "en");

			char raw[640];
			if (fb[0]) snprintf(raw, sizeof(raw), "%s, %s", lang, fb);
			else       snprintf(raw, sizeof(raw), "%s", lang);

			char chain[256];
			if (store_lang_chain_normalize(raw, chain, sizeof(chain), 6) < 0)
				snprintf(chain, sizeof(chain), "en");

			sqlite3_stmt *ins;
			if (sqlite3_prepare_v2(db,
				"INSERT OR REPLACE INTO user_prefs (face_id, key, value) "
				"VALUES ('*', 'language', ?)",
				-1, &ins, NULL) == SQLITE_OK) {
				sqlite3_bind_text(ins, 1, chain, -1, SQLITE_STATIC);
				sqlite3_step(ins);
				sqlite3_finalize(ins);
			}
		}
		store_exec(db,
			"DELETE FROM user_prefs WHERE key IN ('language','fallback') "
			"AND face_id != '*'");
	}

	store_exec(db,
		"CREATE TABLE IF NOT EXISTS surfaces ("
		"  surface_id INTEGER PRIMARY KEY,"
		"  face_id TEXT NOT NULL,"
		"  logic_pid INTEGER,"
		"  logic_name TEXT,"
		"  blueprint_name TEXT,"
		"  created_at TEXT DEFAULT (datetime('now'))"
		")");

	store_exec(db,
		"CREATE TABLE IF NOT EXISTS style_prefs ("
		"  face_id TEXT NOT NULL,"
		"  app_identity TEXT,"
		"  stylesheet_path TEXT NOT NULL,"
		"  PRIMARY KEY (face_id, app_identity)"
		")");

	store_exec(db,
		"CREATE TABLE IF NOT EXISTS broker_config ("
		"  key TEXT PRIMARY KEY,"
		"  value TEXT NOT NULL"
		")");

	store_exec(db,
		"CREATE TABLE IF NOT EXISTS recent_apps ("
		"  id INTEGER PRIMARY KEY AUTOINCREMENT,"
		"  logic_name TEXT NOT NULL,"
		"  blueprint_name TEXT,"
		"  face_id TEXT,"
		"  last_used TEXT DEFAULT (datetime('now')),"
		"  use_count INTEGER DEFAULT 1"
		")");
}

/* --- Faces CRUD --- */

int store_face_add(facade_store_t *s, const char *id, const char *path,
                     const char *name, int is_default) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT OR REPLACE INTO faces (id, path, name, is_default) "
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

int store_face_remove(facade_store_t *s, const char *id) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"DELETE FROM faces WHERE id = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, id, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_face_count(facade_store_t *s) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s), "SELECT COUNT(*) FROM faces", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	int count = -1;
	if (sqlite3_step(stmt) == SQLITE_ROW)
		count = sqlite3_column_int(stmt, 0);
	sqlite3_finalize(stmt);
	return count;
}

int store_face_get_default(facade_store_t *s, char *id_out, int id_cap,
                             char *path_out, int path_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT id, path FROM faces WHERE is_default = 1 LIMIT 1", -1, &stmt, NULL);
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

int store_face_get(facade_store_t *s, const char *id, char *path_out, int path_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT path FROM faces WHERE id = ?", -1, &stmt, NULL);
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

int store_face_set_default(facade_store_t *s, const char *id) {
	store_exec(store_db(s), "UPDATE faces SET is_default = 0 WHERE is_default = 1");
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"UPDATE faces SET is_default = 1 WHERE id = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, id, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- Logic registrations --- */

int store_logic_register(facade_store_t *s, const char *logic_name,
                         const char *bp_name, const char *bp_path,
                         const char *face_id, int auto_launch) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT OR REPLACE INTO logic_registrations "
		"(logic_name, blueprint_name, blueprint_path, face_id, auto_launch) "
		"VALUES (?, ?, ?, ?, ?)", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, logic_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, bp_path, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, face_id, -1, SQLITE_STATIC);
	sqlite3_bind_int(stmt, 5, auto_launch);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_logic_get(facade_store_t *s, const char *logic_name,
                    char *bp_name_out, int bp_name_cap,
                    char *face_id_out, int face_id_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT blueprint_name, face_id FROM logic_registrations WHERE logic_name = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, logic_name, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *bp = (const char *)sqlite3_column_text(stmt, 0);
		const char *fac = (const char *)sqlite3_column_text(stmt, 1);
		if (bp && bp_name_out) { strncpy(bp_name_out, bp, bp_name_cap - 1); bp_name_out[bp_name_cap - 1] = '\0'; }
		if (fac && face_id_out) { strncpy(face_id_out, fac, face_id_cap - 1); face_id_out[face_id_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_logic_remove(facade_store_t *s, const char *logic_name) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"DELETE FROM logic_registrations WHERE logic_name = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, logic_name, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- User preferences --- */

/* Returns 1 if a row was found (value copied), 0 if absent, -1 on SQL error.
 * NOT 0-on-success like store_pref_set — callers have inverted this before. */
int store_pref_get(facade_store_t *s, const char *face_id,
                   const char *key, char *val_out, int val_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT value FROM user_prefs WHERE face_id = ? AND key = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, face_id, -1, SQLITE_STATIC);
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

int store_pref_set(facade_store_t *s, const char *face_id,
                   const char *key, const char *val) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT OR REPLACE INTO user_prefs (face_id, key, value) VALUES (?, ?, ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, face_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, key, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, val, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- Language chain (user scope) --- */

int store_language_chain(facade_store_t *s, char *out, size_t cap) {
	if (!s || !out || cap == 0) return 0;
	out[0] = '\0';
	/* store_pref_get wants int cap; chain rows are short. */
	char buf[512];
	int found = store_pref_get(s, STORE_USER_SCOPE, "language",
	                          buf, sizeof(buf));
	if (found != 1 || !buf[0]) return 0;
	strncpy(out, buf, cap - 1);
	out[cap - 1] = '\0';
	return (int)strlen(out);
}

/* Pure: split on ',', trim, drop empties, dedupe (first wins).
 * Tokens are pack codes like "en-GB" / "fr". */
int store_lang_chain_normalize(const char *in, char *out, size_t out_cap,
                               int max_tokens) {
	if (!out || out_cap == 0) return -1;
	out[0] = '\0';
	if (!in || !in[0]) return 0;

	enum { MAX_TOK = 32, TOK_LEN = 64 };
	char toks[MAX_TOK][TOK_LEN];
	int ntok = 0;

	const char *p = in;
	while (*p) {
		const char *start = p;
		while (*p && *p != ',') p++;
		/* trim [start, p) */
		while (start < p && (*start == ' ' || *start == '\t')) start++;
		const char *end = p;
		while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
		size_t len = (size_t)(end - start);
		if (len > 0 && len < TOK_LEN && ntok < MAX_TOK) {
			char tok[TOK_LEN];
			memcpy(tok, start, len);
			tok[len] = '\0';
			int dup = 0;
			for (int i = 0; i < ntok; i++) {
				if (strcmp(toks[i], tok) == 0) { dup = 1; break; }
			}
			if (!dup) {
				memcpy(toks[ntok], tok, len + 1);
				ntok++;
			}
		} else if (len > 0 && ntok >= MAX_TOK) {
			return -1;
		}
		if (*p == ',') p++;
	}

	if (max_tokens > 0 && ntok > max_tokens) return -1;

	size_t off = 0;
	for (int i = 0; i < ntok; i++) {
		size_t tl = strlen(toks[i]);
		size_t need = tl + (i ? 2 : 0); /* ", " between */
		if (off + need + 1 > out_cap) return -1;
		if (i) { out[off++] = ','; out[off++] = ' '; }
		memcpy(out + off, toks[i], tl);
		off += tl;
	}
	out[off] = '\0';
	return ntok;
}

/* --- Style preferences --- */

int store_style_set(facade_store_t *s, const char *face_id,
                    const char *app_identity, const char *stylesheet_path) {
	sqlite3_stmt *stmt;
	/* SQLite treats NULLs as distinct in PRIMARY KEY, so INSERT OR REPLACE
	 * never overwrites a global (app_identity IS NULL) row — delete first. */
	int rc = sqlite3_prepare_v2(store_db(s),
		"DELETE FROM style_prefs WHERE face_id = ? "
		"AND (app_identity IS ? OR (app_identity IS NULL AND ? IS NULL))",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, face_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, app_identity, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	if (rc != SQLITE_DONE) return -1;

	rc = sqlite3_prepare_v2(store_db(s),
		"INSERT INTO style_prefs "
		"(face_id, app_identity, stylesheet_path) VALUES (?, ?, ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, face_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, stylesheet_path, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_style_get(facade_store_t *s, const char *face_id,
                    const char *app_identity, char *path_out, int path_cap) {
	/* face_id may be an id ("veneer") or a path ("/…/veneer") — try both
	 * so groucho's short id matches a surface face_type that is a path. */
	const char *base = face_id ? strrchr(face_id, '/') : NULL;
	base = base ? base + 1 : face_id;
	if (!base || !base[0]) return 0;

	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT stylesheet_path FROM style_prefs "
		"WHERE (face_id = ? OR face_id = ?) "
		"AND (app_identity = ? OR app_identity IS NULL) "
		"ORDER BY "
		"  CASE WHEN face_id = ? THEN 0 ELSE 1 END, "
		"  app_identity DESC NULLS LAST "
		"LIMIT 1",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, face_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, base, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, app_identity, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 4, face_id, -1, SQLITE_STATIC);
	int found = 0;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *path = (const char *)sqlite3_column_text(stmt, 0);
		if (path && path_out) { strncpy(path_out, path, path_cap - 1); path_out[path_cap - 1] = '\0'; }
		found = 1;
	}
	sqlite3_finalize(stmt);
	return found;
}

int store_style_remove(facade_store_t *s, const char *face_id,
                       const char *app_identity) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"DELETE FROM style_prefs WHERE face_id = ? AND app_identity = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, face_id, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, app_identity, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- Config (broker_config) --- */

int store_config_get(facade_store_t *s, const char *key, char *val_out, int val_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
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

int store_config_set(facade_store_t *s, const char *key, const char *val) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT OR REPLACE INTO broker_config (key, value) VALUES (?, ?)",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, key, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, val, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_config_delete(facade_store_t *s, const char *key) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"DELETE FROM broker_config WHERE key = ?", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, key, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

/* --- Recent apps --- */

int store_recent_add(facade_store_t *s, const char *logic_name,
                     const char *bp_name, const char *face_id) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"INSERT INTO recent_apps (logic_name, blueprint_name, face_id) "
		"VALUES (?, ?, ?)", -1, &stmt, NULL);
	if (rc != SQLITE_OK) return -1;
	sqlite3_bind_text(stmt, 1, logic_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 2, bp_name, -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 3, face_id, -1, SQLITE_STATIC);
	rc = sqlite3_step(stmt);
	sqlite3_finalize(stmt);
	return rc == SQLITE_DONE ? 0 : -1;
}

int store_recent_list(facade_store_t *s, char *buf, int buf_cap) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT logic_name, blueprint_name, face_id FROM recent_apps "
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

/* --- Foreach callbacks --- */

struct face_ctx { face_foreach_fn fn; void *ud; };
static int face_cb(void *arg, int argc, char **argv, char **col) {
	(void)arg; (void)argc; (void)col;
	struct face_ctx *ctx = arg;
	int is_default = argv[3] ? atoi(argv[3]) : 0;
	ctx->fn(argv[0], argv[1], argv[2], is_default, ctx->ud);
	return 0;
}

void store_face_foreach(facade_store_t *s, face_foreach_fn fn, void *ud) {
	struct face_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(store_db(s), "SELECT id, path, name, is_default FROM faces",
	             face_cb, &ctx, &err);
	if (err) { log_error("store: face_foreach: %s", err); sqlite3_free(err); }
}

struct logic_ctx { logic_foreach_fn fn; void *ud; };
static int logic_cb(void *arg, int argc, char **argv, char **col) {
	(void)arg; (void)argc; (void)col;
	struct logic_ctx *ctx = arg;
	int auto_launch = argv[3] ? atoi(argv[3]) : 0;
	ctx->fn(argv[0], argv[1], argv[2], auto_launch, ctx->ud);
	return 0;
}

void store_logic_foreach(facade_store_t *s, logic_foreach_fn fn, void *ud) {
	struct logic_ctx ctx = { .fn = fn, .ud = ud };
	char *err = NULL;
	sqlite3_exec(store_db(s),
		"SELECT logic_name, blueprint_name, face_id, auto_launch "
		"FROM logic_registrations",
		logic_cb, &ctx, &err);
	if (err) { log_error("store: logic_foreach: %s", err); sqlite3_free(err); }
}

void store_pref_foreach(facade_store_t *s, const char *face_id,
                        pref_foreach_fn fn, void *ud) {
	sqlite3_stmt *stmt;
	int rc = sqlite3_prepare_v2(store_db(s),
		"SELECT key, value FROM user_prefs WHERE face_id = ?",
		-1, &stmt, NULL);
	if (rc != SQLITE_OK) {
		log_error("store: pref_foreach prepare failed");
		return;
	}
	sqlite3_bind_text(stmt, 1, face_id, -1, SQLITE_STATIC);
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char *key = (const char *)sqlite3_column_text(stmt, 0);
		const char *val = (const char *)sqlite3_column_text(stmt, 1);
		fn(key, val, ud);
	}
	sqlite3_finalize(stmt);
}
