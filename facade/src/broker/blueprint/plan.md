# blueprint — Blueprint Resolution Module

## Purpose

Handles finding and loading `.face` blueprint files for app sessions.
Replaces the inline resolution logic that was scattered across session.c.

## Resolution Pipeline

When an app registers with a blueprint name, this module resolves the actual
text through a layered pipeline:

```
1. Inline text     — app sent raw .face text directly
2. DB pin          — (app_identity, bp_name) → pinned file path → read file
                     → verify SHA256 checksum, re-read + update if mismatch
3. Filesystem scan — {blueprint_dir}/{identity}/{bp_name}=*.face, last lex wins
4. NULL            — no blueprint found (caller sends error)
```

Priority: user (DB) > convention (filesystem) > app (inline) > error.

## Filesystem Layout

```
~/.facade/apps/{identity}/blueprints/{bp_name}={version}.face
```

Examples:
```
~/.facade/apps/groucho=4f8bc8c4/blueprints/admin=v0.1.face
~/.facade/apps/groucho=4f8bc8c4/blueprints/main=v2.0.face
~/.facade/apps/chieftan=a1b2c3d4/blueprints/calc=v1.0.face
```

Version naming is human-readable, not functional. The DB is the authority.
Filesystem fallback is for first-run before the user has configured pins.

Lexicographic sort: `admin=v0.1` < `main=v1.0` < `main=v2.0`. Last wins.
Users can verify with `ls -1`.

## Checksum Verification

The DB stores a SHA256 checksum of the pinned blueprint file. On resolution:
1. Read file at pinned path
2. Compute SHA256 of file contents
3. Compare with stored checksum
4. If mismatch: log warning, update checksum in DB (file changed on disk)
5. Return file text regardless (best-effort verification)

Checksums are computed by `sha256.h` (header-only, self-contained SHA256).

## API

```c
/* Resolve blueprint text. Returns malloc'd text (caller frees), or NULL. */
char *bp_resolve(facade_store_t *store, const char *blueprint_dir,
                 const char *app_identity, const char *bp_name,
                 const char *bp_inline);

/* Get per-app face from logic_registrations. Returns malloc'd string or NULL. */
char *bp_app_face(facade_store_t *store, const char *app_name);
```

## Files

```
blueprint/
├── blueprint.h    # Public API — resolution, identity, config, stylesheets
├── blueprint.c    # Resolution pipeline + filesystem scan + SHA256 verify
├── identity.c     # bp_compute_identity — /proc/pid/exe → identity_hash.h
├── cache.h        # Cache API — get-or-regenerate, clear
├── cache.c        # Checksum-based cache invalidation
├── Makefile
└── plan.md        # This file
```

## Identity

`bp_compute_identity(name, pid)` resolves `/proc/{pid}/exe` and formats
`name=hash[0:8]` via **`facade/src/identity_hash.h`** (SHA-256 of path, 8 hex).
Same header is included by `tools/facade-identity` — one source of truth.
Fallback when exe unavailable: `name=00000000` + warn.

## Cache

Checksum-based invalidation. Cache key = SHA256 of source content (8 hex chars).
Entries stored as files: `cache/{key}/{key}.{type}`.

`cache_get_or_regenerate()`:
1. Compute SHA256 of source file
2. Look up entry in DB `cache_entries` table
3. If checksum matches → return cached file contents (cache hit)
4. If no entry or mismatch → call `regenerate_cb`, store result (cache miss)

`cache_clear()`: removes all cache entries for an app (files + DB rows), or all apps if identity is NULL.

Admin command: `MSG_CMD_CLEAR_CACHE` (opcode 61) — clears cache via groucho.

## Integration

session.c calls `bp_resolve()` in the FACE_HELLO handler to get blueprint text,
then continues with parse → validate → i18n → emit as before.

session.c calls `bp_app_face()` in the REGISTER handler to determine which
face to spawn for the session.
