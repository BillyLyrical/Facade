#ifndef MASQUE_I18N_H
#define MASQUE_I18N_H

#include "../store/store.h"
#include "../parse/parser.h"

typedef struct masque_i18n masque_i18n_t;

/* Lifecycle */
masque_i18n_t *i18n_create(masque_store_t *store);
void           i18n_free(masque_i18n_t *i18n);

/* Set source/target language */
void i18n_set_source_lang(masque_i18n_t *i18n, const char *lang);
void i18n_set_target_lang(masque_i18n_t *i18n, const char *lang);
const char *i18n_source_lang(const masque_i18n_t *i18n);
const char *i18n_target_lang(const masque_i18n_t *i18n);

/* Set app identity for scoped lookups */
void i18n_set_app_identity(masque_i18n_t *i18n, const char *identity);

/* Translation lookup — used as TranslationLookupFn callback */
const char *i18n_lookup(const char *source_lang, const char *target_lang,
                        const char *string, void *ud);

/* Translate a tree in-place (calls masque_translate with i18n_lookup) */
int i18n_translate_tree(masque_i18n_t *i18n, MasqueTree *tree);

/* Convenience: translate a single string */
const char *i18n_translate(masque_i18n_t *i18n, const char *src);

/* --- Import pipeline --- */

/* Import all i18n sources for an app.
 * Reads from:
 *   1. apps/{identity}/i18n/app.i18n        (override_level=0)
 *   2. apps/{identity}/i18n/my_very_own.i18n (override_level=2)
 *   3. global_i18n_dir/my_very_own.i18n      (override_level=1)
 * blueprint_dir is the base dir (e.g. ~/.masque/apps).
 * global_i18n_dir is the global i18n dir (e.g. ~/.masque/i18n).
 * Returns total entries imported, or -1 on error. */
int i18n_import_app_sources(masque_store_t *store, const char *blueprint_dir,
                            const char *app_identity,
                            const char *global_i18n_dir);

#endif /* MASQUE_I18N_H */
