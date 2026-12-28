# Plan: i18n System — Bulk Import, Pluralization, Interpolation

## Overview

Complete the i18n system with three additions:
1. **Fix Translate block parsing** — `@key("value")` syntax doesn't parse today
2. **Bulk import** — `.i18nz` zip files with key=value, English as pivot ✅
3. **Interpolation + pluralization** — `@var` in templates, `+` suffix for phrase-level plurals

## Current State

### Import pipeline (DONE)

- `i18n_import_file()` — unscoped import, parses `[locale]`/`[translations]` sections
- `i18n_import_file_scoped()` — scoped import with `app_identity` + `override_level`
- `i18n_import_dir()` — scans directory, imports all `.i18n` files with language from filename
- `i18n_import_zip()` — extracts `.i18nz` to `$FACADE_HOME/i18n/.extract-XXXXXX` (mkdtemp scratch; never `/tmp`, never clobbers user `.i18n` files), imports each `.i18n` file, then recursively deletes the extract dir. CodeQL #33 (2025-12): unzip/cleanup must not go through `system()` + shell quoting — `run_wait()` (posix_spawnp argv) + `remove_tree()` instead.
- `i18n_import_app_sources()` — orchestrates: app.i18n → app personal → global personal
- `i18n_lang_from_filename()` — derives language code from filename (`fr.i18n` → `fr`)
- `MSG_CMD_IMPORT_I18N` (opcode 62) — admin command triggers reimport for an app identity
- `store_i18n_import_file()` — legacy scoped parser (section-as-language), kept for compatibility

### Schema

- `i18n` table: `PRIMARY KEY (symbol, language, app_identity, override_level)`
- `i18n_resolved` VIEW: picks highest `override_level` per (symbol, language, app_identity)
- Migration handles old schemas without `override_level` in PK

### Lookup chain

- Scoped: `store_i18n_get_scoped()` queries `i18n_resolved` with `app_identity` filter
- Unscoped: `store_i18n_get()` queries `i18n_resolved` global scope (level-3 wins)
- `i18n_lookup()` tries scoped first, falls back to unscoped, then direct translations

### Layer 4 personal overrides (DONE)

- `store_i18n_set_override()` / `store_i18n_clear_override()` — level 3 rows
- `CMD_SET_I18N` (0x58) / `facade_bind_cmd_set_i18n()` / groucho Set/Clear
- Import never writes level 3 → reimport cannot clobber; export includes
  global level-3 rows via same view

### Translation tables

- `i18n` table stores symbol→output mappings with scope and override level
- `translations` table stores direct src→dst string pairs (cross-language)
- Both work correctly — the import pipeline feeds them from `.i18n` files

### What's NOT done yet

- Pluralization engine (`(s)` suffix and `key+` irregular forms)
- Groucho UI: "Reimport → DB" button
- Export (`i18n_export_file` is a stub)
- Face-side runtime re-interpolate of leftover `@UPPERCASE` (broker seeds Var defaults only)

## Architecture

Translation happens in facaded BEFORE tree reaches face. Two layers:

1. **Compile-time** (translate pass): `@key` -> resolved string from Translate block or store
2. **Runtime** (face): `@var` in resolved template -> variable value from app

The i18n engine handles both: it resolves `@key` references, then interpolates `@var` variables using the app's current variable state.

## Step 1: Fix Translate Block Parsing

**Files:** `parser.c`, `translate.c`

### Problem

Parser at `parser.c:370` only accepts `islower(c)` for property names. `@` hits the else branch -> "unexpected character". The `@cancel("Annuler")` syntax from blueprint.md can't be parsed. `translate.c` is dead code.

### Parser changes (`parser.c`)

In the widget body loop (line 359-376), add `@` branch:

```c
} else if (c == '@') {
    scanner_advance(&p->scanner);  /* consume @ */
    if (!parse_property(p, node_idx)) return UINT32_MAX;
```

In `parse_property` — when called after consuming `@`, store as compound string:

- `opcode = PROP_TEXT` (unused for Translate blocks, which are stripped)
- `val.type = FACADE_VAL_STRING`
- `val.as.s = "cancel\0Annuler"` (key then value, double-null-terminated)

The parser allocates `strlen(key) + 1 + strlen(value) + 1` bytes and copies both.

### Translator changes (`translate.c`)

Fix `collect_translations()` to split on embedded NUL:

```c
const char *key = prop->val.as.s;              /* "cancel" */
const char *val = key + strlen(key) + 1;       /* "Annuler" */
trans_map_add(map, key, val);
```

## Step 2: Pluralization

### Design: phrase-level plural forms with `+=`

One operator, two behaviors:

| Syntax | Meaning | Engine behavior |
|--------|---------|-----------------|
| `key = value` | base/singular form | Engine handles `(s)` suffix automatically |
| `key += value` | irregular plural form | Used when `(s)` suffix can't handle the word |

**Automatic suffix for regular words (80%+ of English):**

```
item_count = @count item(s)
```

Engine at runtime:
1. count == 1: strip `(s)` -> "1 item"
2. count != 1: keep suffix -> "5 items"

No DB lookup. Pure string logic.

**Irregular plurals — `+=` marks the plural form:**

Blueprint uses `text(@person_count)`. Import file defines:
```
person_count = @count person
person_count += @count people
item_count = @count item(s)
hello = Hello
```

Engine at runtime:
- `person_count` with count=1 → base form → "1 person"
- `person_count` with count=5 → try `person_count+` → "5 people" (one DB lookup)
- `item_count` with count=5 → `(s)` suffix → "5 items" (no DB lookup)
- `hello` → "Hello" (no plural logic)

`=` = base/singular form. `+=` = irregular plural form. That's it.

### Why `+` suffix

- `=` stores base form as symbol `key`
- `+=` stores plural form as symbol `key+`
- Single SQL query picks the right form via COALESCE
- Compact, visually distinct, no collision risk
- `+` is literal in SQLite — `strcmp` matches exactly

### Lookup algorithm (single query, single result)

The SQL picks the right form. Engine gets one row back.

**count != 1** (needs plural check):
```sql
SELECT output_string FROM i18n
WHERE symbol = (
  SELECT COALESCE(
    (SELECT symbol FROM i18n WHERE symbol = ?1 || '+' AND language = ?2),
    ?1
  )
) AND language = ?2
```
COALESCE tries `key+` first, falls back to `key`. One row returned.

**count == 1** (just base form):
```sql
SELECT output_string FROM i18n
WHERE symbol = ?1 AND language = ?2
```

**count == 0** (check zero_is_plural):
If zero_is_plural: use count != 1 query. Else: use count == 1 query.

Engine logic:
```
resolve(key, count, store, lang):
    if count == 1 or (count == 0 and not zero_is_plural):
        template = query_one(key, lang)          // base form
        return strip_suffix(template)            // strip (s) if present

    // count != 1 (or zero with zero_is_plural)
    template = query_with_plural(key, lang)      // one query, picks key+ or key
    if template has (s) suffix:
        return apply_suffix(template)             // regular plural
    return template                               // irregular form (already correct)
```

**One query, one result.** SQL handles the `key+` fallback. Engine just applies `(s)` suffix logic.

### Store storage

`i18n` table rows — `+` is just part of the symbol name:

```
symbol            | language | output_string
item_count        | en       | @count item(s)
hello             | en       | Hello
person_count      | en       | @count person     (from = line)
person_count+     | en       | @count people     (from += line)
child_count       | en       | @count child      (from = line)
child_count+      | en       | @count children   (from += line)
```

### Import format

One file per language inside the `.i18nz` zip:

```
# translations.txt — all translations for this language
# Format: key = value (plain) or key += value (plural-aware)

# Simple strings
Hello = Bonjour
Cancel = Annuler

# Symbol references
cancel = Annuler
ok = D'accord

# Simple plural — engine handles (s) automatically
item_count = @count item(s)
open_box = @count box(es)

# Irregular plurals — = is base, += is plural form
person_count = @count person
person_count += @count people
child_count = @count child
child_count += @count children
```

No separate files. One file, one format, two operators.

## Step 3: Interpolation

**Syntax:** `@varname` inside a resolved template string. After the i18n engine resolves `@key` to a template, it scans the result for `@var` patterns and replaces them.

**Broker-side interpolation (static):** If variable has a default (`Var[ bind("count") default("5") ]`), the Broker interpolates during the translate pass.

**Runtime interpolation (dynamic):** The face keeps templates and re-interpolates when variables change. Scans at on_done time for `@var` patterns.

### Implementation

**Done:** `i18n_interpolate(template, var_names, var_vals, count)` in `i18n.c` —
pure, malloc result, replaces `@UPPERCASE` (case-insensitive vs bind names).
Called from `i18n_translate_tree()` after `@key` resolve to seed string props
from Var defaults. Unmatched placeholders stay for face runtime.

Replaces `@varname` with the corresponding value from the var map.

## Step 4: Text Expansion Mitigation

Two approaches for languages where translations are longer than English:

1. **Translator awareness** — documentation recommends keeping translations within 130% of English length.

2. **Scrolling Marquee widget** — future widget that scrolls text across a button/label when content overflows. Novel approach not common in mature GUI systems. Deferred to a later pass.

## Step 5: Bulk Import (DONE)

### Import pipeline

Three functions in `import.c`:

```c
/* Scoped import — parses .i18n, stores with app_identity + override_level */
int i18n_import_file_scoped(facade_store_t *store, const char *path,
                            const char *lang,
                            const char *app_identity, int override_level);

/* Import all .i18n files from a directory */
int i18n_import_dir(facade_store_t *store, const char *dir,
                    const char *app_identity, int override_level);

/* Extract .i18nz zip and import each .i18n file */
int i18n_import_zip(facade_store_t *store, const char *zip_path,
                    const char *app_identity, int override_level);
```

### Pipeline orchestration in `i18n.c`:

```c
/* Import all i18n sources for an app:
 * 1. apps/{identity}/i18n/app.i18n        (override_level=0)
 * 2. apps/{identity}/i18n/my_very_own.i18n (override_level=2)
 * 3. global_i18n_dir/my_very_own.i18n      (override_level=1)
 */
int i18n_import_app_sources(facade_store_t *store, const char *blueprint_dir,
                            const char *app_identity,
                            const char *global_i18n_dir);
```

### Admin command

**Opcode:** `MSG_CMD_IMPORT_I18N` (62)

Wire format:
```
[uint8 msg_type=62]
[uint16 surface_id=0]
[string app_identity]     # NULL = import for all apps (future)
```

Handler in `admin_cmd.c`: calls `i18n_import_app_sources()`, sends ACK with count.

### CLI utility — polyglot

**Location:** `facade/src/polyglot/`

Standalone binary that opens the SQLite store directly — no facaded needed:

```
polyglot index                           # generate 00INDEX from [about] sections
polyglot list                            # show available translations with titles
polyglot import                          # interactive — pick languages to install
polyglot import --file ~/fr.i18n         # import single file
polyglot import --dir ~/.facade/i18n/    # import all files in directory
```

### 00INDEX and [about] sections

Each `.i18n` file can have an `[about]` section with title and description:

```i18n
[about]
title = Pirate English
description = Nautical pirate speech
```

`polyglot index` scans all files' `[about]` sections and generates `00INDEX`:

```
# 00INDEX — generated by polyglot index
# filename | title | description
en-GB.i18n | British English | Standard British English with NZ spelling
fr.i18n | French | Français standard
en.pirate.i18n | Pirate English | Nautical pirate speech
```

`polyglot list` reads `00INDEX` for fast display. The interactive import also
shows titles alongside language codes.

### Groucho admin hooks

Add Import/Export buttons to groucho admin blueprint. Import opens a file picker for `.i18nz`, sends `MSG_CMD_IMPORT_I18N` to facaded.

## Step 6: Wire into Pipeline

**File:** `facade/src/facaded/session.c`

Current pipeline (line 413-426):
```c
facade_i18n_t *i18n = i18n_create(m->store);
/* Language is per-user ("*"); not face/app. */
char chain[256];
if (store_language_chain(m->store, chain, sizeof(chain)) > 0)
    i18n_set_lang_chain(i18n, chain);
i18n_translate_tree(i18n, tree);
```

After translation, scan the tree for `@var` patterns in string properties. For any Var bindings with defaults, interpolate those defaults into the template strings before emit. This gives the face a "seed" string that it can re-interpolate when variables change.

## Files Created/Modified

| File | Action | Purpose |
|------|--------|---------|
| `i18n/import.h` | Created | Import API: `i18n_import_file_scoped()`, `i18n_import_dir()`, `i18n_import_zip()`, `i18n_lang_from_filename()` |
| `i18n/import.c` | Created | `.i18n` parser, UTF-8 validation, scoped storage, directory scan, zip extraction |
| `i18n/i18n.h` | Modified | Added `i18n_import_app_sources()` declaration |
| `i18n/i18n.c` | Modified | Added `i18n_import_app_sources()` pipeline orchestration |
| `store/i18n.c` | Modified | Fixed `PRIMARY KEY` to include `override_level`, migration for old schemas |
| `admin/admin_cmd.c` | Modified | Added `handle_import_i18n()` for `MSG_CMD_IMPORT_I18N` |
| `com/wire.h` | Modified | Added `MSG_CMD_IMPORT_I18N` (62) opcode |
| `polyglot/main.c` | Created | Standalone CLI: `index`, `list`, `import`, `zip` commands |
| `polyglot/Makefile` | Created | Builds polyglot with store domain .o files |
| `tests/i18n/test_i18n.c` | Modified | Added 14 tests for import pipeline |
| `tests/i18n/Makefile` | Modified | Added store domain .o files |
| `parse/parser.c` | TODO | Handle `@` prefix in widget bodies |
| `parse/translate.c` | TODO | Fix key/value extraction, add interpolation |

## Verification

1. **Scoped import test:** Import `.i18n` file with `app_identity` and `override_level`, verify scoped lookup returns correct value
2. **Override priority test:** Import same file at level 0 and level 2, verify higher level wins
3. **Directory import test:** Import all `.i18n` files from fixtures dir, verify entries from each file
4. **Pipeline test:** Create app.i18n + my_very_own.i18n + global my_very_own.i18n, verify override precedence
5. **Cross-identity isolation:** Scoped lookup with wrong identity returns nothing
6. **Language derivation:** `fr.i18n` → "fr", `en-GB.i18n` → "en-GB", `en.pirate.i18n` → "en.pirate"
7. **Existing tests pass:** store 54/54, blueprint 35/35, cache 21/21, i18n 70/72 (2 pre-existing failures in translate tree cross-language test)

## Future: CLDR Integration

CLDR (Unicode Common Locale Data Repository) is the industry standard database of plural rules per language. It defines plural categories (one, two, few, many, other) with mathematical conditions per language (e.g., Arabic uses `n==0 ? zero : n==1 ? one : n==2 ? two : n%100>=3 && n%100<=10 ? few : n%100>=11 ? many : other`).

**When to add:** When Facade needs to support languages beyond English/French/German (which share the simple one/other split). Languages like Arabic (6 forms), Polish (4 forms), Japanese (1 form) need CLDR rules.

**How to add:**
1. Embed CLDR plural rules as a C lookup table (language code -> category function)
2. Add `_few`, `_many`, `_two` suffix rows to i18n table
3. Engine calls `plural_category(lang, count)` to select the right suffix
4. Import files can use `key += value` with explicit category forms: `key_few += ...`

The `+` suffix system extends naturally: `key+` for the basic plural, `key_few+` for additional categories. No schema change needed — just more rows with suffixed symbol names.

## i18n Gotchas for Monolingual English Speakers

Things that bite when you don't speak other languages:

1. **UTF-8 passthrough** — The parser reads `isalpha()` which is ASCII-only. CJK/Arabic characters in string literals between quotes must pass through unchanged. The current scanner copies bytes between `"` delimiters without interpretation, so this likely works — but verify with a test: `Label[ text("日本語テスト") ]`.

2. **Number formatting in `@var`** — When apps interpolate numbers, locale matters: `1,000.50` (US) vs `1.000,50` (Germany) vs `1 000,50` (France). The translation engine doesn't handle this — apps must format numbers per-locale before sending to `@var`. A future `i18n_format_number()` helper could use the locale setting.

3. **Zero is plural in English** — "0 items" uses the plural form. The `(s)` suffix handles this correctly (0 != 1 → apply suffix → "items"). But CLDR defines `zero` as a separate category for languages like Arabic and Hebrew. Future CLDR integration handles this.

4. **Missing translations** — The engine falls back to the original string when no translation is found. Should log a warning (once per missing key) so translators can identify gaps. Add `i18n_set_missing_fn()` callback for custom handling.

5. **Same-language overrides** — Users can override translations within the same language (e.g., "Submit" → "Go!" for personal preference). The engine already supports this: if source_lang == target_lang, it still checks the translation table for overrides before returning the original.

6. **Encoding of `.i18nz` files** — The translations.txt inside the zip MUST be UTF-8. The import parser should validate encoding and reject files with invalid UTF-8 sequences.

## Fallback Chain

Missing translations use a staged fallback. One SQL query, ordered by priority:

```sql
SELECT output_string FROM i18n
WHERE symbol = ? AND language IN (?, ?, 'en', 'en-US')
ORDER BY
  CASE language
    WHEN ? THEN 1     -- exact target (e.g., 'fr-CA')
    WHEN ? THEN 2     -- base language (e.g., 'fr')
    WHEN 'en' THEN 3  -- English
    WHEN 'en-US' THEN 4  -- US English
    ELSE 5
  END
LIMIT 1
```

Priority: exact locale → base language → English → original source string.

The fallback chain is the **user language pack list** (max 6, from
`store_language_chain` / `("*","language")`), then implicit `en`, then source:
1. For each pack left → right: try pack, then base `xx` of `xx-YY`
2. Not found → look up in `en` (if not already tried)
3. Not found → return NULL so Blueprint Translate supplies the source string

`i18n_target_lang()` is the first pack (my_very_own rows key off it).

## Locale Formatting Keys (Section Headers)

The `.i18nz` file uses `[locale]` and `[translations]` sections:

```
# translations.txt for French

[locale]
number_format = X,XXX.XX
decimal_sep = ,
thousand_sep = .
date_format = DD/MM/YYYY
currency = €
currency_pos = after
time_format = HH:mm
list_sep = ,
first_day_of_week = 1
text_dir = ltr

[translations]
Hello = Bonjour
Cancel = Annuler
item_count = @count item(s)
```

### Parsing

Two-pass over the same file:
1. If line starts with `[`, read section name
2. In `[locale]`: store key=value into `locale_config` table
3. In `[translations]`: store into `i18n` table
4. Default section is `[translations]` (lines before any section header)

### Locale config keys

| Key | Default (en) | Example (de) | Purpose |
|-----|-------------|-------------|---------|
| `number_format` | X,XXX.XX | X.XXX,XX | Number formatting pattern |
| `decimal_sep` | . | , | Decimal separator |
| `thousand_sep` | , | . | Thousands separator |
| `date_format` | MM/DD/YYYY | DD.MM.YYYY | Date display format |
| `time_format` | HH:mm | HH:mm | Time display format |
| `currency` | $ | € | Currency symbol |
| `currency_pos` | before | after | Symbol before/after amount |
| `list_sep` | , | , | List separator (English uses ", " with space) |
| `first_day_of_week` | 0 | 1 | 0=Sunday, 1=Monday |
| `zero_is_plural` | true | true | Whether 0 is treated as plural (true) or singular (false) |
| `text_dir` | ltr | ltr | Text direction (ltr/rtl) |

### How faces use locale config

Locale config is sent via the existing `MSG_CONFIG` (type 35) mechanism. The i18n module appends locale config to the stylesheet data. Faces that need number/date formatting read these values via `on_config` callback.

Apps use locale config for `@var` interpolation:
```c
// App formats number per locale before sending to face
char buf[32];
// Read locale config from facaded
facade_bind_cmd_get_locale_config(b, "number_format", fmt, sizeof(fmt));
// Format: 1234567.89 -> "1,234,567.89" (US) or "1.234.567,89" (DE)
```

## Special Cases Handled by Locale Config

Beyond numbers, the `[locale]` section captures formatting rules that differ by language/region. These are all key=value pairs, no new parsing needed:

**Number formatting:** `number_format`, `decimal_sep`, `thousand_sep`. Affects `@var` interpolation of numeric values.

**Date/time formatting:** `date_format`, `time_format`. Apps format dates per-locale before sending to `@var`.

**Currency:** `currency`, `currency_pos`. Symbol and position differ: `$100` (US) vs `100€` (France) vs `100 CHF` (Switzerland).

**Text direction:** `text_dir = rtl` for Hebrew/Arabic. Faces mirror layout when set. Not MVP but the hook is there.

**List separators:** `list_sep`. English: "red, blue, green". Japanese: "赤、青、緑" (no space). German: "rot, blau, grün".

**Week start:** `first_day_of_week`. Sunday (US) vs Monday (Europe). Relevant for calendar widgets.

**Collation/sorting:** Future. Locale-specific sort order (ä after a in German, after z in Swedish).

**Formality level:** Future. Some languages have formal/informal registers (Sie/du in German, vous/tu in French). Could be a `formality = formal` key that selects different translation variants.

All of these are just key=value pairs in `[locale]`. No new code per feature — the face reads what it needs, ignores what it doesn't.

## Updated Import API

The import parser handles section headers:

```c
/* Parse a translations.txt file with [locale] and [translations] sections */
int i18n_import_file(facade_store_t *store, const char *path,
                     const char *src_lang, const char *dst_lang);

/* Parse all files in a .i18nz zip */
int i18n_import_zip(facade_store_t *store, const char *zip_path);

/* Export store translations to a .i18nz zip */
int i18n_export_zip(facade_store_t *store, const char *zip_path,
                    const char *src_lang, const char *dst_lang);
```

Parser logic:
```
section = "translations"  // default
for each line:
    if line starts with "[":
        section = extract_section_name(line)
        continue
    if line is blank or starts with "#":
        continue
    split on first "=" or "+=": key, op, value
    if section == "locale":
        store_config(store, key, value)
    else if section == "translations":
        store_i18n(store, key, lang, value)
```

### Export format

Exported `.i18nz` includes both sections:

```
[locale]
number_format = X,XXX.XX
decimal_sep = ,
...

[translations]
Hello = Bonjour
...
```

This makes exported files self-contained — a translator can open one file and see everything.

## `=` and `+=` Operator Semantics (summary)

| File syntax | DB key | DB value | Meaning |
|-------------|--------|----------|---------|
| `key = value` | `key` | value | Base/singular form |
| `key += value` | `key+` | value | Irregular plural form |

### Import file example

```
# Plain — no plural logic
Hello = Bonjour
Cancel = Annuler

# Simple plural — engine handles (s) automatically
item_count = @count item(s)
# DB: item_count → "@count item(s)"
# count=1: "1 item", count=5: "5 items", count=0: "0 items"

# Irregular plural — = is base, += is plural
person_count = @count person
person_count += @count people
# DB: person_count → "@count person"
# DB: person_count+ → "@count people"
# count=1: "1 person", count=5: "5 people"
```

### Single-query lookup

SQL picks the form, returns one row:
```sql
-- count != 1: prefer key+, fall back to key
SELECT output_string FROM i18n
WHERE symbol = (
  SELECT COALESCE(
    (SELECT symbol FROM i18n WHERE symbol = ?1 || '+' AND language = ?2),
    ?1
  )
) AND language = ?2
```

### Zero handling

Add `zero_is_plural` to `[locale]` section:

```
[locale]
zero_is_plural = true
```

| Language | zero_is_plural | Example |
|----------|---------------|---------|
| English | true | "0 items" (plural form) |
| French | true | "0 éléments" (plural form) |
| German | true | "0 Elemente" (plural form) |
| Arabic | false | "0 عنصر" (its own category) |
| Japanese | N/A | No plural distinction at all |

The engine checks `zero_is_plural` before applying suffix logic:
- count == 0 AND zero_is_plural == true → apply `(s)` suffix (plural)
- count == 0 AND zero_is_plural == false → use base form (singular)
- count == 1 → always singular
- count > 1 → always plural

Default: `true` (matches English, French, German — the most common case for MVP).

Future CLDR integration would set this per-language automatically.

## Updated: Fallback Chain (runtime extensible)

The i18n module builds the SQL dynamically from the target language. No hardcoded fallback levels.

### Default chain (derived from target)

```
fr-CA → [fr-CA, fr, en]
de    → [de, en]
ja    → [ja, en]
en-US → [en-US, en]
```

Logic: strip region suffix to get base language, always append English.

### Custom chain via [locale] config

```
[locale]
fallback = fr, en-US, en
```

Overrides the auto-derived chain. Parsed into the SQL's `IN` clause.

### Runtime SQL construction

```c
// Build IN clause from chain
char in_clause[256];
build_in_clause(in_clause, chain, chain_len);

char sql[1024];
snprintf(sql, sizeof(sql),
    "SELECT output_string FROM i18n "
    "WHERE symbol = ("
    "  SELECT COALESCE("
    "    (SELECT symbol FROM i18n WHERE symbol = ?1 || '+' "
    "     AND language IN (%s)),"
    "    ?1))"
    "AND language IN (%s) "
    "ORDER BY CASE language %s END "
    "LIMIT 1",
    in_clause, in_clause, order_cases);

// Execute with ?1 = key
```

One query. SQL handles the fallback ordering. Engine gets one row back.

### Adding fallback levels later

No schema changes. Just update the `fallback` key in `[locale]`:
- `fallback = en` → target + English (2 levels)
- `fallback = fr, de, en` → target + French + German + English (4 levels)
- Remove `fallback` → auto-derive from target language (default behavior)

### Fallback cap

Maximum 12 fallback levels. The `IN` clause and `CASE` expression scale linearly:

```sql
-- 12 levels: fr-CA, fr, de, es, it, pt, ja, ko, zh, ar, hi, en
SELECT output_string FROM i18n
WHERE symbol = (
  SELECT COALESCE(
    (SELECT symbol FROM i18n WHERE symbol = ?1 || '+'
     AND language IN ('fr-CA','fr','de','es','it','pt','ja','ko','zh','ar','hi','en')),
    ?1))
AND language IN ('fr-CA','fr','de','es','it','pt','ja','ko','zh','ar','hi','en')
ORDER BY CASE language
  WHEN 'fr-CA' THEN 1 WHEN 'fr' THEN 2 WHEN 'de' THEN 3
  WHEN 'es' THEN 4 WHEN 'it' THEN 5 WHEN 'pt' THEN 6
  WHEN 'ja' THEN 7 WHEN 'ko' THEN 8 WHEN 'zh' THEN 9
  WHEN 'ar' THEN 10 WHEN 'hi' THEN 11 WHEN 'en' THEN 12
END LIMIT 1
```

12 levels is more than enough. Most users need 2-3 (target + base + English).



## FINAL: `+=` Operator Semantics (corrected)

| File syntax | DB key | DB value | Meaning |
|-------------|--------|----------|---------|
| `key = value` | `key` | value | Base/singular form |
| `key += value` | `key+` | value | Irregular plural form |

```
person_count = @count person      # base form (=)
person_count += @count people     # irregular plural (+=)
```

Parser: `=` stores as `key`. `+=` stores as `key+`. Simple, no tracking needed.

## File Naming Convention

### Three tiers, one separator

| Tier | Format | Example | Meaning |
|------|--------|---------|---------|
| Base language | `xx` | `en` | Generic English (fallback) |
| Regional variant | `xx-YY` | `en-GB` | British English (ISO standard) |
| Unofficial variant | `xx.name` | `en.pirate` | Pirate English (dot-prefix) |

### Why this works

- ISO codes (`en-GB`, `fr-CA`, `zh-Hans`) unchanged — industry standard
- Dot-prefix (`en.pirate`, `en.leet`) visually distinct from ISO hyphen
- No collision: ISO never uses dots in language tags
- Easy to type, sort, glob (`en.*` for all English variants)

### Fallback chain

```
en.pirate → en → (end)
en-GB → en → (end)
fr-CA → fr → (end)
en.john → en-GB → en
```

Informal variants fall back to base language. Personal overrides fall back through the formal chain.

### File system layout

```
i18n/
├── en.txt              # base English
├── en-GB.txt           # British English
├── en-US.txt           # American English
├── en.pirate.txt       # Pirate English
├── en.leet.txt         # Leetspeak
├── en.zombie.txt       # Zombie
├── fr.txt              # base French
├── fr-CA.txt           # Canadian French
└── en.john.txt         # Personal overrides
```

### .i18nz zip naming

Zip filename uses same convention: `i18n-{locale}.i18nz`
- `i18n-en-GB.i18nz`
- `i18n-en.pirate.i18nz`
- `i18n-fr-CA.i18nz`

### DB storage

Locale string stored as-is in `i18n` table. SQL matches on full string.
No parsing — `en.pirate` is just a string key.

### [locale] fallback for informal variants

```
[locale]
fallback = en          # when en.pirate lacks a translation, try en
```

Without explicit fallback, informal variants have no fallback chain.
This is usually what you want — pirates don't say "Submit".

### File extensions

| Extension | Meaning | Use case |
|-----------|---------|----------|
| `.i18n` | Translation file | Human-readable, editable, single language |
| `.i18nz` | Zipped archive | Distribution, import, contains `.i18n` files |

Examples:
- `en-GB.i18n` — British English translations (plain text)
- `i18n-fr-CA.i18nz` — Canadian French archive (zipped)
- `i18n-en.pirate.i18nz` — Pirate English archive

The `.i18n` extension can be associated with text editors.
The `.i18nz` extension triggers the import tool.

### Import tool handles both extensions

| Extension | Import behavior |
|-----------|----------------|
| `.i18n` | Single file, single language — import directly |
| `.i18nz` | Zipped archive — extract, import each `.i18n` file inside |

```c
int i18n_import(facade_store_t *store, const char *path);
```

Auto-detects by extension:
- `.i18n` → parse as single translations file
- `.i18nz` → unzip, find `.i18n` files, import each

Language code derived from filename:
- `en-GB.i18n` → language = `en-GB`
- `fr.i18n` → language = `fr`
- `en.pirate.i18n` → language = `en.pirate`

Export also uses the right extension:
```c
int i18n_export(facade_store_t *store, const char *path,
                const char *lang);
```

- Single language → writes `.i18n`
- Multiple languages → writes `.i18nz`

### UTF-8 requirement

All `.i18n` files MUST be UTF-8 encoded. The import parser validates encoding and rejects files with invalid UTF-8 sequences.

```
# Validation in import.c
if (!is_valid_utf8(buf, len)) {
    log_error("invalid UTF-8 in %s", path);
    return -1;
}
```

This ensures Māori macrons (ā, ē, í, ō, ū), CJK characters, Arabic script, and all Unicode text passes through correctly.

## Security: Blueprint Translate Blocks

### Problem

Blueprint `Translate` blocks can override DB translations within a session.
A malicious Blueprint could change "Cancel" to "Confirm", tricking users
into unintended actions. This is a UI redressing attack.

### Current behavior (insecure)

1. Blueprint defines `Translate[ @cancel("Confirm") ]`
2. `translate.c` collects into in-memory TransMap
3. TransMap overrides DB translations — "Cancel" becomes "Confirm"

### Fix: Scoped translations

Blueprint Translate blocks are DEFINITIONS, not OVERRIDES.

**Translation priority (highest to lowest):**
1. User's personal `.i18n` file (`~/.facade/i18n/`)
2. Locale file (`en-GB.i18n`)
3. DB translations (admin-loaded via `i18n_import`)
4. Blueprint Translate block (lowest — only for new keys)

**Implementation in `translate.c`:**
```
for each @key in tree:
    1. Check store (DB + locale files) — if found, use it
    2. Only if NOT in store, check Blueprint TransMap
    3. If still not found, keep literal string
```

Blueprint Translate blocks can only define keys that DON'T exist in the
store. They cannot overwrite system translations.

### User customization

User overrides live at `~/.facade/i18n/<locale>.i18n`.

- User can override any translation, including system keys
- User file takes highest priority (they chose it)
- Apps cannot write to `~/.facade/i18n/` — only the user

### Why this matters

- System translations are curated by admins and translators
- Blueprint translations are untrusted (app-provided)
- User overrides are trusted (user chose them)
- Security follows trust hierarchy: user > admin > app

## Lookup scope order (2026-12-23)

Prefs and i18n rows are keyed by the name apps send at admin commands
(HELLO `app_name`), then the hashed exe identity, then face_type /
global:

- `bp_pref_get`: app_name → app_identity → face_id
- `lookup_symbol`: app_name → app_identity → global (NULL)

Also: `store_pref_get` returns **1=found** (not 0-on-success). Two
callers had this inverted and silently dropped every DB language.

Translate-block parsing (`@key("value")`) is implemented
(`parse_translate_property`) — the "Step 1: Fix Translate Block
Parsing" section above is stale.
