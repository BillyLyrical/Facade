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

## Distribution

- **System macros** ship with masqued, installed to `~/.masque/macros/`
- **User macros** created via groucho, stored in DB
- **Inline macros** defined in a `.masque` file, local to that file only

### Inline (File-Scoped) Macros

Macros can be defined directly in a `.masque` file. They're parsed
first, registered in the parser's local registry, and available for
the rest of that file only. Not stored in DB, not shared.

This is the right choice for macros that are only useful in one
blueprint — repetitive UI patterns specific to a single app.

**Example** — fonzie's font row (9 identical blocks → 1 macro + 9 one-liners):

```
Macro[
    name(FontRow)
    params(desc_key bind_name signal_name tip_key)
    Layout[
        Box[ orientation("horizontal")
            Label[ text($desc_key) ]
            Label[ text("--") Var[ bind($bind_name) ] ]
            Button[ text(@select) onclick($signal_name) tooltip($tip_key) ]
        ]
    ]
]

FontRow[ desc_key(@sans_desc)  bind_name("sel_sans")  signal_name("pick_sans")  tip_key(@pick_sans_tip) ]
FontRow[ desc_key(@serif_desc) bind_name("sel_serif") signal_name("pick_serif") tip_key(@pick_serif_tip) ]
FontRow[ desc_key(@mono_desc)  bind_name("sel_mono")  signal_name("pick_mono")  tip_key(@pick_mono_tip) ]
...
```

The `@key` references pass through substitution as strings — the
translate pass runs after macro expansion and handles them.

Inline macros have no version, no DB entry, no filesystem file.
They exist only while the parser is processing that `.masque` file.

### System Macros

System macros ship with masqued and are installed to `~/.masque/macros/`.
They're registered in the DB at install time. The filesystem copies
are the source of truth for distribution; the DB copies are the
source of truth for the parser.

```
~/.masque/macros/
    FilePicker.macro.masque
    ColourPicker.macro.masque
```

Versioned: `{Name}=v{version}.macro.masque`. DB pins which version
is active.

### User Macros

Users create macros via groucho. Stored in DB. Blueprints reference
them by name. No filesystem access needed.

## Implementation

### Parser Integration

Inline macros are expanded during Pass 1. The parser handles everything:

1. `Macro[...]` blocks are consumed by `parse_macro_definition()` in `macro_parse.c`
2. Layout body is parsed into a temporary tree via tree-swap technique
3. AST is serialized and registered in file-scoped `MacroRegistry`
4. Unknown widget names trigger `macro_registry_lookup()` → expansion
5. Expanded tree is appended to main tree with remapped indices

The `~` concatenation operator is handled by `parse_property()`. The `$param`
syntax is handled by `parse_value()` — stored as `"$name"` string, substituted
during expansion.

### Modules

| File | Purpose |
|------|---------|
| `parser.c` | Core parser — includes scanner.c and macro_parse.c |
| `macro_parse.c` | `parse_macro_definition`, `expand_macro_call` — `#include`d into parser.c |
| `macro_serialize.c` | Serialize/deserialize AST fragments for DB storage (native layout) |
| `macro_registry.c` | Store/retrieve macro definitions by name |
| `macro_expand.c` | Clone AST, substitute `$param` references |

### Expansion Pipeline

1. Parser encounters `Macro[...]` → registers in file-scoped registry
2. Parser encounters unknown widget name → checks registry
3. `expand_macro_call()`: deserialize → clone → substitute → append → remap
4. Cycle detection: push/pop name on expansion stack (max depth 32)
5. Ownership transfer: strings move to main tree, expanded tree freed without freeing them

### What Doesn't Change

- Emitter — never sees Macros (negative opcodes stripped)
- Facades — receive flat primitives only
- Wire protocol — no changes
- No new opcodes for facades

## Use Cases

### Inline: Repeated UI Rows (fonzie)

An app with 9 identical font-type rows. Each row has a label,
a var-bound display, and a select button. The macro is defined
inline, used 9 times, and stays local to that blueprint.

### System: FilePicker Fallback

Toolkits differ. GTK has a native FilePicker; Raylib doesn't. A system
macro builds one from Entry + Button. The app writes `FilePicker[...]`
and it works everywhere.

### Inline: Channel Strip

One param, macro builds composite strings. Ten channels, ten params.
No manual string construction.

### User: Templates via Groucho

Users create macros in groucho. Stored in DB. Blueprints reference
them by name.
