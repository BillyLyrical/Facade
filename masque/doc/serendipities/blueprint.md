
## Widget system serendipities

The widget system is purely declarative. Blueprints describe what
exists, not how to render it. This minimal design gives us things
we didn't design for.

### Blueprints are pure data

No code. No logic. No Turing-complete expressions. No file access.
No network calls. No side effects. A blueprint is a tree of widgets
with properties. That's it.

This means:
- **Safe** — the worst a malicious blueprint can do is be big and ugly
- **Diffable** — `diff old.masque new.masque` shows exactly what changed
- **Mergeable** — `git merge` works on blueprints like any text file
- **Versionable** — blueprints live in Git, history is meaningful
- **Queryable** — tools can parse and analyze blueprints without executing them
- **Transformable** — write a script to rename a widget, change a property, add a child

No other UI framework has this. HTML has JavaScript. XAML has code-behind.
Qt has QML with expressions. Masque blueprints are inert. They describe.
They don't do.

### The syntax is self-describing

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

### Opcodes are jump table indices

Widgets and properties are integer opcodes. Dispatch is O(1):

```c
WidgetFn dispatch[WIDGET_DIALOG + 1] = {
    [WIDGET_WINDOW]  = w_window,
    [WIDGET_BOX]     = w_box,
    [WIDGET_LABEL]   = w_label,
    // ...
};
dispatch[widget->opcode](widget, ctx);
```

No string comparison. No hash lookup. No if/else chain. One array
index, one function call. Adding a new widget: write the function,
add one table entry.

Same for properties:

```c
PropHandler prop_handlers[PROP_TABLE_SIZE] = {
    [PROP_TOOLTIP]       = ph_tooltip,
    [PROP_BOLD]          = ph_bold,
    // ...
};
prop_handlers[prop->opcode](widget, native);
```

### Validation is a bitmap lookup

The spec pipeline generates a bitmap of allowed properties per widget.
Validation is one bit check:

```c
int bit = prop_opcode + PROP_BITMAP_OFFSET;
return (allowed_bits[widget_opcode][word] >> shift) & 1;
```

O(1). No schema files. No runtime parsing. The bitmap is generated
from the spec files at build time. Adding a property to a widget:
edit the spec, run the pipeline, bitmap updates automatically.

### Adding a widget is 5 steps

1. Create `spec/Widgets.d/W<NNNN>-<Name>.spec`
2. Run `perl tools/make_master_spec.pl`
3. Run `perl tools/compile_spec.pl`
4. Implement `w_<name>()` in the facade, add to dispatch table
5. Update docs

No parser changes. No validator changes. No emitter changes. No wire
protocol changes. The pipeline handles everything. The facade does
the real work.

Adding a property is the same: create spec, run pipeline, add handler
to facade. One function, one table entry.

### The tree is the universal data structure

Every UI is a tree. Widgets contain children. Children contain
properties. The tree is traversable, transformable, diffable,
serializable.

```
Window
├── Box (vertical)
│   ├── Label (text="Hello")
│   └── Box (horizontal)
│       ├── Button (text="+1", onclick="increment")
│       └── Button (text="Reset", onclick="reset")
└── StatusBar (text="Ready")
```

Trees are the natural structure for UIs. HTML is a tree. The DOM is
a tree. Qt's widget hierarchy is a tree. Masque makes this explicit
in the blueprint format.

### The callback model decouples parsing from rendering

The face library delivers the tree as callbacks:

```
on_widget(WIDGET_WINDOW, node=1, children=[2,7])
on_prop(node=1, PROP_TITLE, "Counter")
on_widget(WIDGET_BOX, node=2, children=[3,4])
on_prop(node=2, PROP_ORIENTATION, "vertical")
on_widget(WIDGET_LABEL, node=3, children=[])
on_prop(node=3, PROP_TEXT, "Hello")
on_done()
```

The facade builds native widgets as callbacks fire. It doesn't
receive a data structure — it receives a stream of events. This
means:
- **No intermediate representation** — the facade builds directly
- **Lazy** — the facade can start rendering before the full tree arrives
- **Streaming** — large trees don't need to fit in memory at once
- **Platform-native** — each facade builds its own widget types

### Var bindings are declarative

`Var[ bind("count") ]` says "this widget's value comes from the
variable named 'count'." It doesn't say how to update, when to
update, or what to do when it changes. The facade handles the
mechanics.

This means:
- **The blueprint doesn't know about the app** — it just names variables
- **The app doesn't know about the facade** — it just sends vars
- **The facade doesn't know about the app** — it just receives vars
- **Three layers, three concerns, no coupling**

The binding is a name. The app provides values. The facade displays
them. The blueprint connects them.

### Signals are strings, not code

`onclick("increment")` sends the string "increment" to the app. The
app decides what to do. The blueprint doesn't contain logic.

This means:
- **The blueprint is safe** — no code injection, no script execution
- **The app is decoupled** — it receives signal names, not widget references
- **Signals are testable** — send "increment", check if count increased
- **Signals are loggable** — record the signal stream, replay it later

The signal is a name. The app interprets it. The blueprint just
declares the connection.

### Meta widgets are compile-time only

Blueprint, Macro, Translate — these are negative opcodes. The parser
handles them. The emitter strips them. The facade never sees them.

```
Blueprint[         ← stripped
  language("fr")   ← stripped
  Translate[       ← stripped
    @cancel("Annuler")  ← stripped
  ]
  Window[          ← emitted
    Button[ text(@cancel) ]  ← @cancel replaced with "Annuler"
  ]
]
```

The wire protocol only carries runtime widgets. Meta information
stays in the blueprint file. This keeps the wire format small and
the facade simple.

### Macros are AST-to-AST expansion

Macro expansion doesn't re-parse text. The parser parses a macro's
Layout body once, serializes the AST fragment, and on expansion clones
the fragment and substitutes `$param` references directly in the AST.

This means:
- **No re-parsing** — the cached AST is cloned, not re-tokenized
- **Flat output** — the expanded tree contains only standard primitives
- **Index remapping** — splice adjusts node/prop/child indices
- **Cycle detection** — expansion stack prevents infinite loops
- **`~` concatenation** — `"Track " ~ $num` becomes `"Track $num"`
- **`$param` values** — stored as strings, substituted during expansion
- **Ownership transfer** — strings move to main tree, no double-free

The macro name vanishes after expansion. The facade receives the
same widget tree it would if the user had written the primitives
by hand. Zero runtime overhead.

### Blueprints compose via macros

Macros give blueprints real composition. A repeated UI pattern becomes
a one-liner:

```
Macro[
    name(FontRow)
    params(desc bind_name signal)
    Layout[
        Box[ orientation("horizontal")
            Label[ text($desc) ]
            Label[ text("--") Var[ bind($bind_name) ] ]
            Button[ text("Select") onclick($signal) ]
        ]
    ]
]

FontRow[ desc("Sans-serif") bind_name("sel_sans") signal("pick_sans") ]
FontRow[ desc("Serif")      bind_name("sel_serif") signal("pick_serif") ]
```

Nine rows become nine one-liners. The macro is file-scoped — local to
that blueprint, not shared, not in the DB.

### The bracket syntax maps to everything

```
Blueprint:    Window[ Box[ Label[ text("Hello") ] ] ]
JSON:         {"Window": {"Box": {"Label": {"text": "Hello"}}}}
XML:          <Window><Box><Label text="Hello"/></Box></Window>
S-expr:       (Window (Box (Label (text "Hello"))))
```

The tree structure is universal. The bracket syntax is one
representation. Tools can convert between formats trivially.

### The flat-array AST is cache-friendly

No pointer chasing. Parallel arrays indexed by uint32:

```
nodes[0] = {opcode=WINDOW, prop_start=0, prop_count=2, child_start=0, child_count=1}
nodes[1] = {opcode=BOX,    prop_start=2, prop_count=1, child_start=1, child_count=2}
props[0] = {opcode=TITLE,  val="Counter", node_idx=0}
props[1] = {opcode=WIDTH,  val=400,       node_idx=0}
children[0] = 1  (BOX is child of WINDOW)
```

Sequential memory access. No heap allocation per node. The entire
tree is a few contiguous arrays. Parsing, validation, emission —
all iterate linearly.

### Wire format uses sign for widget vs property

Widgets are positive on the wire. Properties are negated. Opcode 0
is the terminator.

```
[WIDGET_BOX:i32] [-PROP_ORIENTATION:i32] [TAG_STRING] ["vertical"] [0:i32]
```

One bit distinguishes widget from property. No type field, no length
prefix, no framing. The sign IS the framing.

### The spec pipeline is the source of truth

Spec files → master files → opcodes.h → lookups.c → allowed_props.h

One spec file change propagates through the entire system. No manual
opcode assignment. No hand-maintained validation arrays. No stale
documentation.

The pipeline is deterministic. Same specs → same opcodes → same
lookups → same bitmap. Run it twice, get the same result.

### Blueprints compose

A blueprint is a tree. Trees compose by nesting:

```
Window[
  Box[
    Header[]      ← a reusable component
    Content[]     ← another reusable component
    Footer[]      ← another reusable component
  ]
]
```

Components are just widget subtrees. They can be defined in separate
files and included. The tree structure makes composition natural.

### The widget system is the contract

Everything above the widget system (app logic, var updates, signals)
is application code. Everything below (transport, IPC, wire protocol)
is infrastructure.

The widget system is the single point of agreement. Apps describe UIs
with blueprints. Facades render them. The blueprint format, the
opcode table, the validation bitmap — that's the contract.

If a widget is in the spec, it's supported. If it's not, it doesn't
exist. No hidden widgets, no undocumented properties, no
implementation-specific behavior. The spec is the truth.
