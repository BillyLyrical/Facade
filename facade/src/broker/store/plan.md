# store — SQLite Database Module

## Overview

Domain modules that own their schema. Each `.c` file owns `CREATE TABLE` + migrations + CRUD + iteration for its tables. `store.c` is the core skeleton.

**Key principle**: Only facaded links to store code. Apps communicate via IPC.

## File Layout

```
store/
├── store.h       # Public API (all store_* functions)
├── store.c       # Core: struct, accessors, store_open() calls each schema_*(), store_close()
├── blueprint.c   # blueprints — schema + CRUD + foreach + save
├── face.c      # faces + logic_registrations + user_prefs + style_prefs + surfaces + broker_config + recent_apps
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
facade_store_t *store_open(const char *db_path) {
    /* open db, set pragmas */
    schema_blueprints(db);   /* blueprint.c */
    schema_faces(db);      /* face.c */
    schema_i18n(db);         /* i18n.c */
    schema_cache(db);        /* cache.c */
    schema_font(db);         /* font.c */
    return s;
}
```

Migrations live next to the code that uses them. Adding a new table = one new .c file.

### Internal accessors

```c
sqlite3 *store_db(facade_store_t *s);     /* get db pointer */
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

### face.c

| Table | PK | Notes |
|-------|----|----|
| `faces` | `(id)` | |
| `logic_registrations` | `(logic_name)` | |
| `user_prefs` | `(face_id, key)` | `face_id` is a **scope** key. `*` = user (language chain lives here). Other values = legacy face/app scopes; language/fallback rows outside `*` are deleted on open. |
| `style_prefs` | `(face_id, app_identity)` | |
| `surfaces` | `(surface_id)` | |
| `broker_config` | `(key)` | |
| `recent_apps` | `(id)` | AUTOINCREMENT |

### i18n.c

| Table | PK | Notes |
|-------|----|----|
| `translations` | `(source_lang, target_lang, source_string)` | |
| `i18n` | `(symbol, language, app_identity, override_level)` | Layer 4: level 3 = interactive override (`store_i18n_set_override` / `clear_override`) |
| `i18n_resolved` | VIEW | Picks highest override_level per scope |

### cache.c

| Table | PK | Notes |
|-------|----|----|
| `cache_entries` | `(app_identity, source_path)` | Checksum-based invalidation |

### font.c

| Table | PK | Notes |
|-------|----|----|
| `font_types` | `(face, theme, app, type)` | Global defaults use NULL for face/theme/app |

Maps the 9 standard font types (sans, serif, mono, display, small, cursive, led, pixel, system) to font file paths. Apps like fonzie read/write these via admin commands. Per-face and per-app overrides are schema-ready but not yet used — current queries filter on `face IS NULL AND theme IS NULL AND app IS NULL` for global defaults.

## Implementation Notes

- All SQL uses prepared statements (`sqlite3_prepare_v2` + bind)
- All writes are `INSERT OR REPLACE` (upserts)
- Tables created with `CREATE TABLE IF NOT EXISTS`
- Timestamps via `datetime('now')` (ISO 8601)
- `blueprint.c` has `mkdir_p()` for `store_blueprint_save()`
- Default DB path: `~/.facade/db/facade.db`
- Blueprint files at `~/.facade/apps/{identity}/blueprints/`

## Verification

1. `make -C facade/src/facaded/store` — all .o compile
2. `make -C facade/tests/facaded_store test` — 54/54 pass
3. `make -C facade/src/facaded` — facaded binary links
4. `make -C facade/tests/blueprint test` — 35/35 pass
5. `make -C facade/tests/cache test` — 21/21 pass
