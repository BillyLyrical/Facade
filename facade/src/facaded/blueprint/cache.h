#ifndef FACADE_CACHE_H
#define FACADE_CACHE_H

#include "../store/store.h"

/* Cache types */
#define CACHE_TYPE_PARSED_TREE  "parsed_tree"
#define CACHE_TYPE_COMPILED_STYLE "compiled_style"

/* Get or regenerate a cache entry.
 *
 * Checks if a valid cache entry exists for (app_identity, source_path):
 *   1. Look up entry in DB
 *   2. Compute SHA256 of source file
 *   3. If checksum matches → return cached data (caller frees)
 *   4. If no entry or mismatch → call regenerate_cb, store result, return it
 *
 * cache_dir is the base dir (e.g. ~/.facade/apps/{identity}/cache).
 * cache_type is "parsed_tree" or "compiled_style".
 * regenerate_cb receives source text, returns malloc'd cache data (or NULL).
 * regenerate_cb_ud is passed through to the callback.
 *
 * Returns malloc'd cache data (caller frees), or NULL on error. */
typedef char *(*cache_regenerate_fn)(const char *source_text, void *ud);

char *cache_get_or_regenerate(facade_store_t *s, const char *cache_dir,
                              const char *app_identity, const char *source_path,
                              const char *cache_type,
                              cache_regenerate_fn regenerate_cb, void *ud);

/* Clear all cache entries for an app, or all apps if app_identity is NULL.
 * Removes files from disk and DB entries. */
int cache_clear(facade_store_t *s, const char *app_identity);

#endif /* FACADE_CACHE_H */
