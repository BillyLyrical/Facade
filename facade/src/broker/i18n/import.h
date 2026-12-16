#ifndef FACADE_I18N_IMPORT_H
#define FACADE_I18N_IMPORT_H

#include "../store/store.h"
#include <stddef.h>

/* Parse a .i18n file and load into store (unscoped) */
int i18n_import_file(facade_store_t *store, const char *path,
                     const char *lang);

/* Parse a .i18n file with scoped storage (app_identity + override_level).
 * lang is the language code (e.g. "en", "fr"). If NULL, derived from filename. */
int i18n_import_file_scoped(facade_store_t *store, const char *path,
                            const char *lang,
                            const char *app_identity, int override_level);

/* Import all .i18n files from a directory */
int i18n_import_dir(facade_store_t *store, const char *dir,
                    const char *app_identity, int override_level);

/* Extract .i18nz zip to temp dir and import each .i18n file */
int i18n_import_zip(facade_store_t *store, const char *zip_path,
                    const char *app_identity, int override_level);

/* Extract language code from filename: "fr.i18n" → "fr", "en-GB.i18n" → "en-GB".
 * Writes into out (NUL-terminated); returns out. Caller owns the buffer (C3). */
char *i18n_lang_from_filename(const char *path, char *out, size_t out_sz);

/* Export store translations to a .i18n file */
int i18n_export_file(facade_store_t *store, const char *path,
                     const char *lang);

/* Read [about] metadata from a .i18n file */
int i18n_read_about(const char *path, char *title, int title_cap,
                    char *desc, int desc_cap);

/* Validate UTF-8 encoding of a buffer */
int i18n_validate_utf8(const char *buf, int len);

#endif /* FACADE_I18N_IMPORT_H */
