# blueprint — Blueprint Resolution Module

## Purpose

Handles finding and loading `.masque` blueprint files for app sessions.
Replaces the inline resolution logic that was scattered across session.c.

## Resolution Pipeline

When an app registers with a blueprint name, this module resolves the actual
text through a layered pipeline:

```
1. Inline text     — app sent raw .masque text directly
2. DB pin          — (app_name, bp_name) → pinned file path → read file
3. Filesystem scan — {blueprint_dir}/{app_name}/{bp_name}=*.masque, last lex wins
4. NULL            — no blueprint found (caller sends error)
```

Priority: user (DB) > convention (filesystem) > app (inline) > error.

## Filesystem Layout

```
~/.masque/blueprints/{app_name}/{bp_name}={version}.masque
```

Examples:
```
~/.masque/blueprints/groucho/admin=v0.1.masque
~/.masque/blueprints/groucho/main=v2.0.masque
~/.masque/blueprints/calculator/calc=v1.0.masque
```

Version naming is human-readable, not functional. The DB is the authority.
Filesystem fallback is for first-run before the user has configured pins.

Lexicographic sort: `admin=v0.1` < `main=v1.0` < `main=v2.0`. Last wins.
Users can verify with `ls -1`.

## API

```c
/* Resolve blueprint text. Returns malloc'd text (caller frees), or NULL. */
char *bp_resolve(masque_store_t *store, const char *blueprint_dir,
                 const char *app_name, const char *bp_name,
                 const char *bp_inline);

/* Get per-app facade from logic_registrations. Returns malloc'd string or NULL. */
char *bp_app_facade(masque_store_t *store, const char *app_name);
```

## Files

```
blueprint/
├── blueprint.h    # Public API
├── blueprint.c    # Resolution pipeline + filesystem scan
├── Makefile
└── plan.md        # This file
```

## Integration

session.c calls `bp_resolve()` in the FACE_HELLO handler to get blueprint text,
then continues with parse → validate → i18n → emit as before.

session.c calls `bp_app_facade()` in the REGISTER handler to determine which
facade to spawn for the session.
