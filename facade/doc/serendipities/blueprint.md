# Blueprint Serendipities

A blueprint is a `.face` file: a declarative tree of widgets and
properties, wrapped in metadata. It describes what exists, not how
to render it. That minimalism gives us things we didn't design for.

## Blueprints are pure data

No code. No logic. No Turing-complete expressions. No file access.
No network calls. No side effects. A blueprint is a tree of widgets
with properties. That's it.

This means:
- **Safe** — the worst a malicious blueprint can do is be big and ugly
- **Diffable** — `diff old.face new.face` shows exactly what changed
- **Mergeable** — `git merge` works on blueprints like any text file
- **Versionable** — blueprints live in Git, history is meaningful
- **Queryable** — tools can parse and analyze blueprints without executing them
- **Transformable** — write a script to rename a widget, change a property, add a child

No other UI framework has this. HTML has JavaScript. XAML has code-behind.
Qt has QML with expressions. Facade blueprints are inert. They describe.
They don't do.

## The syntax is self-describing

LL(1) — one character of lookahead decides what comes next.

```
Uppercase → widget name, expect [
Lowercase → property name, expect (
#         → comment, skip line
]         → end of widget
```

A human can read a blueprint without knowing the grammar. A machine
can parse it without ambiguity. The syntax is the documentation.

This also means:
- **No escaping** — no backslash sequences, no entity references
- **No string interpolation** — values are literals or @keys
- **No expressions** — `width(400)` not `width(parent.width * 0.8)`
- **No variables in blueprints** — variables are in the app, not the UI

## The file has a shape

```
Blueprint[              ← optional: metadata (name, version, author, language)
  App[                  ← root container; emitted, faces render its children
    Window[ ... ]       ← one top-level Window = one surface
  ]
]
```

The `Blueprint` block is compile-time only — the emitter skips it
entirely, so meta-properties never reach the wire. The `App` wrapper
is emitted and acts as a passthrough root. If neither is present,
the first `Window` is the root.

Metadata travels with the file, not in a sidecar:

```
Blueprint[
  name("My App")
  version("1.0")
  author("Developer")
  language("en")
]
App[ Window[ ... ] ]
```

## The pipeline is four passes

A blueprint goes through resolve → parse → expand → validate →
translate → emit. Each pass is a pure function call on the previous
pass's output:

```
bp_resolve()          — DB pin, filesystem scan, or inline text
facade_parse()        — text → flat-array AST
facade_expand_macros()— Macro[...] blocks spliced into primitives
facade_validate()     — schema check against allowed-property bitmaps
i18n_translate_tree() — @key replacement from the translation store
facade_emit()         — AST → binary widget stream for the wire
```

This means:
- **Each pass is testable** — call it, check the result
- **Pipeline is deterministic** — same input → same output
- **Passes are composable** — skip translate for same-language
- **Errors are caught early** — validate before emit; every failure names file:line:col

## Macros are AST-to-AST expansion

Macros give blueprints real composition. A repeated UI pattern becomes
a one-liner:

```
Macro[
    name(FontRow)
    params(desc bind_name signal tip)
    Layout[
        Box[ orientation("horizontal")
            Label[ text($desc) ]
            Button[ text(@select) onclick($signal) tooltip($tip) ]
        ]
    ]
]

FontRow[ $desc(@sans_desc) $bind_name("sel_sans") $signal("pick_sans") $tip(@pick_tip) ]
FontRow[ $desc(@serif_desc) $bind_name("sel_serif") $signal("pick_serif") $tip(@pick_tip) ]
```

Expansion doesn't re-parse text. The parser parses a macro's Layout
body once, serializes the AST fragment into an in-memory registry,
and on expansion clones the fragment and substitutes `$param`
references directly in the AST.

This means:
- **No re-parsing** — the cached AST is cloned, not re-tokenized
- **Flat output** — the expanded tree contains only standard primitives
- **Index remapping** — splice adjusts node/prop/child indices
- **Cycle detection** — expansion stack prevents infinite loops

The macro is file-scoped — local to that blueprint, registered in
memory for the duration of the parse. The macro name vanishes after
expansion. The face receives the same widget tree it would if the
user had written the primitives by hand. Zero runtime overhead.

## @keys make blueprints translatable

```
Button[ text(@cancel) ]
Label[ text(@welcome_message) ]
```

The `@` prefix marks a translatable string. The key is right there
in the blueprint — no extraction step, no resource files to keep in
sync. A Translate block can supply source-language fallbacks:

```
Translate[
  @cancel("Cancel")
]
```

Translation happens in the pipeline (or locally at the face) — the
blueprint just declares which strings are translatable. See
`serendipities/i18n.md`.

## One window = one surface

A blueprint with multiple top-level Windows fans out: each Window
becomes its own surface, and the emitter isolates that Window's
subtree per surface. The blueprint author writes one document; the
user gets one window per top-level Window widget.

```
App[
  Window[ title("Main") ... ]     ← surface 1
  Window[ title("Settings") ... ] ← surface 2
]
```

## Blueprints are resolved, not located

The app never says where its blueprint file is. It names it (or sends
inline text), and resolution walks a fixed chain: inline text → DB
pin (with checksum verification) → filesystem scan of the app's
identity directory for the latest `{name}*.face`.

This means:
- **Apps are portable** — same name resolves wherever installed
- **Versions coexist** — `main=v1.face`, `main=v2.face` side by side; latest wins
- **Drift is detected** — DB pin checksums catch edited-on-disk files
- **Testing is easy** — inline text needs no file at all

## The bracket syntax maps to everything

```
Blueprint:    Window[ Box[ Label[ text("Hello") ] ] ]
JSON:         {"Window": {"Box": {"Label": {"text": "Hello"}}}}
XML:          <Window><Box><Label text="Hello"/></Box></Window>
S-expr:       (Window (Box (Label (text "Hello"))))
```

The tree structure is universal. The bracket syntax is one
representation. Tools can convert between formats trivially.

## The flat-array AST is cache-friendly

No pointer chasing. Parallel arrays indexed by uint32:

```
nodes[0] = {opcode=WINDOW, prop_start=0, prop_count=2, child_start=0, child_count=1}
nodes[1] = {opcode=BOX,    prop_start=2, prop_count=1, child_start=1, child_count=2}
props[0] = {opcode=TITLE,  val="Counter", node_idx=0}
children[0] = 1  (BOX is child of WINDOW)
```

Sequential memory access. No heap allocation per node. The entire
tree is a few contiguous arrays. Parsing, validation, emission —
all iterate linearly.

## The blueprint file is the contract

Everything above the file (app logic, admin tooling, generators) is
user code. Everything below (parser, validator, emitter) is
infrastructure.

The blueprint format is the single point of agreement. Apps write
them. facaded parses them. Faces render what they produce. The
grammar, the widget catalog, the property schema — that's the
contract.

If a construct is in the grammar, it's supported. If it's not, it
doesn't exist. No hidden directives, no preprocessor, no side
channels. The file is the truth.