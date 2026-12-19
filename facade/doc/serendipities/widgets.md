# Widget System Serendipities

The widget system is a fixed catalog of typed nodes with integer
opcodes. Blueprints describe instances; the widget system defines
what can exist. This minimal design gives us things we didn't
design for.

## The catalog is small and closed

36 widgets, ids -5…35. Runtime widgets are 1…35 (Error through
Markdown); negative ids are meta-widgets (Blueprint, Macro,
Translate) and the END sentinel. That's the entire vocabulary.

This means:
- **Every face can render everything** — no "my toolkit lacks X"
  negotiation at the catalog level; faces degrade per-property, not
  per-widget
- **The catalog is reviewable** — one spec file per widget, all in
  `spec/Widgets.d/`
- **Additions are deliberate** — a new widget is a spec change that
  propagates everywhere (see below)

## Opcodes are jump table indices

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

## Validation is a bitmap lookup

The spec pipeline generates a bitmap of allowed properties per widget.
Validation is one bit check:

```c
int bit = prop_opcode + PROP_BITMAP_OFFSET;
return (allowed_bits[widget_opcode][word] >> shift) & 1;
```

O(1). No schema files. No runtime parsing. The bitmap is generated
from the spec files at build time (`allowed_props.h`, marked DO NOT
EDIT). Adding a property to a widget: edit the spec, run the
pipeline, bitmap updates automatically.

## Adding a widget is 5 steps

1. Create `spec/Widgets.d/W<NNNN>-<Name>.spec`
2. Run `perl tools/make_master_spec.pl`
3. Run `perl tools/compile_spec.pl`
4. Implement `w_<name>()` in the face, add to dispatch table
5. Update docs

No parser changes. No validator changes. No emitter changes. No wire
protocol changes. The pipeline handles everything. The face does the
real work.

Adding a property is the same: create spec, run pipeline, add handler
to face. One function, one table entry.

## The tree is the universal data structure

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
a tree. Qt's widget hierarchy is a tree. Facade makes this explicit
in the wire format.

## The callback model decouples parsing from rendering

The face library delivers the tree as callbacks:

```
on_widget(session, surface, WIDGET_WINDOW, node=1, children=[2,7])
on_prop(node=1, PROP_TITLE, "Counter")
on_widget(session, surface, WIDGET_BOX, node=2, children=[3,4])
on_prop(node=2, PROP_ORIENTATION, "vertical")
on_widget(session, surface, WIDGET_LABEL, node=3, children=[])
on_prop(node=3, PROP_TEXT, "Hello")
on_done()
```

The face builds native widgets as callbacks fire. It doesn't
receive a data structure — it receives a stream of events. This
means:
- **No intermediate representation** — the face builds directly
- **Lazy** — the face can start rendering before the full tree arrives
- **Streaming** — large trees don't need to fit in memory at once
- **Platform-native** — each face builds its own widget types

## Var bindings are declarative

`Var[ bind("count") ]` says "this widget's value comes from the
variable named 'count'." It doesn't say how to update, when to
update, or what to do when it changes. The face handles the
mechanics.

This means:
- **The blueprint doesn't know about the app** — it just names variables
- **The app doesn't know about the face** — it just sends vars
- **The face doesn't know about the app** — it just receives vars
- **Three layers, three concerns, no coupling**

The binding is a name. The app provides values. The face displays
them. The widget system connects them.

## Signals are strings, not code

`onclick("increment")` sends the string "increment" to the app. The
app decides what to do. The widget doesn't contain logic.

This means:
- **The blueprint is safe** — no code injection, no script execution
- **The app is decoupled** — it receives signal names, not widget references
- **Signals are testable** — send "increment", check if count increased
- **Signals are loggable** — record the signal stream, replay it later

The signal is a name. The app interprets it. The widget just
declares the connection.

## Meta widgets never reach the wire

Blueprint, Macro, Translate — these are negative opcodes. The parser
handles them. The emitter strips them (all non-positive opcodes are
skipped; children emitted for safety). The face never sees them.

```
Blueprint[         ← stripped
  language("fr")   ← stripped
  Translate[       ← stripped
    @cancel("Annuler")  ← stripped
  ]
]
App[               ← emitted (passthrough root)
  Window[          ← emitted
    Button[ text(@cancel) ]  ← @cancel replaced with "Cancel" upstream
  ]
]
```

The wire protocol only carries runtime widgets. Meta information
stays in the blueprint file. This keeps the wire format small and
the face simple.

## Wire format uses sign for widget vs property

Widgets are positive on the wire. Properties are negated. Opcode 0
is the terminator.

```
[WIDGET_BOX:i32] [-PROP_ORIENTATION:i32] [TAG_STRING] ["vertical"] [0:i32]
```

One bit distinguishes widget from property. No type field, no length
prefix, no framing. The sign IS the framing.

Value tags: 1=string (length-prefixed), 2=int (i64 LE), 3=float
(f64 LE), 4=bool (u8). Scalars only — no arrays, no objects. Large
data travels as file paths, not blobs.

## The spec pipeline is the source of truth

Spec files → master files → opcodes.h → lookups.c → allowed_props.h

One spec file change propagates through the entire system. No manual
opcode assignment. No hand-maintained validation arrays. No stale
documentation.

The pipeline is deterministic. Same specs → same opcodes → same
lookups → same bitmap. Run it twice, get the same result.

## The widget system is the contract

Everything above the widget system (blueprint authoring, app logic,
var updates, signals) is user code. Everything below (transport,
IPC, wire protocol) is infrastructure.

The widget catalog is the single point of agreement. Apps describe
UIs from it. Faces render it. The opcode table, the validation
bitmap, the property schema — that's the contract.

If a widget is in the spec, it's supported. If it's not, it doesn't
exist. No hidden widgets, no undocumented properties, no
implementation-specific behavior. The spec is the truth.