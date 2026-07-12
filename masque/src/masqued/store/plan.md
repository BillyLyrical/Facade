# store — SQLite Database Module

## Overview

Domain modules that own their schema. Each `.c` file owns `CREATE TABLE` + migrations + CRUD + iteration for its tables. `store.c` is the core skeleton.

**Key principle**: Only masqued links to store code. Apps communicate via IPC.

## File Layout

```
store/
├── store.h       # Public API (all store_* functions)
├── store.c       # Core: struct, accessors, store_open() calls each schema_*(), store_close()
├── blueprint.c   # blueprints — schema + CRUD + foreach + save
├── facade.c      # facades + logic_registrations + user_prefs + style_prefs + surfaces + broker_config + recent_apps
├── i18n.c        # i18n + translations + i18n_resolved VIEW
├── cache.c       # cache_entries
├── font.c        # font type assignments
├── Makefile
└── plan.md
```

## Design

### Schema ownership

Each module exports `void schema_*(sqlite3 *db)` called by `store_open()`:

```c
masque_store_t *store_open(const char *db_path) {
    /* open db, set pragmas */
    schema_blueprints(db);   /* blueprint.c */
    schema_facades(db);      /* facade.c */
    schema_i18n(db);         /* i18n.c */
    schema_cache(db);        /* cache.c */
    schema_font(db);         /* font.c */
    return s;
}
```

Migrations live next to the code that uses them. Adding a new table = one new .c file.

### Internal accessors

```c
sqlite3 *store_db(masque_store_t *s);     /* get db pointer */
int      store_exec(sqlite3 *db, const char *sql);  /* exec SQL with error logging */
```

Domain modules use `store_db(s)` — they never touch the struct directly.

### Single public header

`store.h` declares all `store_*` functions. Consumers include one header. The header includes `<sqlite3.h>` so domain modules can use sqlite3 types.

## Tables by Module

### blueprint.c

| Table | PK | Notes |
|-------|----|----|
| `blueprints` | `(app_identity, bp_name)` | Migrated from `logic_name`-based schema |

### facade.c

| Table | PK | Notes |
|-------|----|----|
| `facades` | `(id)` | |
| `logic_registrations` | `(logic_name)` | |
| `user_prefs` | `(facade_id, key)` | Migrated from `(facade_id, language)` |
| `style_prefs` | `(facade_id, app_identity)` | |
| `surfaces` | `(surface_id)` | |
| `broker_config` | `(key)` | |
| `recent_apps` | `(id)` | AUTOINCREMENT |

### i18n.c

| Table | PK | Notes |
|-------|----|----|
| `translations` | `(source_lang, target_lang, source_string)` | |
| `i18n` | `(symbol, language, app_identity)` | Migrated to add `app_identity` + `override_level` |
| `i18n_resolved` | VIEW | Picks highest override_level per scope |

### cache.c

| Table | PK | Notes |
|-------|----|----|
| `cache_entries` | `(app_identity, source_path)` | Checksum-based invalidation |

### font.c

| Table | PK | Notes |
|-------|----|----|
| `font_types` | `(facade, theme, app, type)` | Global defaults use NULL for facade/theme/app |

Maps the 9 standard font types (sans, serif, mono, display, small, cursive, led, pixel, system) to font file paths. Apps like fonzie read/write these via admin commands. Per-facade and per-app overrides are schema-ready but not yet used — current queries filter on `facade IS NULL AND theme IS NULL AND app IS NULL` for global defaults.

## Implementation Notes

- All SQL uses prepared statements (`sqlite3_prepare_v2` + bind)
- All writes are `INSERT OR REPLACE` (upserts)
- Tables created with `CREATE TABLE IF NOT EXISTS`
- Timestamps via `datetime('now')` (ISO 8601)
- `blueprint.c` has `mkdir_p()` for `store_blueprint_save()`
- Default DB path: `~/.masque/db/masque.db`
- Blueprint files at `~/.masque/apps/{identity}/blueprints/`

## Verification

1. `make -C masque/src/masqued/store` — all .o compile
2. `make -C masque/tests/masqued_store test` — 54/54 pass
3. `make -C masque/src/masqued` — masqued binary links
4. `make -C masque/tests/blueprint test` — 35/35 pass
5. `make -C masque/tests/cache test` — 21/21 pass
