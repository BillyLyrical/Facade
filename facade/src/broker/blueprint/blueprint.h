#ifndef FACADE_BLUEPRINT_H
#define FACADE_BLUEPRINT_H

#include <stddef.h>
#include "../store/store.h"

/* Compute app identity from name and PID.
 * Resolves /proc/{pid}/exe to get the full path, then hashes it.
 * Returns malloc'd string "name=hash[0:8]" (caller frees), or NULL on error. */
char *bp_compute_identity(const char *app_name, int app_pid);

/* Resolve blueprint text for a session.
 *
 * Pipeline (in priority order):
 *   1. Inline text from app (bp_inline) — used as-is
 *   2. DB pin — (identity, bp_name) → file path → read file
 *   3. Filesystem scan — {blueprint_dir}/{identity}/blueprints/{bp_name}=*.face, last lex wins
 *
 * identity is "app_name=hash[0:8]" format.
 * Returns malloc'd text (caller frees), or NULL if not found. */
char *bp_resolve(facade_store_t *store, const char *blueprint_dir,
                 const char *app_identity, const char *bp_name,
                 const char *bp_inline);

/* Per-app config key-value pair */
typedef struct {
	char *key;
	char *val;
} bp_config_entry_t;

/* Per-app config result */
typedef struct {
	bp_config_entry_t *entries;
	int count;
} bp_app_config_t;

/* Read per-app config from apps/{identity}/config.
 * Parses [prefs] section only. Returns NULL if file doesn't exist.
 * Caller frees with bp_app_config_free(). */
bp_app_config_t *bp_read_app_config(const char *blueprint_dir,
                                    const char *app_identity);

/* Free per-app config. */
void bp_app_config_free(bp_app_config_t *cfg);

/* Look up a value in per-app config. Returns value or NULL. */
const char *bp_app_config_get(const bp_app_config_t *cfg, const char *key);

/* Get a preference value with per-app override.
 * Resolution: per-app config → DB user_prefs → NULL.
 * blueprint_dir is the base dir (e.g. ~/.facade/apps).
 * app_identity is "name=hash[0:8]".
 * face_id is the face to check in DB prefs (fallback after identity).
 * key is the preference key (e.g. "font"). NOT "language" — language is
 * per-user (store_language_chain / face_id="*"), never app/face.
 * Returns value string (do not free) or NULL. */
/* Resolve a per-app pref. Tries (in order): per-app config + user_prefs
 * under app_name (HELLO), then under hashed app_identity, then face_id.
 * Returns a borrowed static buffer, or NULL if unset. */
const char *bp_pref_get(const char *blueprint_dir, const char *app_name,
                        const char *app_identity,
                        facade_store_t *store, const char *face_id,
                        const char *key);

/* Resolve stylesheet for a session.
 * Checks style_prefs DB, reads file, determines dialect from extension.
 * Returns malloc'd style text (caller frees), or NULL.
 * dialect_out receives the style dialect constant.
 * path_out (optional) receives the file path when style came from a file
 * (empty string for global facade-kv config text — nothing to watch). */
char *bp_resolve_stylesheet(facade_store_t *store, const char *app_identity,
                            const char *face_type,
                            const uint8_t *face_dialects, uint8_t dialect_count,
                            const char *global_style,
                            uint8_t *dialect_out,
                            char *path_out, size_t path_cap);

#endif /* FACADE_BLUEPRINT_H */
