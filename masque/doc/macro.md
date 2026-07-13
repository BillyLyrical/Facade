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

### Multi-Pass Architecture

Macro expansion uses a dedicated pass between parse and validate:

```
Parse → Macro Expand → Validate → Translate → Emit
```

- **Pass 1 (Parse)**: Produces `WIDGET_MACRO` nodes and `WIDGET_UNRESOLVED` nodes
- **Pass 2 (Expand)**: Walks AST, collects macros, expands unresolved nodes
- **Pass 3 (Validate)**: Schema checks on the fully-expanded tree
- **Pass 4 (Translate)**: i18n `@key` replacement
- **Pass 5 (Emit)**: Binary wire format

### Modules

| File | Purpose |
|------|---------|
| `parser.c` | Thin orchestrator (~160 lines): context, error, tree growth, public API. Includes scanner.c, value_parse.c, property_parse.c, widget_parse.c |
| `scanner.c` | Character scanner with line/col tracking — `#include`d into parser.c |
| `value_parse.c` | Value parsing: strings, numbers, bools, `@key`, `$param`, `Var` — `#include`d into parser.c |
| `property_parse.c` | Property parsing with `~` concatenation — `#include`d into parser.c |
| `widget_parse.c` | Widget parsing; produces `WIDGET_UNRESOLVED` for unknown names — `#include`d into parser.c |
| `macro_expand_pass.c` | Pass 2: walks AST, collects Macro definitions, expands Unresolved nodes (separate compilation unit) |
| `macro_serialize.c` | Serialize/deserialize AST fragments for DB storage (native layout) |
| `macro_registry.c` | Store/retrieve macro definitions by name |
| `macro_expand.c` | Clone AST, substitute `$param` references, splice into tree |

### Parser Flow

1. `Macro[...]` blocks parsed as regular meta widgets (`WIDGET_MACRO` with `name()`, `params()`, `Layout[]` children)
2. Unknown widget names produce `WIDGET_UNRESOLVED` nodes (opcode -5) with `PROP_NAME` = the widget name
3. `$param("value")` syntax in widget bodies stores `PROP_PARAMS` properties on `WIDGET_UNRESOLVED` nodes
4. After parse completes, `masque_expand_macros()` runs the expansion pass

### Expansion Flow

1. `collect_macros()`: walks AST, finds `WIDGET_MACRO` nodes, extracts name/params/Layout body, serializes body, registers in `MacroRegistry`
2. Expansion loop: finds `WIDGET_UNRESOLVED` nodes, looks up by `PROP_NAME` in registry
3. `macro_expand()`: deserializes stored AST, substitutes `$param` references in string values
4. `macro_splice()`: appends expanded tree to main tree, replaces call node with expanded root
5. Cleanup: marks `WIDGET_MACRO` nodes and their subtrees (Layout, body) as `WIDGET_END`
6. Error: returns immediately if any `WIDGET_UNRESOLVED` has no matching macro

### Cycle Detection

Expansion tracks a stack of names. If macro A calls macro B which calls A,
the parser halts with a cyclic dependency error. Max depth: 32.

### Ownership Transfer

`macro_splice()` deep-clones string values from the expanded tree into the
main tree's props array. The expanded tree is freed after splice — strings
survive because they were cloned.

### `$param` Substitution

`$name` in a value is stored as the literal string `"$name"`. During expansion,
`substitute_in_tree()` scans all string properties and replaces `"$param_name"`
with the corresponding value from the call site. Substitution is purely textual.

### What Doesn't Change

- Emitter — never sees Macros or Unresolved (negative opcodes stripped)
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
