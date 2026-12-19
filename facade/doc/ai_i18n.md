# AI Guide — Writing i18n Translation Files

This document tells AI agents how to create, modify, and validate Facade
`.i18n` translation files.

## File Format

```i18n
[locale]
<key> = <value>

[translations]
<key> = <value>
<key> += <value>
```

Two sections. `[locale]` is metadata. `[translations]` is the actual
translations. Blank lines and `#` comments are ignored.

## Rules

1. **Encoding:** UTF-8. Always. No exceptions.
2. **No quotes around values.** Write `ok = OK`, not `ok = "OK"`.
3. **No trailing whitespace** on value lines.
4. **Keys are ASCII identifiers** — lowercase, underscores for spaces.
5. **Values are the translated text** — whatever the user sees on screen.
6. **One `=` per line** — the first `=` splits key from value.
7. **Comments start with `#`** — must be the first non-whitespace character.
8. **Section headers** are `[about]`, `[locale]`, and `[translations]` — nothing else.

## [about] Section

Optional metadata shown in `polyglot list`. Must come before `[locale]`.

```i18n
[about]
title = British English
description = Standard British English with NZ spelling conventions
```

| Key | Required | Description |
|-----|----------|-------------|
| `title` | Yes | Human-readable language name |
| `description` | Yes | One-line description of the dialect |

If `[about]` is missing, the file still works — polyglot just can't show a
description. Run `polyglot index` to regenerate `00INDEX` after adding `[about]`.

## [locale] Section

Must come first. Defines formatting for the language.

```i18n
[locale]
number_format = X,XXX.XX
decimal_sep = .
thousand_sep = ,
date_format = DD/MM/YYYY
time_format = HH:mm
currency = $
currency_pos = before
list_sep = ,
first_day_of_week = 1
zero_is_plural = true
text_dir = ltr
```

| Key | What it does | Examples |
|-----|-------------|----------|
| `number_format` | Shows digit grouping | `X,XXX.XX` (US), `X.XXX,XX` (DE) |
| `decimal_sep` | Decimal point character | `.` (US/UK), `,` (DE/FR) |
| `thousand_sep` | Thousands separator | `,` (US), `.` (DE), ` ` (FR) |
| `date_format` | Date display order | `DD/MM/YYYY` (UK), `MM/DD/YYYY` (US) |
| `time_format` | Time display | `HH:mm` (24h), `HH:mm AM/PM` (12h) |
| `currency` | Currency symbol | `$`, `£`, `€`, `¥` |
| `currency_pos` | Symbol before or after amount | `before` ($100), `after` (100€) |
| `list_sep` | Separator in lists | `, ` (English), `、` (Japanese) |
| `first_day_of_week` | 0=Sunday, 1=Monday | `0` (US), `1` (UK/EU) |
| `zero_is_plural` | Does 0 use plural form? | `true` (English), `false` (Arabic) |
| `text_dir` | Text direction | `ltr` (English), `rtl` (Arabic) |

## [translations] Section

Each line is `key = value`. The key is an English identifier. The value is
the translated text.

```i18n
[translations]
ok = OK
cancel = Cancel
save = Save
```

### Plurals

**Regular plurals** — use `(s)` suffix. The engine handles singular/plural:

```i18n
item_count = @COUNT item(s)
file_count = @COUNT file(s)
error_count = @COUNT error(s)
```

Produces: "1 item" / "5 items", "1 file" / "3 files".

**Irregular plurals** — use `+=` for the plural form:

```i18n
person_count = @COUNT person
person_count += @COUNT people
child_count = @COUNT child
child_count += @COUNT children
```

First line is singular (stored as `key`). Second line is plural (stored
as `key+`). Both use the same key — the engine picks based on count.

### Interpolation

Use `@NAME` (uppercase) to insert dynamic values:

```i18n
item_count = @COUNT item(s)
welcome_message = Hello, @USERNAME
```

The engine replaces `@COUNT`, `@USERNAME`, etc. with actual values at
display time. Names must be uppercase to distinguish them from translation
key references.

**Two `@` phases — don't confuse them:**

| Phase | Syntax | Resolved by | Example |
|-------|--------|-------------|---------|
| 1. Translation | `@key` (lowercase) | facaded (compile-time) | `text(@cancel)` → "Cancel" |
| 2. Interpolation | `@VAR` (uppercase) | face (runtime) | `"@COUNT items"` → "5 items" |

Translation keys are lowercase (`@cancel`, `@save`). Variable placeholders
are uppercase (`@COUNT`, `@USERNAME`). This avoids ambiguity: a translation
value like `@COUNT item(s)` won't be mistaken for a translation key reference.

### Escape Characters

There are none. If your translation contains `=`, that's fine — only the
**first** `=` on a line is the separator:

```i18n
math_hint = Use = for equality
```

Value is `Use = for equality`. Correct.

## Complete Key Reference

### Dialog Buttons

```
ok, cancel, yes, no, apply, close, save, save_as, dont_save,
discard, delete, remove, edit, copy, paste, cut, undo, redo,
retry, abort, continue_, finish, next, previous, back, forward
```

### File Operations

```
open, new, create, import_, export, upload, download, browse, find, replace
```

### Navigation

```
home, refresh, reload, search, help, about, preferences, settings, exit, quit
```

### Form Labels

```
name, email, password, username, subject, message, comment, title,
description, author, date, time, url, phone, address, city, county,
country, postcode, notes
```

### Status Messages

```
success, error, warning, info, loading, please_wait, done, saved,
unsaved_changes, no_results, empty, none, all, selected
```

### Data Operations

```
add, update, sort, filter, group, select_all, deselect_all,
expand, collapse, show, hide, enable, disable
```

### Table / List

```
row, column, first, last, page, of, total, count, items, rows,
columns, no_data
```

### View / Layout

```
zoom_in, zoom_out, full_screen, minimise, maximise, restore,
tabs, list_view, grid_view, details, preview
```

### Text Formatting

```
bold, italic, underline, strikethrough, align_left, align_centre,
align_right, font, font_size
```

### Confirmation Prompts

```
are_you_sure, confirm_delete, confirm_overwrite, confirm_exit, confirm_cancel
```

### Time / Date

```
today, yesterday, tomorrow, now, never, always, start, end
```

### User / Account

```
profile, account, admin, user, guest, role, permissions, logout_
```

### Misc UI

```
menu, toolbar, sidebar, status_bar, tooltip, placeholder, label,
button, link, icon, image, separator, spacer
```

### Plural Keys

```
item_count, file_count, user_count, record_count, error_count,
warning_count, page_count, comment_count, message_count,
notification_count, person_count, child_count
```

## Validation Checklist

Before committing an `.i18n` file, verify:

- [ ] File is UTF-8 encoded
- [ ] Starts with `[locale]` or `[translations]` section header
- [ ] No duplicate keys within `[translations]`
- [ ] All keys are from the reference list above (or clearly intentional additions)
- [ ] No empty values — every key has a non-empty translation
- [ ] Plural entries have both `key` and `key +=` lines
- [ ] `@UPPERCASE` variables in values match what apps send (check `@COUNT`, `@NAME`, etc.)
- [ ] No lowercase `@key` in translation values (those are translation references, not variables)
- [ ] Locale values are appropriate for the language/region

## Import Pipeline

Facade imports `.i18n` files into the SQLite database at registration time
and on explicit reimport. The pipeline handles scoped storage with
`app_identity` and `override_level` for precedence.

### Pipeline functions

```c
/* Import a single .i18n file with scoped storage */
int i18n_import_file_scoped(facade_store_t *store, const char *path,
                            const char *lang,       /* NULL = derive from filename */
                            const char *app_identity,
                            int override_level);

/* Import all .i18n files from a directory */
int i18n_import_dir(facade_store_t *store, const char *dir,
                    const char *app_identity, int override_level);

/* Extract .i18nz zip and import each .i18n file */
int i18n_import_zip(facade_store_t *store, const char *zip_path,
                    const char *app_identity, int override_level);

/* Import all i18n sources for an app (pipeline orchestration) */
int i18n_import_app_sources(facade_store_t *store, const char *blueprint_dir,
                            const char *app_identity,
                            const char *global_i18n_dir);
```

### Language derivation

When `lang` is NULL, the language is derived from the filename:

| Filename | Language |
|----------|----------|
| `fr.i18n` | `fr` |
| `en-GB.i18n` | `en-GB` |
| `en.pirate.i18n` | `en.pirate` |
| `app.i18n` | `app` |
| `my_very_own.i18n` | `my_very_own` |

### Override levels

| Level | Source | Description |
|-------|--------|-------------|
| 0 | `apps/{id}/i18n/app.i18n` | App developer's translations |
| 1 | `~/.facade/i18n/my_very_own.i18n` | User's global personal overrides |
| 2 | `apps/{id}/i18n/my_very_own.i18n` | User's app-specific personal overrides |

Higher override level wins. The `i18n_resolved` VIEW picks the winner per
(symbol, language, app_identity).

### Admin command

`CMD_IMPORT_I18N` (opcode 0x50) triggers reimport for a specific app:

```
Wire format (payload after 4-byte header):
[string app_identity]     # NULL/empty = import for all apps
```

Groucho sends this when the user clicks "Reimport → DB". The handler
derives the global i18n dir from `blueprint_dir`, reads the app's active
language from prefs, and calls `i18n_import_app_sources()`.

### Schema

```sql
CREATE TABLE i18n (
    symbol TEXT NOT NULL,
    language TEXT NOT NULL,
    output_string TEXT NOT NULL,
    app_identity TEXT,
    override_level INT DEFAULT 0,
    PRIMARY KEY (symbol, language, app_identity, override_level)
);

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
```

## Example: Complete File

```i18n
# fr.i18n — French translations for Facade

[locale]
number_format = X XXX,XX
decimal_sep = ,
thousand_sep = \u00A0
date_format = DD/MM/YYYY
time_format = HH:mm
currency = €
currency_pos = after
list_sep = ,
first_day_of_week = 1
zero_is_plural = true
text_dir = ltr

[translations]

# Dialog buttons
ok = OK
cancel = Annuler
yes = Oui
no = Non
save = Enregistrer
save_as = Enregistrer sous
dont_save = Ne pas enregistrer
delete = Supprimer
remove = Retirer
edit = Modifier
copy = Copier
paste = Coller
cut = Couper
undo = Annuler
redo = Rétablir
retry = Réessayer
continue_ = Continuer
finish = Terminer
next = Suivant
previous = Précédent
back = Retour
forward = Avancer

# File operations
open = Ouvrir
new = Nouveau
create = Créer
export = Exporter
import_ = Importer
upload = Téléverser
download = Télécharger
browse = Parcourir
find = Rechercher
replace = Remplacer

# Navigation
home = Accueil
refresh = Actualiser
reload = Recharger
search = Rechercher
help = Aide
about = À propos
settings = Paramètres
exit = Quitter
quit = Quitter

# Form labels
name = Nom
email = Courriel
password = Mot de passe
subject = Objet
message = Message
title = Titre
description = Description
date = Date
time = Heure
phone = Téléphone
address = Adresse
notes = Notes

# Status
loading = Chargement
please_wait = Veuillez patienter
done = Terminé
saved = Enregistré
success = Succès
error = Erreur
warning = Avertissement

# Plurals
item_count = @COUNT élément(s)
file_count = @COUNT fichier(s)
error_count = @COUNT erreur(s)
person_count = @COUNT personne
person_count += @COUNT personnes
```
