#ifndef FACADE_I18N_H
#define FACADE_I18N_H

#include "../store/store.h"
#include "../parse/parser.h"

typedef struct facade_i18n facade_i18n_t;

/* Lifecycle */
facade_i18n_t *i18n_create(facade_store_t *store);
void           i18n_free(facade_i18n_t *i18n);

/* Set source/target language. target_lang is the first pack (my_very_own key). */
void i18n_set_source_lang(facade_i18n_t *i18n, const char *lang);
void i18n_set_target_lang(facade_i18n_t *i18n, const char *lang);
const char *i18n_source_lang(const facade_i18n_t *i18n);
const char *i18n_target_lang(const facade_i18n_t *i18n);

/* Ordered language pack chain (user scope), e.g. "en-GB, en, fr".
 * Lookup walks each pack (xx-YY also tries base xx), then implicit "en",
 * then the source string. target_lang becomes the first pack. */
void i18n_set_lang_chain(facade_i18n_t *i18n, const char *chain);

/* Scope for lookups: app_name (HELLO) first, then hashed app_identity.
 * Apps write prefs/packs under the name they send at admin commands. */
void i18n_set_app_name(facade_i18n_t *i18n, const char *name);
void i18n_set_app_identity(facade_i18n_t *i18n, const char *identity);

/* Plural count for the next lookup/translate_tree.
 * When set, @key resolves to key+ (plural) or key (singular), and (s)
 * sugar is applied to the chosen value. Clear with i18n_clear_count(). */
void i18n_set_count(facade_i18n_t *i18n, long count);
void i18n_clear_count(facade_i18n_t *i18n);
/* 0 → singular, nonzero → plural (default 1 / English). */
void i18n_set_zero_is_plural(facade_i18n_t *i18n, int on);

/* Pure: plural predicate. count==1 is always singular. */
int i18n_is_plural(long count, int zero_is_plural);

/* Pure: English (s) sugar on a resolved value.
 * plural=0 → strip "(s)"; plural=1 → "(s)" → "s".
 * Returns malloc'd string, or NULL if no "(s)" present (caller keeps orig). */
char *i18n_apply_s(const char *value, int plural);

/* Translation lookup — used as TranslationLookupFn callback */
const char *i18n_lookup(const char *source_lang, const char *target_lang,
                        const char *string, void *ud);

/* Translate a tree in-place (calls facade_translate with i18n_lookup).
 * After @key resolve, seeds @UPPERCASE placeholders from Var defaults. */
int i18n_translate_tree(facade_i18n_t *i18n, FacadeTree *tree);

/* Convenience: translate a single string */
const char *i18n_translate(facade_i18n_t *i18n, const char *src);

/* Pure: replace @UPPERCASE placeholders in template.
 * var_names/var_vals are parallel arrays (var_count entries).
 * Match is case-insensitive against var_names (bind("count") fills @COUNT).
 * Unmatched placeholders are left as-is. Returns malloc'd string; caller
 * frees. NULL only on OOM or NULL template. */
char *i18n_interpolate(const char *template_str,
                       const char **var_names, const char **var_vals,
                       uint32_t var_count);

/* --- Import pipeline --- */

/* Import all i18n sources for an app.
 * Reads from:
 *   1. apps/{identity}/i18n/{lang}.i18n     (override_level=0) — language
 *      from filename (en.i18n, fr.i18n, …). app.i18n is ignored.
 *   2. apps/{identity}/i18n/my_very_own.i18n (override_level=2) — stored
 *      under target_lang (not "my_very_own").
 *   3. {facade_home}/my_very_own.i18n        (override_level=1) — same;
 *      facade_home is parent of blueprint_dir. Also checks
 *      {global_i18n_dir}/my_very_own.i18n for pack-dir layouts.
 * blueprint_dir is the base dir (e.g. ~/.facade/apps).
 * global_i18n_dir is the global pack dir (e.g. ~/.facade/i18n) or NULL.
 * target_lang is the active language for my_very_own rows (NULL → "en").
 * Returns total entries imported, or -1 on error. */
int i18n_import_app_sources(facade_store_t *store, const char *blueprint_dir,
                            const char *app_identity,
                            const char *global_i18n_dir,
                            const char *target_lang);

#endif /* FACADE_I18N_H */
