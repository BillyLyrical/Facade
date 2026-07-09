# masque-store — Database Store & Config Module Plan

## Overview

Two modules for masqued's internal persistent state:
1. **Config** (`src/config/`) — reads `~/.masque/config` for bootstrap settings (URI, DB path, admin whitelist)
2. **Store** (`src/store/`) — SQLite database for blueprints, facades, logic registrations, etc.

**Key principle**: Only masqued links to store code. Apps (logics, facades, admin) communicate with masqued via IPC — they cannot open the DB directly.

## Files to Create

### Config (`masque/src/config/`)

| File | Purpose |
|------|---------|
| `config.h` | Config struct and API |
| `config.c` | Parse `~/.masque/config` (INI-style) |
| `config_test.c` | Test driver |

### Store (`masque/src/store/`)

| File | Purpose |
|------|---------|
| `store.h` | Store struct and API |
| `store.c` | SQLite operations: init, CRUD, queries |
| `store_test.c` | Test driver |

## Database Schema

### Core Tables (v1)

#### blueprints
Registered `.masque` files. Composite PK: `(logic_name, name)`.

```sql
CREATE TABLE IF NOT EXISTS blueprints (
  logic_name  TEXT NOT NULL,
  name        TEXT NOT NULL,
  path        TEXT NOT NULL,
  source_lang TEXT DEFAULT 'en',
  created_at  TEXT DEFAULT (datetime('now')),
  PRIMARY KEY (logic_name, name)
);
```

#### facades
Registered UI rendering binaries.

```sql
CREATE TABLE IF NOT EXISTS facades (
  id                  TEXT PRIMARY KEY,
  path                TEXT NOT NULL,
  name                TEXT,
  capabilities_widget BLOB,
  capabilities_props  BLOB,
  is_default          INTEGER DEFAULT 0,
  created_at          TEXT DEFAULT (datetime('now'))
);
```

#### logic_registrations
Logic-to-blueprint-to-facade mappings.

```sql
CREATE TABLE IF NOT EXISTS logic_registrations (
  logic_name     TEXT PRIMARY KEY,
  blueprint_name TEXT,
  blueprint_path TEXT,
  facade_id      TEXT,
  auto_launch    INTEGER DEFAULT 0,
  created_at     TEXT DEFAULT (datetime('now'))
);
```

#### user_prefs
Per-facade preferences.

```sql
CREATE TABLE IF NOT EXISTS user_prefs (
  facade_id TEXT,
  language  TEXT DEFAULT 'en',
  PRIMARY KEY (facade_id)
);
```

#### translations
Direct string translations.

```sql
CREATE TABLE IF NOT EXISTS translations (
  source_lang   TEXT NOT NULL,
  target_lang   TEXT NOT NULL,
  source_string TEXT NOT NULL,
  target_string TEXT NOT NULL,
  is_global     INTEGER DEFAULT 0,
  PRIMARY KEY (source_lang, target_lang, source_string)
);
```

#### i18n
Symbol-based translations (`@key` references).

```sql
CREATE TABLE IF NOT EXISTS i18n (
  symbol        TEXT NOT NULL,
  language      TEXT NOT NULL,
  output_string TEXT NOT NULL,
  PRIMARY KEY (symbol, language)
);
```

#### surfaces
Runtime surface tracking (optional — may stay in-memory only).

```sql
CREATE TABLE IF NOT EXISTS surfaces (
  surface_id    INTEGER PRIMARY KEY,
  facade_id     TEXT NOT NULL,
  logic_pid     INTEGER,
  logic_name    TEXT,
  blueprint_name TEXT,
  created_at    TEXT DEFAULT (datetime('now'))
);
```

### Extended Tables (v2)

#### broker_config
Global broker settings (singleton key-value).

```sql
CREATE TABLE IF NOT EXISTS broker_config (
  key   TEXT PRIMARY KEY,
  value TEXT NOT NULL
);
```

#### recent_apps
MRU list.

```sql
CREATE TABLE IF NOT EXISTS recent_apps (
  id            INTEGER PRIMARY KEY AUTOINCREMENT,
  logic_name    TEXT NOT NULL,
  blueprint_name TEXT,
  facade_id     TEXT,
  last_used     TEXT DEFAULT (datetime('now')),
  use_count     INTEGER DEFAULT 1
);
```

## Data Structure

```c
typedef struct {
    sqlite3 *db;
    char *db_path;
} masque_store_t;
```

## Public API

```c
/* Lifecycle */
masque_store_t *store_open(const char *db_path);
void            store_close(masque_store_t *s);

/* Blueprints */
int store_blueprint_add(masque_store_t *s, const char *logic_name,
                        const char *name, const char *path, const char *lang);
int store_blueprint_remove(masque_store_t *s, const char *logic_name, const char *name);
int store_blueprint_count(masque_store_t *s);
int store_blueprint_get(masque_store_t *s, const char *logic_name,
                        const char *name, char *path_out, int path_cap);
int store_blueprint_save(masque_store_t *s, const char *logic_name,
                         const char *name, const char *text, const char *bp_dir);

/* Facades */
int store_facade_add(masque_store_t *s, const char *id, const char *path,
                     const char *name, int is_default);
int store_facade_remove(masque_store_t *s, const char *id);
int store_facade_count(masque_store_t *s);
int store_facade_get_default(masque_store_t *s, char *id_out, int id_cap,
                             char *path_out, int path_cap);
int store_facade_get(masque_store_t *s, const char *id, char *path_out, int path_cap);

/* Logic registrations */
int store_logic_register(masque_store_t *s, const char *logic_name,
                         const char *bp_name, const char *bp_path,
                         const char *facade_id, int auto_launch);
int store_logic_get(masque_store_t *s, const char *logic_name,
                    char *bp_name_out, int bp_name_cap,
                    char *facade_id_out, int facade_id_cap);
int store_logic_remove(masque_store_t *s, const char *logic_name);

/* User preferences */
int store_pref_get(masque_store_t *s, const char *facade_id,
                   const char *key, char *val_out, int val_cap);
int store_pref_set(masque_store_t *s, const char *facade_id,
                   const char *key, const char *val);

/* Translations */
int store_translation_add(masque_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src, const char *dst);
int store_translation_get(masque_store_t *s, const char *src_lang,
                          const char *dst_lang, const char *src,
                          char *dst_out, int dst_cap);

/* I18n symbols */
int store_i18n_add(masque_store_t *s, const char *symbol,
                   const char *lang, const char *output);
int store_i18n_get(masque_store_t *s, const char *symbol,
                   const char *lang, char *output_out, int output_cap);

/* Config */
int store_config_get(masque_store_t *s, const char *key, char *val_out, int val_cap);
int store_config_set(masque_store_t *s, const char *key, const char *val);

/* Recent apps */
int store_recent_add(masque_store_t *s, const char *logic_name,
                     const char *bp_name, const char *facade_id);
int store_recent_list(masque_store_t *s, char *buf, int buf_cap);
```

## Implementation Notes

- All SQL uses prepared statements (`sqlite3_prepare_v2` + bind) — no string interpolation
- All writes are `INSERT OR REPLACE` (upserts)
- Tables created with `CREATE TABLE IF NOT EXISTS` — safe to re-run
- Timestamps via `datetime('now')` — ISO 8601
- Uses `log.h` for error/info/debug logging
- Default DB path: `~/.masque/db/broker.db`
- Blueprint files on disk at `~/.masque/blueprints/{logic_name}/{name}.masque`

---

## Config Module (`src/config/`)

Reads `~/.masque/config` — INI-style key-value pairs for bootstrap.

### Config File Format

```ini
# ~/.masque/config
# Comments start with #

[broker]
listen = unix:///home/user/.masque/sock/broker.sock
db_path = /home/user/.masque/db/broker.db
blueprint_dir = /home/user/.masque/blueprints

[auth]
login = user
password = secret

[prefs]
# Comma-separated list of logic names allowed to send admin commands to masqued
# Default: denied (no admin access unless explicitly granted)
admin = chieftan,groucho
```

### Data Structure

```c
typedef struct {
    /* broker */
    char *listen_uri;
    char *db_path;
    char *blueprint_dir;
    /* auth */
    char *login;
    char *password;
    /* admin access */
    char *admin_list;  /* comma-separated list of allowed admin logic names */
} masque_config_t;
```

### Public API

```c
masque_config_t *config_load(const char *path);
void             config_free(masque_config_t *cfg);
const char      *config_get(masque_config_t *cfg, const char *section, const char *key);
int              config_admin_allowed(masque_config_t *cfg, const char *logic_name);
```

### Implementation Notes

- Simple INI parser: `[section]` headers, `key = value` pairs
- Comments: lines starting with `#`
- Whitespace trimmed around keys and values
- `config_load()` returns NULL on parse error (logs the error)
- `config_get()` returns NULL if key not found
- `config_admin_allowed()` returns 1 if logic_name is in admin list, 0 otherwise
- `config_load()` falls back to defaults if file missing:
  - `listen` → `unix://~/.masque/sock/broker.sock`
  - `db_path` → `~/.masque/db/broker.db`
  - `blueprint_dir` → `~/.masque/blueprints`
  - `admin_list` → empty (denied)

---

## Store Module (`src/store/`)

SQLite-based persistent storage for the broker.

## Implementation Order

1. **`config.h`** — config struct and API
2. **`config.c`** — INI parser
3. **`config_test.c`** — config tests
4. **`store.h`** — store types and API declarations
5. **`store.c`** — schema creation, CRUD operations
6. **`store_test.c`** — basic CRUD tests
7. **`Makefile`** — build rules for both modules

## Verification

### Config
1. `make -C masque/src/config` — compiles clean
2. `./config_test` — tests default fallback, file parsing, key lookup

### Store
1. `make -C masque/src/store` — compiles clean
2. `./store_test` — creates temp DB, runs CRUD tests, deletes temp DB
3. Test blueprint add/remove/get/count
4. Test facade add/remove/get/default
5. Test logic register/get/remove
6. Test pref get/set
7. Test translation add/get
8. Test i18n add/get
9. Test config get/set
10. Test recent apps add/list
