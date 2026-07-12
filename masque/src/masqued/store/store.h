/* store.h */
#ifndef MASQUE_STORE_H
#define MASQUE_STORE_H

#include <stdint.h>
#include <sqlite3.h>

typedef struct masque_store masque_store_t;

/* Lifecycle */
masque_store_t *store_open(const char *db_path);
void            store_close(masque_store_t *s);

/* Internal accessors (used by domain modules) */
sqlite3 *store_db(masque_store_t *s);
int      store_exec(sqlite3 *db, const char *sql);

/* Blueprints */
int store_blueprint_add(masque_store_t *s, const char *app_identity,
                        const char *bp_name, const char *file_path,
                        const char *checksum, const char *facade);
int store_blueprint_remove(masque_store_t *s, const char *app_identity,
                           const char *bp_name);
int store_blueprint_count(masque_store_t *s);
int store_blueprint_get(masque_store_t *s, const char *app_identity,
                        const char *bp_name, char *path_out, int path_cap,
                        char *checksum_out, int checksum_cap);
int store_blueprint_save(masque_store_t *s, const char *app_identity,
                         const char *bp_name, const char *text,
                         const char *bp_dir, const char *facade);

/* Facades */
int store_facade_add(masque_store_t *s, const char *id, const char *path,
                     const char *name, int is_default);
int store_facade_remove(masque_store_t *s, const char *id);
int store_facade_count(masque_store_t *s);
int store_facade_get_default(masque_store_t *s, char *id_out, int id_cap,
                             char *path_out, int path_cap);
int store_facade_get(masque_store_t *s, const char *id, char *path_out, int path_cap);

/* Logic registrations */
int store_logic_register(masque_store_t *s, const char *logic_name,
                         const char *bp_name, const char *bp_path,
                         const char *facade_id, int auto_launch);
int store_logic_get(masque_store_t *s, const char *logic_name,
                    char *bp_name_out, int bp_name_cap,
                    char *facade_id_out, int facade_id_cap);
int store_logic_remove(masque_store_t *s, const char *logic_name);

/* User preferences */
int store_pref_get(masque_store_t *s, const char *facade_id,
                   const char *key, char *val_out, int val_cap);
int store_pref_set(masque_store_t *s, const char *facade_id,
                   const char *key, const char *val);

/* Translations */
int store_translation_add(masque_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src, const char *dst);
int store_translation_get(masque_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src,
                          char *dst_out, int dst_cap);

/* I18n symbols */
int store_i18n_add(masque_store_t *s, const char *symbol,
                   const char *lang, const char *output);
int store_i18n_add_scoped(masque_store_t *s, const char *symbol,
                          const char *lang, const char *output,
                          const char *app_identity, int override_level);
int store_i18n_get(masque_store_t *s, const char *symbol,
                   const char *lang, char *output_out, int output_cap);
int store_i18n_get_scoped(masque_store_t *s, const char *symbol,
                          const char *lang, const char *app_identity,
                          char *output_out, int output_cap);
int store_i18n_import_file(masque_store_t *s, const char *path,
                           const char *app_identity, int override_level);

/* Config (broker_config table) */
int store_config_get(masque_store_t *s, const char *key, char *val_out, int val_cap);
int store_config_set(masque_store_t *s, const char *key, const char *val);

/* Recent apps */
int store_recent_add(masque_store_t *s, const char *logic_name,
                     const char *bp_name, const char *facade_id);
int store_recent_list(masque_store_t *s, char *buf, int buf_cap);

/* Iteration (admin queries) */
typedef void (*bp_foreach_fn)(const char *logic, const char *name,
                              const char *path, void *ud);
void store_blueprint_foreach(masque_store_t *s, bp_foreach_fn fn, void *ud);

typedef void (*facade_foreach_fn)(const char *id, const char *path,
                                  const char *name, int is_default, void *ud);
void store_facade_foreach(masque_store_t *s, facade_foreach_fn fn, void *ud);

typedef void (*logic_foreach_fn)(const char *logic, const char *bp,
                                 const char *facade, int auto_launch, void *ud);
void store_logic_foreach(masque_store_t *s, logic_foreach_fn fn, void *ud);

typedef void (*pref_foreach_fn)(const char *key, const char *val, void *ud);
void store_pref_foreach(masque_store_t *s, const char *facade_id,
                        pref_foreach_fn fn, void *ud);

int store_facade_set_default(masque_store_t *s, const char *id);

/* Style preferences */
int store_style_set(masque_store_t *s, const char *facade_id,
                    const char *app_identity, const char *stylesheet_path);
int store_style_get(masque_store_t *s, const char *facade_id,
                    const char *app_identity, char *path_out, int path_cap);
int store_style_remove(masque_store_t *s, const char *facade_id,
                       const char *app_identity);

typedef void (*language_foreach_fn)(const char *lang, void *ud);
void store_language_foreach(masque_store_t *s, language_foreach_fn fn, void *ud);

typedef void (*translation_foreach_fn)(const char *src_lang, const char *dst_lang,
                                       const char *src, const char *dst, void *ud);
void store_translation_foreach(masque_store_t *s, translation_foreach_fn fn, void *ud);

/* Cache entries */
int store_cache_get(masque_store_t *s, const char *app_identity,
                    const char *source_path, char *cache_path_out, int cap,
                    char *checksum_out, int cs_cap);
int store_cache_put(masque_store_t *s, const char *app_identity,
                    const char *source_path, const char *source_checksum,
                    const char *cache_path, const char *cache_type);
int store_cache_remove(masque_store_t *s, const char *app_identity,
                       const char *source_path);
int store_cache_clear(masque_store_t *s, const char *app_identity);

/* Font types */
int store_font_set(masque_store_t *s, const char *facade,
                   const char *theme, const char *app,
                   const char *type, const char *font_path,
                   const char *font_name);
int store_font_get(masque_store_t *s, const char *type,
                   char *path_out, int path_cap,
                   char *name_out, int name_cap);
int store_font_remove(masque_store_t *s, const char *type);
int store_font_get_all(masque_store_t *s, char *buf, int buf_cap);

typedef void (*font_foreach_fn)(const char *type, const char *font_path,
                                const char *font_name, void *ud);
void store_font_foreach(masque_store_t *s, font_foreach_fn fn, void *ud);

#endif /* MASQUE_STORE_H */
