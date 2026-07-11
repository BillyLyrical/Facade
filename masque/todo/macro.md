# Macro Widget

> Status: Proposal — under discussion
> Date: 2026-07-12

## Motivation

**Primary: Widget fallbacks.** Toolkits differ. GTK has a native FilePicker.
Raylib doesn't. A system macro builds a FilePicker from Entry + Button, so
masqued can emit the fallback for facades that lack the native widget.
The app writes `FilePicker[...]` and it works everywhere.

**Secondary: Internal blueprint macros.** Avoiding repetition within a
single .masque file. Comes for free — same expansion mechanism.

## Opcode

`WIDGET_MACRO = -2` (parser directive, not sent to facade)

Macro widgets have no opcodes. They are expanded by masqued's parser
into standard primitives before emission. The facade never sees them.

## Syntax

### Defining a Macro

```
Macro[
    name(FilePicker)
    params(path_var on_browse)
    Layout[
        Box[
            orientation("horizontal")
            Entry[ placeholder("Select file...") Var[ bind($path_var) ] onchange($on_browse) ]
            Button[ text("...") onclick($on_browse) ]
        ]
    ]
]
```

### Instantiating a Macro

```
FilePicker[ path_var("file_path") on_browse("open_picker") ]
```

The parser expands this into flat primitives:

```
Box[
    orientation("horizontal")
    Entry[ placeholder("Select file...") Var[ bind("file_path") ] onchange("open_picker") ]
    Button[ text("...") onclick("open_picker") ]
]
```

The macro name vanishes. The facade receives standard widgets.

### Concatenation

`$param` can appear as a substring within a value. The `~` operator
concatenates strings and params:

```
Macro[
    name(Channel)
    params(track_num)
    Layout[
        Box[
            orientation("vertical")
            Label[ text("Track " ~ $track_num) ]
            Slider[ min(0) max(100) Var[ bind("vol_" ~ $track_num) ] ]
            Button[ onclick("mute_" ~ $track_num) text("Mute") ]
        ]
    ]
]
```

Instantiation:

```
Channel[ track_num("1") ]
```

Expands to:

```
Box[
    orientation("vertical")
    Label[ text("Track 1") ]
    Slider[ min(0) max(100) Var[ bind("vol_1") ] ]
    Button[ onclick("mute_1") text("Mute") ]
]
```

One param, macro builds the composite strings. Without concatenation,
the caller would need separate params for every constructed value.

Concatenation is purely textual — no arithmetic, no type coercion.
`"prefix_" ~ $id` joins two strings. That's all.

## Rules

### Rule 1: Strict Lexical Binding

`$param` references are read-only text substitution (with optional `~`
concatenation). No computation, no state, no local variables. The macro
blindly stamps down the values passed by its caller.

### Rule 2: Cycle Detection

The parser tracks an expansion stack. If macro A references macro B
which references macro A, the parser halts with a clear error:

```
PARSE ERROR: cyclic macro expansion (Channel → Group → Channel)
  in Channel.macro.masque line 3
  expanded from app.masque line 42
```

### Rule 3: Flat Output

After expansion, no Macro nodes remain in the tree. The emitter
and facade see only standard primitives. Zero runtime overhead.

### Rule 4: Params Are Strings

All param values are strings (or Var bindings). No typing, no
validation at the macro boundary. The expanded widgets validate
their own properties as usual.

## Error Messages

Expansion errors reference both the macro definition AND the expansion site:

```
PARSE ERROR: Channel.macro.masque param 'track_num' expected
  but got unknown property 'track_id'
  expanded from myapp.masque line 42

PARSE ERROR: Channel.macro.masque references undefined macro 'Fader'
  expanded from myapp.masque line 42

PARSE ERROR: cyclic macro expansion (A → B → A)
  in A.macro.masque line 3
  expanded from myapp.masque line 10
```

Two-location tracing: the user sees where the macro is defined AND
where it was called. Essential for debugging nested macros.

## Parsing Pipeline (masqued)

All macros are registered in the DB at creation time. masqued's parser
reads from the DB, not from filesystem. This means:

- Macros are syntax-checked once at registration, not on every expansion
- Parser has a single, fast lookup path (DB query vs filesystem scan)
- No stale `.macro.masque` files — DB is the authority

### DB schema

```sql
CREATE TABLE macros (
    name TEXT PRIMARY KEY,
    params TEXT,         -- comma-separated param names
    layout TEXT,         -- Layout[...] content as text
    layout_parsed BLOB, -- pre-parsed token stream (cached)
    checksum TEXT,       -- SHA256 of layout text
    version TEXT,        -- e.g. "1.0.0" (same convention as blueprints)
    source TEXT,         -- "system", "user", or app identity
    created_at TEXT,
    updated_at TEXT
)
```

Pre-parsed token streams are cached in the DB. The parser doesn't
re-parse macro Layout content on every expansion — it clones the
cached token stream and substitutes params.

### Resolution order

Standard widgets always take precedence over macros. If "ColourPicker"
exists as both a widget opcode and a macro, the opcode wins.

| Priority | Source | Scope |
|----------|--------|-------|
| 1 | Standard widget opcode | Global (opcodes.h) |
| 2 | File-scoped `Macro[...]` blocks | Single .masque file |
| 3 | DB macro table | System-wide, pre-parsed |
| 4 | Unknown widget | Parse error |

### Substitution Pass

When the parser encounters an unknown widget name (not in the standard
widget table), it checks:

1. File-scoped macros (from `Macro[...]` blocks in the same file)
2. DB macros (pre-parsed token streams)

If found:

1. Clone the cached token stream
2. Replace `$param` tokens with values from the instantiation
3. Handle `~` concatenation: join adjacent string fragments and params
4. Parse the cloned tokens as normal widget syntax
5. Insert the resulting tree in place of the macro call
6. Pop expansion stack

### Cycle Detection

Push macro name to expansion stack on enter, pop on exit. If a name
already on the stack is encountered again → cyclic dependency error.

## Scope and Storage

### File format

Macro definition files in `~/.masque/macros/`:
Filename convention: `{Name}.macro.masque`

```
~/.masque/macros/
    FilePicker.macro.masque
    ColourPicker.macro.masque
    DatePicker.macro.masque
```

Contents:

```
Macro[
    name(FilePicker)
    params(path_var on_browse)
    Layout[
        Box[
            orientation("horizontal")
            Entry[ placeholder("Select file...") Var[ bind($path_var) ] onchange($on_browse) ]
            Button[ text("...") onclick($on_browse) ]
        ]
    ]
]
```

The `.macro.masque` extension distinguishes macro files from blueprint
files (`.masque`). When a real widget with the same name is added to the
spec, the parser prioritises the opcode over the macro — the macro becomes
a dead fallback that can be cleaned up at leisure.

### Versioning

Same convention as blueprints: `{Name}=v{version}.macro.masque`

```
FilePicker=v1.0.0.macro.masque
FilePicker=v2.0.0.macro.masque
```

DB pins which version is active. Last-wins filesystem fallback when no
DB entry exists.

### DB overrides filesystem

User edits via groucho take precedence over shipped system macros.
The DB is the authority — filesystem is distribution/install only.

### Distribution

- **System macros** ship with masqued, installed to `~/.masque/macros/`
- **User macros** created via groucho, stored in DB
- **App macros** defined inline in .masque files (file-scoped, not shared)

System macros are registered in the DB at install time. The filesystem
copies are the source of truth for distribution; the DB copies are the
source of truth for the parser.

## Use Cases

### FilePicker Fallback

For toolkits without a native file picker:

```
Macro[
    name(FilePicker)
    params(path_var on_browse)
    Layout[
        Box[
            orientation("horizontal")
            Entry[ placeholder("Select file...") Var[ bind($path_var) ] onchange($on_browse) ]
            Button[ text("...") onclick($on_browse) ]
        ]
    ]
]
```

An app writes `FilePicker[...]` and it works on every facade.
GTK facades can replace it with a native dialog. Raylib facades get
the fallback. The app doesn't know or care.

### Channel Strip with Concatenation

```
Macro[
    name(Channel)
    params(track_num)
    Layout[
        Box[
            orientation("vertical")
            Label[ text("Track " ~ $track_num) ]
            Slider[ min(0) max(100) Var[ bind("vol_" ~ $track_num) ] ]
            Button[ onclick("mute_" ~ $track_num) text("Mute") ]
        ]
    ]
]
```

Ten channels, ten params. No manual string construction.

### User-Defined Templates

Users create macros in groucho. Stored in the DB. Blueprints
reference them by name. No filesystem access needed.

## Macro Testing Tool

A CLI tool (or polyglot command) that takes a macro name and params,
expands it, and prints the resulting primitive tree. Useful for debugging
without running a facade.

```
$ masque-macro-expand Channel track_num=1
Box[ orientation("vertical")
    Label[ text("Track 1") ]
    Slider[ min(0) max(100) Var[ bind("vol_1") ] ]
    Button[ onclick("mute_1") text("Mute") ]
]
```

## Implementation

### Parser changes (masqued)

1. Load macros from DB on parser init (not filesystem)
2. Add macro registry to Parser context (name → cached token stream)
3. Pass 1: detect `Macro[` blocks in .masque files (file-scoped macros)
4. Pass 2: on unknown widget name, check file-scoped → DB → error
5. Expansion: clone cached token stream, substitute `$param` + `~` concat
6. Cycle detection: push name to expansion stack on enter, pop on exit
7. Error: two-location messages (macro definition + expansion site)

### No other changes

- Emitter doesn't change — it never sees Macros
- Facades don't change — they receive flat primitives
- Wire protocol doesn't change
- No new opcodes for facades
