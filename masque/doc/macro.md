# Macro Meta-Widgets

Macros are compile-time widget expansion directives. The parser expands
them into standard primitives before emission — facades never see them.

## Opcode

`WIDGET_MACRO = -2` (meta widget, stripped by emitter)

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

Expands to:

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

`Channel[ track_num("1") ]` expands to:

```
Box[
    orientation("vertical")
    Label[ text("Track 1") ]
    Slider[ min(0) max(100) Var[ bind("vol_1") ] ]
    Button[ onclick("mute_1") text("Mute") ]
]
```

Concatenation is purely textual — no arithmetic, no type coercion.

## Rules

### Strict Lexical Binding

`$param` references are read-only text substitution. No computation,
no state, no local variables.

### Cycle Detection

The expansion engine tracks a stack. If macro A references macro B
which references macro A, the parser halts with a cyclic dependency error.

### Flat Output

After expansion, no Macro nodes remain in the tree. The emitter and
facade see only standard primitives. Zero runtime overhead.

### Params Are Strings

All param values are strings (or Var bindings). The expanded widgets
validate their own properties as usual.

## Resolution Priority

| Priority | Source | Scope |
|----------|--------|-------|
| 1 | Standard widget opcode | Global (opcodes.h) |
| 2 | File-scoped `Macro[...]` blocks | Single .masque file |
| 3 | DB macro table | System-wide, pre-parsed |
| 4 | Unknown widget | Parse error |

## Storage

### DB Schema

```sql
CREATE TABLE macros (
    name TEXT PRIMARY KEY,
    params TEXT,         -- comma-separated param names
    layout TEXT,         -- Layout[...] content as text
    layout_parsed BLOB, -- serialized AST fragment (native layout)
    checksum TEXT,       -- SHA256 of layout text
    version TEXT,        -- e.g. "1.0.0"
    source TEXT,         -- "system", "user", or app identity
    created_at TEXT,
    updated_at TEXT
)
```

The `layout_parsed` column stores a serialized AST fragment (native
struct layout). The parser clones and substitutes params directly in
the AST — no re-parsing on every expansion.

### File Format

Macro definition files in `~/.masque/macros/`:

```
~/.masque/macros/
    FilePicker.macro.masque
    ColourPicker.macro.masque
```

Versioned: `{Name}=v{version}.macro.masque`. DB pins which version
is active.

### Distribution

- **System macros** ship with masqued, installed to `~/.masque/macros/`
- **User macros** created via groucho, stored in DB
- **App macros** defined inline in .masque files (file-scoped, not shared)

## Implementation

### Modules

| File | Purpose |
|------|---------|
| `macro_serialize.c` | Serialize/deserialize AST fragments for DB storage (native layout) |
| `macro_registry.c` | Store/retrieve macro definitions by name |
| `macro_expand.c` | Clone AST, substitute `$param` references, splice into tree |

### Expansion Pipeline

1. Parser encounters unknown widget name → checks macro registry
2. Registry lookup: file-scoped → DB → error
3. `macro_expand()`: deserialize cached AST, substitute `$param` values
4. `macro_splice()`: remap indices, replace call node with expanded tree
5. Cycle detection: push/pop name on expansion stack

### What Doesn't Change

- Emitter — never sees Macros (negative opcodes stripped)
- Facades — receive flat primitives only
- Wire protocol — no changes
- No new opcodes for facades

## Use Cases

### FilePicker Fallback

Toolkits differ. GTK has a native FilePicker; Raylib doesn't. A system
macro builds one from Entry + Button. The app writes `FilePicker[...]`
and it works everywhere.

### Channel Strip

One param, macro builds composite strings. Ten channels, ten params.
No manual string construction.

### User-Defined Templates

Users create macros in groucho. Stored in DB. Blueprints reference
them by name.
