#ifndef MASQUE_I18N_IMPORT_H
#define MASQUE_I18N_IMPORT_H

#include "../store/store.h"

/* Parse a .i18n file and load into store (unscoped) */
int i18n_import_file(masque_store_t *store, const char *path,
                     const char *lang);

/* Parse a .i18n file with scoped storage (app_identity + override_level).
 * lang is the language code (e.g. "en", "fr"). If NULL, derived from filename. */
int i18n_import_file_scoped(masque_store_t *store, const char *path,
                            const char *lang,
                            const char *app_identity, int override_level);

/* Import all .i18n files from a directory */
int i18n_import_dir(masque_store_t *store, const char *dir,
                    const char *app_identity, int override_level);

/* Extract .i18nz zip to temp dir and import each .i18n file */
int i18n_import_zip(masque_store_t *store, const char *zip_path,
                    const char *app_identity, int override_level);

/* Extract language code from filename: "fr.i18n" → "fr", "en-GB.i18n" → "en-GB" */
const char *i18n_lang_from_filename(const char *path);

/* Export store translations to a .i18n file */
int i18n_export_file(masque_store_t *store, const char *path,
                     const char *lang);

/* Read [about] metadata from a .i18n file */
int i18n_read_about(const char *path, char *title, int title_cap,
                    char *desc, int desc_cap);

/* Validate UTF-8 encoding of a buffer */
int i18n_validate_utf8(const char *buf, int len);

#endif /* MASQUE_I18N_IMPORT_H */
