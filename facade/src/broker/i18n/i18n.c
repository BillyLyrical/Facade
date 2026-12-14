/* i18n.c */
/* Standalone i18n module — wraps store translations for blueprint pipeline */

#define _POSIX_C_SOURCE 200809L
#include "i18n.h"
#include "import.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_TRANSLATION 512

struct facade_i18n {
	facade_store_t *store;
	char           *source_lang;
	char           *target_lang;
	char           *app_identity;
};

/* --- Lifecycle --- */

facade_i18n_t *i18n_create(facade_store_t *store) {
	facade_i18n_t *i = calloc(1, sizeof(*i));
	if (!i) return NULL;
	i->store = store;
	i->source_lang = strdup("en");
	i->target_lang = strdup("en");
	return i;
}

void i18n_free(facade_i18n_t *i18n) {
	if (!i18n) return;
	free(i18n->source_lang);
	free(i18n->target_lang);
	free(i18n->app_identity);
	free(i18n);
}

/* --- Language --- */

void i18n_set_source_lang(facade_i18n_t *i18n, const char *lang) {
	if (!i18n || !lang) return;
	free(i18n->source_lang);
	i18n->source_lang = strdup(lang);
}

void i18n_set_target_lang(facade_i18n_t *i18n, const char *lang) {
	if (!i18n || !lang) return;
	free(i18n->target_lang);
	i18n->target_lang = strdup(lang);
}

void i18n_set_app_identity(facade_i18n_t *i18n, const char *identity) {
	if (!i18n) return;
	free(i18n->app_identity);
	i18n->app_identity = identity ? strdup(identity) : NULL;
}

const char *i18n_source_lang(const facade_i18n_t *i18n) {
	return i18n ? i18n->source_lang : "en";
}

const char *i18n_target_lang(const facade_i18n_t *i18n) {
	return i18n ? i18n->target_lang : "en";
}

/* --- Translation lookup (TranslationLookupFn compatible) --- */

static char g_translation_buf[MAX_TRANSLATION];

const char *i18n_lookup(const char *source_lang, const char *target_lang,
                        const char *string, void *ud) {
	facade_i18n_t *i18n = (facade_i18n_t *)ud;
	if (!i18n || !i18n->store || !string || !string[0])
		return NULL;

	/* Same language still checks DB (overrides), then NULL so Blueprint
	 * Translate can supply source-language strings. */
	const char *tgt = target_lang ? target_lang : i18n->target_lang;

	/* Try scoped i18n lookup (app identity + global, via VIEW) */
	if (i18n->app_identity) {
		if (store_i18n_get_scoped(i18n->store, string, tgt, i18n->app_identity,
		                           g_translation_buf, MAX_TRANSLATION) > 0) {
			return g_translation_buf;
		}
	}

	/* Fall back to unscoped i18n symbols */
	if (store_i18n_get(i18n->store, string, tgt,
	                   g_translation_buf, MAX_TRANSLATION) > 0) {
		return g_translation_buf;
	}

	/* Same language — no cross-lang direct pair; Blueprint map next */
	if (source_lang && tgt && strcmp(source_lang, tgt) == 0)
		return NULL;

	/* Try direct translations (src_string → dst_string) */
	const char *src = source_lang ? source_lang : i18n->source_lang;
	if (store_translation_get(i18n->store, src, tgt, string,
	                          g_translation_buf, MAX_TRANSLATION) > 0) {
		return g_translation_buf;
	}

	/* No translation found */
	return NULL;
}

/* --- Translate a tree --- */

int i18n_translate_tree(facade_i18n_t *i18n, FacadeTree *tree) {
	if (!tree) return -1;

	const char *src_lang = i18n ? i18n->source_lang : "en";
	const char *tgt_lang = i18n ? i18n->target_lang : "en";

	/* Always run: same-lang resolves DB overrides then Blueprint source;
	 * cross-lang resolves target then falls back to Blueprint. */
	TranslationLookupFn fn = i18n ? i18n_lookup : NULL;

	FacadeTree *result = facade_translate(tree, src_lang, tgt_lang, fn, i18n);
	(void)result;
	return 0;
}

/* --- Translate a single string --- */

const char *i18n_translate(facade_i18n_t *i18n, const char *src) {
	if (!i18n || !src || !src[0]) return src;
	return i18n_lookup(i18n->source_lang, i18n->target_lang, src, i18n);
}

/* --- Import pipeline --- */

static int file_exists(const char *path) {
	struct stat st;
	return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

int i18n_import_app_sources(facade_store_t *store, const char *blueprint_dir,
                            const char *app_identity,
                            const char *global_i18n_dir) {
	if (!store || !app_identity) return -1;

	int total = 0;
	char path[1024];

	/* 1. App source: apps/{identity}/i18n/app.i18n (override_level=0) */
	snprintf(path, sizeof(path), "%s/%s/i18n/app.i18n",
	         blueprint_dir ? blueprint_dir : "", app_identity);
	if (file_exists(path)) {
		int n = i18n_import_file_scoped(store, path, NULL, app_identity, 0);
		if (n > 0) total += n;
		log_info("i18n: imported app.i18n for %s: %d entries", app_identity, n);
	}

	/* 2. App personal: apps/{identity}/i18n/my_very_own.i18n (override_level=2) */
	snprintf(path, sizeof(path), "%s/%s/i18n/my_very_own.i18n",
	         blueprint_dir ? blueprint_dir : "", app_identity);
	if (file_exists(path)) {
		int n = i18n_import_file_scoped(store, path, NULL, app_identity, 2);
		if (n > 0) total += n;
		log_info("i18n: imported app my_very_own.i18n for %s: %d entries", app_identity, n);
	}

	/* 3. Global personal: {global_i18n_dir}/my_very_own.i18n (override_level=1) */
	if (global_i18n_dir) {
		snprintf(path, sizeof(path), "%s/my_very_own.i18n", global_i18n_dir);
		if (file_exists(path)) {
			int n = i18n_import_file_scoped(store, path, NULL, app_identity, 1);
			if (n > 0) total += n;
			log_info("i18n: imported global my_very_own.i18n for %s: %d entries",
			         app_identity, n);
		}
	}

	log_info("i18n: total imported %d entries for %s", total, app_identity);
	return total;
}
