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

#endif /* MASQUE_I18N_H */
