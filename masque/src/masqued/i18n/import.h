#ifndef MASQUE_I18N_IMPORT_H
#define MASQUE_I18N_IMPORT_H

#include "../store/store.h"

/* Parse a .i18n file and load into store */
int i18n_import_file(masque_store_t *store, const char *path,
                     const char *lang);

/* Export store translations to a .i18n file */
int i18n_export_file(masque_store_t *store, const char *path,
                     const char *lang);

/* Read [about] metadata from a .i18n file */
int i18n_read_about(const char *path, char *title, int title_cap,
                    char *desc, int desc_cap);

/* Validate UTF-8 encoding of a buffer */
int i18n_validate_utf8(const char *buf, int len);

#endif /* MASQUE_I18N_IMPORT_H */
