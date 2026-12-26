# Translation Guide — Making Facade Speak Your Language

Facade translates its interface into your language automatically. You don't need
to be a programmer — just edit a text file.

## How It Works

Every button, label, and menu in Facade has a **key** like `ok`, `cancel`, or
`save`. When Facade starts, it looks up your language preference and swaps each
key for the right word.

You don't see the keys — you see the translated words.

## Your Language File

A translation file is a plain text file with a `.i18n` extension. It looks like
this:

```
[locale]
currency = £
date_format = DD/MM/YYYY

[translations]
ok = OK
cancel = Cancel
save = Save
hello = Hello
```

The `[locale]` section at the top tells Facade how to format numbers, dates,
and currency in your language. The `[translations]` section below it is where
you put your translated words.

### Writing Translations

Each line has a **key** on the left and your **translation** on the right,
separated by `=`:

```
ok = Āe
cancel = Whakakore
save = Tiaki
```

The key is always English — it's just a label. Your translation is what users
see on screen.

### Comments

Lines starting with `#` are comments. Facade ignores them. Use them to note
things for other translators:

```
# This is the main OK button
ok = Āe

# Formal version — use for business apps
# ok = Tika
```

### Plurals

Most languages pluralise simply — add an `s` for more than one. Facade
handles this automatically if you use `(s)`:

```
item_count = @COUNT item(s)
```

This produces "1 item" for one, "5 items" for many. You don't need to do
anything special.

For words that pluralise irregularly (like "person" → "people"), use `+=`:

```
person_count = @COUNT person
person_count += @COUNT people
```

The first line is singular, the second is plural. Facade picks the right one
based on the number.

### Numbers in Text

Use `@NAME` (uppercase) to insert a dynamic value into your translation:

```
item_count = @COUNT item(s)
error_count = @ERRORS error(s)
welcome = Hello, @USERNAME
```

Facade replaces `@COUNT`, `@ERRORS`, `@USERNAME`, etc. with actual values
at display time. Variable names are always uppercase to distinguish them
from translation key references (which are lowercase `@key`).

## Installing a Translation

Save your file as `xx-YY.i18n` where `xx` is your language and `YY` is your
region:

| File | Language |
|------|----------|
| `en-GB.i18n` | British English |
| `fr.i18n` | French |
| `mi.i18n` | Māori |
| `en.pirate.i18n` | Pirate English |

Copy the file to `~/.facade/i18n/` (create the folder if it doesn't exist).

Then set your language in Facade's settings, or use the polyglot tool:

```
polyglot list                              # see available translations
polyglot import --file ~/my-translations.i18n   # import one file
polyglot import                            # interactive — pick from list
```

### Bulk import

To import all bundled translations at once:

```
polyglot index --i18n-dir ~/.facade/i18n/  # generate 00INDEX
polyglot import --dir ~/.facade/i18n/      # import everything
```

Or interactively pick specific languages:

```
polyglot import
polyglot> en        # import all English variants
polyglot> fr        # import French
polyglot> pirate    # import Pirate English
polyglot> q         # quit
```

### Personal overrides with my_very_own.i18n

You can override translations without creating a full language file. Facade
looks for `my_very_own.i18n` in two places:

| Location | Scope | Override level |
|----------|-------|----------------|
| `~/.facade/i18n/my_very_own.i18n` | Global (all apps) | 1 |
| `apps/{identity}/i18n/my_very_own.i18n` | Per-app | 2 |

Example — override "Cancel" globally:

```
# ~/.facade/i18n/my_very_own.i18n

[translations]
cancel = Ne pas annuler
```

Example — override "Cancel" for one app:

```
# apps/groucho=a3f2b/i18n/my_very_own.i18n

[translations]
cancel = Fermer
```

App-specific overrides (level 2) win over global overrides (level 1).
Both win over the app developer's translations (level 0).

### App source translations

Apps ship their translations as `{lang}.i18n` files under
`apps/{identity}/i18n/`. These are imported at override level 0 (lowest
priority). The directory importer explicitly skips `app.i18n` and
`my_very_own.i18n` — those have special handling (`my_very_own` is
imported separately under the active target language at levels 1–2).
Users can override any entry via `my_very_own.i18n`.

### Import pipeline

Facade automatically imports translations when an app registers or via
`CMD_IMPORT_I18N`:

1. `apps/{identity}/i18n/{lang}.i18n` — app source packs (level 0; skips app.i18n + my_very_own)
2. `apps/{identity}/i18n/my_very_own.i18n` — app personal (level 2, under active target language)
3. `~/.facade/my_very_own.i18n` — global personal (level 1, under active target language)

All entries land in the `i18n` database table with `app_identity` scoping.
The `i18n_resolved` VIEW picks the winner per (symbol, language, scope).

To trigger a manual reimport, use Groucho → Translations → Reimport, or
send `CMD_IMPORT_I18N` on the admin wire.

### .i18nz zip archives

For distributing multiple languages, package `.i18n` files into a `.i18nz`
zip archive:

```
polyglot zip                              # creates facade-i18n.i18nz
polyglot zip --out my-languages.i18nz     # custom filename
```

Facade extracts the zip and imports each `.i18n` file inside. The language
for each file is derived from its filename (`fr.i18n` → language `fr`).

## Customising Without Rewriting

You don't need to translate everything. Facade has a **fallback chain** — if
your file doesn't have a translation for a key, it tries the next language
down the chain. That chain is your **user language pack list** (Groucho →
Language, max 6 packs, e.g. `en-GB, en, fr`), then implicit `en`, then the
source string.

For example, if you speak New Zealand English with a few Māori words mixed in:

```
# en-nz.i18n — just the words I want to change

[locale]
currency = $
date_format = DD/MM/YYYY

[translations]
ok = Āe
cancel = Whakakore
hello = Kia ora
```

Facade will:
1. Look in `en-nz.i18n` first
2. If a key is missing, try `en-GB.i18n`
3. If still missing, try `en.i18n`

You only need to write the words you want to change. Everything else falls
back to British English (or whatever your base language is).

### Specialist Vocabularies

Medical, legal, gaming, or accessibility groups can create their own overlay
files. A medical app might override clinical terms:

```
# en.medical.i18n — medical terminology overrides

[translations]
submit = Submit Report
cancel = Abort Procedure
delete = Remove Record
```

This file doesn't touch the base translations — it just adds medical terms
on top. Users load it alongside their language file.

### Personal Preferences

Don't like "Submit"? Prefer "Go!"? Override it:

```
# en.john.i18n — my personal preferences

[translations]
submit = Go!
cancel = Nah
```

Your personal file sits at the top of the fallback chain. You win.

## Fun Languages

Facade doesn't care if your translation is serious. Want Pirate English?

```
# en.pirate.i18n

[translations]
ok = Aye aye
cancel = Abandon ship
save = Bury the treasure
delete = Walk the plank
help = Shiver me timbers
```

Or Zombie?

```
# en.zombie.i18n

[translations]
ok = Braaaains
cancel = Hungry...
save = Hide the brains
delete = Eat the brains
```

Save as `en.pirate.i18n` or `en.zombie.i18n`, and your interface speaks the
language of your choice.

## The Full List

Here are all the keys you can translate. You don't need to translate all of
them — just the ones you care about.

### Buttons
`ok`, `cancel`, `yes`, `no`, `save`, `save_as`, `dont_save`, `delete`,
`remove`, `edit`, `copy`, `paste`, `cut`, `undo`, `redo`, `retry`, `abort`,
`continue_`, `finish`, `next`, `previous`, `back`, `forward`

### File Operations
`open`, `new`, `create`, `import_`, `export`, `upload`, `download`, `browse`,
`find`, `replace`

### Navigation
`home`, `refresh`, `reload`, `search`, `help`, `about`, `preferences`,
`settings`, `exit`, `quit`

### Form Labels
`name`, `email`, `password`, `username`, `subject`, `message`, `comment`,
`title`, `description`, `author`, `date`, `time`, `address`, `phone`,
`notes`

### Status
`loading`, `please_wait`, `done`, `saved`, `success`, `error`, `warning`,
`empty`, `none`, `all`, `selected`

### Actions
`add`, `update`, `sort`, `filter`, `group`, `select_all`, `expand`,
`collapse`, `show`, `hide`, `enable`, `disable`

### Plurals (regular)
`item_count`, `file_count`, `user_count`, `record_count`, `error_count`,
`warning_count`, `page_count`, `comment_count`, `message_count`,
`notification_count`

### Plurals (irregular)
`person_count` / `person_count += @COUNT people`,
`child_count` / `child_count += @COUNT children`

## Getting Help

If you're stuck, look at the `en-GB.i18n` file that comes with Facade. It
has every key with its English translation. Copy it, change the words you
want, save it with your language code.

Other translators can be found in the Facade community. If you've translated
Facade into a new language, share it — others will thank you.
