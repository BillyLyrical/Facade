/* store.h */
#ifndef FACADE_STORE_H
#define FACADE_STORE_H

#include <stddef.h>
#include <stdint.h>
#include <sqlite3.h>

typedef struct facade_store facade_store_t;

/* Lifecycle */
facade_store_t *store_open(const char *db_path);
void            store_close(facade_store_t *s);

/* Internal accessors (used by domain modules) */
sqlite3 *store_db(facade_store_t *s);
int      store_exec(sqlite3 *db, const char *sql);

/* Blueprints */
int store_blueprint_add(facade_store_t *s, const char *app_identity,
                        const char *bp_name, const char *file_path,
                        const char *checksum, const char *face);
int store_blueprint_remove(facade_store_t *s, const char *app_identity,
                           const char *bp_name);
int store_blueprint_count(facade_store_t *s);
int store_blueprint_get(facade_store_t *s, const char *app_identity,
                        const char *bp_name, char *path_out, int path_cap,
                        char *checksum_out, int checksum_cap);
int store_blueprint_save(facade_store_t *s, const char *app_identity,
                         const char *bp_name, const char *text,
                         const char *bp_dir, const char *face);

/* Faces */
int store_face_add(facade_store_t *s, const char *id, const char *path,
                     const char *name, int is_default);
int store_face_remove(facade_store_t *s, const char *id);
int store_face_count(facade_store_t *s);
int store_face_get_default(facade_store_t *s, char *id_out, int id_cap,
                             char *path_out, int path_cap);
int store_face_get(facade_store_t *s, const char *id, char *path_out, int path_cap);

/* Logic registrations */
int store_logic_register(facade_store_t *s, const char *logic_name,
                         const char *bp_name, const char *bp_path,
                         const char *face_id, int auto_launch);
int store_logic_get(facade_store_t *s, const char *logic_name,
                    char *bp_name_out, int bp_name_cap,
                    char *face_id_out, int face_id_cap);
int store_logic_remove(facade_store_t *s, const char *logic_name);

/* User preferences */
/* store_pref_get: 1=found, 0=absent, -1=error (not 0-on-success). */
int store_pref_get(facade_store_t *s, const char *face_id,
                   const char *key, char *val_out, int val_cap);
int store_pref_set(facade_store_t *s, const char *face_id,
                   const char *key, const char *val);

/* User-scope sentinel for user_prefs.face_id. Language chain lives here. */
#define STORE_USER_SCOPE "*"

/* Language is per-user, never per app/face. Reads ("*", "language").
 * Copies the chain into out (cap). Returns length, or 0 if absent
 * (caller falls back to "en"). */
int store_language_chain(facade_store_t *s, char *out, size_t cap);

/* Pure: normalize a pack chain. Split on ',', trim, drop empties, dedupe.
 * Writes canonical "a, b, c" into out. Returns token count, 0 if empty,
 * -1 if more than max_tokens (out unwritten). max_tokens<=0 → no cap. */
int store_lang_chain_normalize(const char *in, char *out, size_t out_cap,
                               int max_tokens);

/* Translations */
int store_translation_add(facade_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src, const char *dst);
int store_translation_get(facade_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src,
                          char *dst_out, int dst_cap);

/* I18n symbols */
int store_i18n_add(facade_store_t *s, const char *symbol,
                   const char *lang, const char *output);
int store_i18n_add_scoped(facade_store_t *s, const char *symbol,
                          const char *lang, const char *output,
                          const char *app_identity, int override_level);
int store_i18n_get(facade_store_t *s, const char *symbol,
                   const char *lang, char *output_out, int output_cap);
int store_i18n_get_scoped(facade_store_t *s, const char *symbol,
                          const char *lang, const char *app_identity,
                          char *output_out, int output_cap);
int store_i18n_import_file(facade_store_t *s, const char *path,
                           const char *app_identity, int override_level);
/* Layer 4: interactive personal override (override_level=3).
 * app_identity NULL = global scope. set with empty output → clear. */
int store_i18n_set_override(facade_store_t *s, const char *symbol,
                            const char *lang, const char *output,
                            const char *app_identity);
int store_i18n_clear_override(facade_store_t *s, const char *symbol,
                              const char *lang, const char *app_identity);

/* Config (broker_config table). Empty value on set == delete row. */
int store_config_get(facade_store_t *s, const char *key, char *val_out, int val_cap);
int store_config_set(facade_store_t *s, const char *key, const char *val);
int store_config_delete(facade_store_t *s, const char *key);

/* Recent apps */
int store_recent_add(facade_store_t *s, const char *logic_name,
                     const char *bp_name, const char *face_id);
int store_recent_list(facade_store_t *s, char *buf, int buf_cap);

/* Iteration (admin queries) */
typedef void (*bp_foreach_fn)(const char *logic, const char *name,
                              const char *path, void *ud);
void store_blueprint_foreach(facade_store_t *s, bp_foreach_fn fn, void *ud);

typedef void (*face_foreach_fn)(const char *id, const char *path,
                                  const char *name, int is_default, void *ud);
void store_face_foreach(facade_store_t *s, face_foreach_fn fn, void *ud);

typedef void (*logic_foreach_fn)(const char *logic, const char *bp,
                                 const char *face, int auto_launch, void *ud);
void store_logic_foreach(facade_store_t *s, logic_foreach_fn fn, void *ud);

typedef void (*pref_foreach_fn)(const char *key, const char *val, void *ud);
void store_pref_foreach(facade_store_t *s, const char *face_id,
                        pref_foreach_fn fn, void *ud);

int store_face_set_default(facade_store_t *s, const char *id);

/* Style preferences */
int store_style_set(facade_store_t *s, const char *face_id,
                    const char *app_identity, const char *stylesheet_path);
int store_style_get(facade_store_t *s, const char *face_id,
                    const char *app_identity, char *path_out, int path_cap);
int store_style_remove(facade_store_t *s, const char *face_id,
                       const char *app_identity);

typedef void (*language_foreach_fn)(const char *lang, void *ud);
void store_language_foreach(facade_store_t *s, language_foreach_fn fn, void *ud);

/* Resolved i18n rows for one language (highest override_level wins).
 * app_identity NULL = unscoped/global only; non-NULL = that app's rows. */
typedef void (*i18n_foreach_fn)(const char *symbol, const char *output, void *ud);
void store_i18n_foreach_lang(facade_store_t *s, const char *lang,
                             const char *app_identity, i18n_foreach_fn fn, void *ud);

typedef void (*translation_foreach_fn)(const char *src_lang, const char *dst_lang,
                                       const char *src, const char *dst, void *ud);
void store_translation_foreach(facade_store_t *s, translation_foreach_fn fn, void *ud);

/* Cache entries */
int store_cache_get(facade_store_t *s, const char *app_identity,
                    const char *source_path, char *cache_path_out, int cap,
                    char *checksum_out, int cs_cap);
int store_cache_put(facade_store_t *s, const char *app_identity,
                    const char *source_path, const char *source_checksum,
                    const char *cache_path, const char *cache_type);
int store_cache_remove(facade_store_t *s, const char *app_identity,
                       const char *source_path);
int store_cache_clear(facade_store_t *s, const char *app_identity);

/* Font types */
int store_font_set(facade_store_t *s, const char *face,
                   const char *theme, const char *app,
                   const char *type, const char *font_path,
                   const char *font_name);
int store_font_get(facade_store_t *s, const char *type,
                   char *path_out, int path_cap,
                   char *name_out, int name_cap);
int store_font_remove(facade_store_t *s, const char *type);
int store_font_get_all(facade_store_t *s, char *buf, int buf_cap);

typedef void (*font_foreach_fn)(const char *type, const char *font_path,
                                const char *font_name, void *ud);
void store_font_foreach(facade_store_t *s, font_foreach_fn fn, void *ud);

/* Log policy (log_policy table — logging.md §Level). Targets:
 * 'global', 'app:<identity>', 'face:<face_type>'. Resolution at spawn/HELLO
 * is face:N > app:N > global (store_log_policy_resolve). */
int store_log_policy_ensure_global(facade_store_t *s, int level);
int store_log_policy_get(facade_store_t *s, const char *target,
                         int *level, char *rollover, int rollover_cap,
                         int *retention);
int store_log_policy_set(facade_store_t *s, const char *target,
                         int level, const char *rollover, int retention);
int store_log_policy_delete(facade_store_t *s, const char *target);

typedef void (*log_policy_foreach_fn)(const char *target, int level,
                                      const char *rollover, int retention,
                                      void *ud);
void store_log_policy_foreach(facade_store_t *s, log_policy_foreach_fn fn, void *ud);

/* Effective level for a process: face:<face_type>, else app:<app_identity>,
 * else 'global'. face_type/app_identity may be NULL. Returns 0-5. */
int store_log_policy_resolve(facade_store_t *s, const char *app_identity,
                             const char *face_type);

#endif /* FACADE_STORE_H */
