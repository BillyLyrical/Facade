# Per-App Identity Directories

> Status: Proposal
> Date: 2026-07-12

## Problem

Apps need per-app state: blueprints, config, i18n overrides, cache. Currently
this is split between the DB (blueprints, logic_registrations) and the
filesystem (blueprint files). The split is inconsistent and there's no clear
ownership model.

## Solution: App Identity Directories

Every app gets a directory under `~/.masque/` keyed by its computed identity:

```
~/.masque/
├── apps/
│   ├── groucho=a3f2b/
│   │   ├── blueprints/       # versioned .masque files
│   │   ├── config            # per-app key-value overrides
│   │   ├── i18n/
│   │   │   ├── app.i18n           # developer's translations (multi-lang)
│   │   │   └── my_very_own.i18n   # user's personal overrides for this app
│   │   └── cache/            # parsed trees, compiled styles
│   ├── chieftan=56423/
│   │   └── ...
│   └── calculator=abc12/
│       └── ...
├── style/                    # central stylesheet repository (by type)
│   ├── masque-kv/            # generic key=value
│   ├── gtk3/                 # GTK CSS
│   ├── qt/                   # Qt Style Sheets
│   └── css/                  # HTML/CSS
├── i18n/                     # personal/global translation overrides
│   └── my_very_own.i18n      # user's own translations (all languages)
├── db/
│   └── masque.db             # central DB (cross-app queries, global state)
├── sock/
├── log/
└── config                    # global config
```

## i18n Naming

Three layers, each with a clear role:

| Layer | Location | Role | Edited by |
|-------|----------|------|-----------|
| App source | `apps/{identity}/i18n/app.i18n` | Developer ships this | Developer |
| Personal | `~/.masque/i18n/my_very_own.i18n` | User's own overrides | User (groucho) |
| App personal | `apps/{identity}/i18n/my_very_own.i18n` | Per-app user overrides | User (groucho) |
| Runtime | DB `i18n_resolved` VIEW | Fast interpolation cache | Masqued (imported) |

**`app.i18n`** — named for what it is (this app's translations), not which
language. The file is a portable `.i18n` format containing all languages
the app ships. Example:

```
# apps/groucho=a3f2b/i18n/app.i18n
Cancel = Annuler
Save = Sauvegarder
```

**`my_very_own.i18n`** — user's personal translation overrides. Can live in:
- `~/.masque/i18n/my_very_own.i18n` — global personal (overrides all apps)
- `apps/{identity}/i18n/my_very_own.i18n` — app-specific personal (overrides just this app)

Example:
```
# ~/.masque/i18n/my_very_own.i18n (global)
Cancel = Ne pas annuler

# apps/groucho=a3f2b/i18n/my_very_own.i18n (app-specific)
Cancel = Fermer
```

**`.i18nz`** — zip file of `.i18n` files. App ships this for multi-language
support. Masqued extracts on import.

**DB `i18n` table + `i18n_resolved` VIEW** — the hot path. i18n interpolation
runs per-widget render, needs μs lookups. Files are imported into DB at
registration time and on explicit reimport from groucho.

### Resolution order (runtime)

```
1. DB i18n_resolved VIEW (merged from all sources)
2. Source string as-is (no translation found)
```

### Import order (at registration or reimport)

```
1. App source:      apps/{identity}/i18n/app.i18n        (override_level=0)
2. App personal:    apps/{identity}/i18n/my_very_own.i18n (override_level=2)
3. Global personal: ~/.masque/i18n/my_very_own.i18n      (override_level=1)
4. Global DB:       translations table                    (shared across apps)
```

App personal wins over global personal wins over app source.
All land in `i18n` table with `app_identity` scoping.
VIEW `i18n_resolved` picks the winner per (symbol, language, scope).

## What Goes Where

### DB (`masque.db`)

The DB holds **cross-app, relational, query-heavy** data, plus **runtime
caches** that need fast lookups:

| Table | Purpose | Why DB |
|-------|---------|--------|
| `blueprints` | Pin a specific file for (identity, name) | Indexed lookup by composite key |
| `logic_registrations` | Map app → facade | Cross-app query, admin management |
| `facades` | Registered renderers | Global registry, referenced by many apps |
| `user_prefs` | Per-facade settings | Shared across apps using same facade |
| `translations` | Global i18n strings | Shared across all apps |
| `i18n` | Runtime translation cache | **μs lookups for interpolation** |
| `i18n_resolved` | VIEW: precedence merge | Picks winner per (symbol, lang, scope) |
| `broker_config` | Global masqued settings | System-wide |
| `recent_apps` | Usage tracking | Cross-app analytics |

### App Directory (`apps/{identity}/`)

The app directory holds **per-app, file-oriented, versionable** data:

| Path | Purpose | Why file |
|------|---------|----------|
| `blueprints/` | Versioned `.masque` files | Files *are* the content |
| `config` | Per-app key-value overrides | Editable by user, versionable |
| `i18n/app.i18n` | App translation source (multi-lang) | Developer-authored, portable |
| `i18n/my_very_own.i18n` | Personal overrides for this app | User-authored, app-scoped |
| `cache/` | Parsed trees, compiled styles | Regenerable, disposable |

### Personal Overrides (`~/.masque/i18n/`)

Global-scope user translations, not tied to any app:

| Path | Purpose |
|------|---------|
| `my_very_own.i18n` | User's own translations for all apps |

These override app-specific translations for all apps. Use case: user
disagrees with an app's translation of "Cancel" and wants their own.

App-specific personal overrides live in `apps/{identity}/i18n/my_very_own.i18n`
and only affect that app. App-specific personal wins over global personal.

## i18n Schema

```sql
-- Raw i18n entries with override levels
CREATE TABLE i18n (
    symbol TEXT NOT NULL,
    language TEXT NOT NULL,
    output_string TEXT NOT NULL,
    app_identity TEXT,      -- NULL = global, 'groucho=a3f2b' = app-scoped
    override_level INT,     -- 0=app source, 1=global personal, 2=app personal
    PRIMARY KEY (symbol, language, app_identity)
);

-- Precedence merge VIEW: picks highest override_level per scope
CREATE VIEW i18n_resolved AS
SELECT i.symbol, i.language, i.output_string, i.app_identity
FROM i18n i
INNER JOIN (
    SELECT symbol, language, app_identity, MAX(override_level) as lvl
    FROM i18n
    GROUP BY symbol, language, app_identity
) best ON i.symbol = best.symbol
      AND i.language = best.language
      AND i.app_identity = best.app_identity
      AND i.override_level = best.lvl;

-- Runtime lookup (μs)
SELECT output_string FROM i18n_resolved
WHERE symbol = ? AND language = ?
  AND (app_identity = ? OR app_identity IS NULL)
ORDER BY app_identity DESC NULLS LAST
LIMIT 1;
```

### Import mapping

| File | `app_identity` | `override_level` |
|------|----------------|------------------|
| `apps/{id}/i18n/app.i18n` | `{id}` | 0 |
| `~/.masque/i18n/my_very_own.i18n` | NULL | 1 |
| `apps/{id}/i18n/my_very_own.i18n` | `{id}` | 2 |

## Resolution Order

### Config

```
1. App-specific override (apps/{identity}/config)
2. Global config (~/.masque/config)
3. Built-in default
```

### i18n (runtime)

```
1. DB i18n_resolved VIEW (merged from app + personal + global)
2. Source string as-is
```

The `i18n` table stores raw entries with override levels.
The `i18n_resolved` VIEW computes the winner per (symbol, language, scope).
Lookup: `SELECT output_string FROM i18n_resolved WHERE symbol=? AND language=? AND (app_identity=? OR app_identity IS NULL) ORDER BY app_identity DESC NULLS LAST LIMIT 1`

### Styles

Stylesheets are stored centrally by type, not per-app:

```
~/.masque/style/
├── masque-kv/           # generic key=value stylesheets
│   ├── default.mkv
│   └── modern.mkv
├── gtk3/                # GTK CSS stylesheets
│   ├── dark.css
│   └── light.css
├── qt/                  # Qt Style Sheets
│   └── fusion.qss
└── css/                 # HTML/CSS stylesheets
    └── minimal.css
```

#### Facade dialect priorities

Each facade announces what style formats it understands, in priority order.
Sent at FACE_HELLO time via the capabilities message:

| Facade | Dialects | Notes |
|--------|----------|-------|
| veneer (GTK3) | `[CSS, MASQUE_KV]` | Wants GTK CSS, falls back to generic |
| rapture (Raylib) | `[MASQUE_KV]` | Only understands generic |
| waxeye | `[MASQUE_KV]` | Only understands generic |
| Qt facade | `[QSS, MASQUE_KV]` | Wants QSS, falls back to generic |

#### DB mapping

The user chooses which stylesheet goes with which facade (+ optionally which app).
Stored in `style_prefs` table:

```sql
CREATE TABLE style_prefs (
    facade_id TEXT NOT NULL,
    app_identity TEXT,          -- NULL = global (all apps), otherwise app-specific
    stylesheet_path TEXT NOT NULL,
    PRIMARY KEY (facade_id, app_identity)
);
```

File extension determines dialect: `.css` → CSS, `.mkv` → MASQUE_KV, `.qss` → QSS.

#### Resolution order

1. Per-app style for this facade (app_identity set)
2. Global style for this facade (app_identity IS NULL)
3. Facade's built-in default

Masqued checks if the resolved file's dialect is in the facade's priority list.
If not, falls back to next option.

#### Hot reload

Masqued sends `MSG_CONFIG` (opcode 35) when stylesheet changes:
- User changes stylesheet in groucho
- File modified on disk (mtime check)

Format: same as style in NEW_SURFACE — `(dialect, content)`.
Facade receives via `on_config` callback, parses with appropriate handler.

## Config Format

`apps/{identity}/config` is INI format, `[prefs]` section:

```ini
[prefs]
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
language = fr
fallback = fr, en
```

Masqued reads this file on session setup and merges with DB prefs.
File overrides DB (user edited in file wins over DB pin).

## Cache

`apps/{identity}/cache/` holds regenerable artifacts:
- Parsed widget trees (before emit)
- Compiled masque-kv → binary stylesheets
- Font metrics, layout caches

Cache is **disposable** — deleted on `tools/clean.sh` or when source
files change (checksum comparison).

## Groucho Integration

Groucho gains an App Config section:

```
App Config
─────────────────────────────────────
App: [groucho=a3f2b ▼]

[prefs]
  font:    [/usr/share/fonts/...]
  font_size: [14]
  language:  [fr]

[i18n]
  App source (app.i18n)           [Edit] [Reimport → DB]
  App personal (my_very_own.i18n) [Edit] [Reimport → DB]
  Global personal                 [Edit] [Reimport → DB]
  DB entries: 47 strings          [View] [Clear cache]

[styles]
  [default.mkv] [Edit] [Delete]

[cache] [Clear]
```

## Migration

### Phase 1: Restructure directories

1. Create `~/.masque/apps/` and `~/.masque/i18n/`
2. Move `~/.masque/blueprints/` → `~/.masque/apps/{identity}/blueprints/`
3. Update `bp_resolve()` and `bp_dir_for_app()` to use new paths

### Phase 2: Per-app config

4. Add config file reader to blueprint module
5. Merge app config with global config at session setup
6. Update groucho to show/edit per-app config

### Phase 3: i18n pipeline

7. Add `app.i18n` reader (parse `.i18n` format)
8. Add `.i18nz` extractor (unzip to temp, import each `.i18n`)
9. Add import pipeline: file → DB `i18n` table (with identity + override_level)
10. Create `i18n_resolved` VIEW for precedence merge
11. Update i18n module to query `i18n_resolved` with identity filter
12. Add `~/.masque/i18n/my_very_own.i18n` personal override import
13. Add `apps/{identity}/i18n/my_very_own.i18n` app-specific personal import

### Phase 4: Styles

14. Add app styles directory scanning
15. Update stylesheet loading to check app styles before global

### Phase 5: Cache

16. Define cache invalidation rules
17. Add cache directory management

## Open Questions

- Should `app.i18n` contain all languages or one per file?
  → All languages in one file. Developer ships one file, simpler to maintain.
  → Or ship `.i18nz` (zip of `.i18n` files) for multi-language support.
  → Import step parses and splits by language into DB rows.

- How do we scope i18n DB entries to an app?
  → `app_identity` column + `override_level` column.
  → VIEW `i18n_resolved` picks winner per (symbol, lang, scope).
  → NULL identity means global (from `translations` table or personal overrides).

- Identity directory cleanup on uninstall?
  → Groucho "Uninstall" button removes the directory.
  → Or orphan detection: directories with no matching DB entries flagged.

- What about apps that share blueprints?
  → Different paths → different identities → separate directories.
  → Correct — they're different apps even if they share code.

- Why `my_very_own.i18n` instead of `{lang}.i18n`?
  → Avoids confusion with language codes (e.g. `my` = Burmese).
  → Single file for all languages, not per-language files.
  → Clear intent: "this is MY override, not a language definition".
