#ifndef MASQUE_BLUEPRINT_H
#define MASQUE_BLUEPRINT_H

#include "../store/store.h"

/* Compute app identity from name and PID.
 * Resolves /proc/{pid}/exe to get the full path, then hashes it.
 * Returns malloc'd string "name=hash[0:5]" (caller frees), or NULL on error. */
char *bp_compute_identity(const char *app_name, int app_pid);

/* Resolve blueprint text for a session.
 *
 * Pipeline (in priority order):
 *   1. Inline text from app (bp_inline) — used as-is
 *   2. DB pin — (identity, bp_name) → file path → read file
 *   3. Filesystem scan — {blueprint_dir}/{identity}/{bp_name}=*.masque, last lex wins
 *
 * identity is "app_name=hash[0:8]" format.
 * Returns malloc'd text (caller frees), or NULL if not found. */
char *bp_resolve(masque_store_t *store, const char *blueprint_dir,
                 const char *app_identity, const char *bp_name,
                 const char *bp_inline);

/* Get per-app facade from logic_registrations.
 * Returns malloc'd facade name (caller frees), or NULL if not registered. */
char *bp_app_facade(masque_store_t *store, const char *app_name);

#endif /* MASQUE_BLUEPRINT_H */
