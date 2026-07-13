# masque-parse — Parser & Emitter

Internal library used by `masqued` to parse `.masque` Blueprint files into a binary wire format for Facades.

## Pipeline

```
.masque text → Parse → Macro Expand → Validate → Translate → Emit → binary stream
```

Five passes, each independent:

| Pass | File | Purpose |
|------|------|---------|
| Parse | `parser.c` | Syntax → flat-array AST |
| Macro Expand | `macro_expand.c` | Expand Macro(-2) nodes into standard primitives |
| Validate | `validate.c` | Schema check (allowed properties per widget) |
| Translate | `translate.c` | i18n `@key` replacement |
| Emit | `emitter.c` | AST → compact binary stream |

## Meta Widgets & Meta Properties

Masque has two classes of opcodes:

**Runtime** (positive opcodes): Widgets and properties that are sent to
the facade. The facade renders widgets and applies properties.

**Meta** (negative opcodes): Compile-time directives that are stripped
before emission. They exist only in the parser's AST.

| Class | Widgets | Properties |
|-------|---------|------------|
| Runtime (positive) | Window(3), Box(5), Label(6), ... | name(1), text(2), onclick(16), ... |
| Meta (negative) | Blueprint(-1), Macro(-2), Translate(-3) | version(-1), author(-2), language(-3), ... |

Meta widgets are valid in the AST — the validator accepts them. The
emitter skips negative opcodes entirely, emitting their children directly.
The facade never sees meta widgets or meta properties.

### Pipeline behaviour

1. **Parse**: Creates AST with both runtime and meta nodes
2. **Validate**: Allows negative opcodes on any widget (meta properties
   are universal). Runtime properties are checked against widget schema.
3. **Translate**: Finds Translate blocks (opcode -3), collects @key
   entries (opcode -9), replaces `@key` references in string properties
4. **Emit**: Strips all negative opcodes (meta widgets + their properties),
   writes only runtime widgets and properties to the wire format

## Wire Format

Binary stream emitted by `masque_emit()`:

```
[widget_opcode:i32] [properties...] [children...] [0:i32]
```

Each property:
```
[-property_opcode:i32] [tag:u8] [value...]
```

The emitter negates property opcodes on the wire (`-prop->opcode`),
so the wire format uses sign to distinguish widgets (positive) from
properties (negative). This is separate from the basic opcode encoding
where sign distinguishes meta from runtime.

| Tag | Type | Encoding |
|-----|------|----------|
| 1 | string | UTF-8, null-terminated |
| 2 | integer | i64 little-endian |
| 3 | float | f64 little-endian |
| 4 | boolean | single byte (0 or 1) |
| -1 | binding | var_name + optional default |
| 0 | end | terminator |

```c
/* Pass 1: Parse */
MasqueTree *masque_parse(const char *source,
                         const char **err_msg, int *err_line, int *err_col);
void        masque_tree_free(MasqueTree *tree);

/* Pass 2: Validate */
MasqueErrorList masque_validate(const MasqueTree *tree);
void            masque_error_free(MasqueErrorList errors);

/* Translation pass (between validate and emit) */
typedef const char *(*TranslationLookupFn)(const char *source_lang,
                                           const char *target_lang,
                                           const char *string,
                                           void *ud);
MasqueTree *masque_translate(MasqueTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud);

/* Pass 3: Emit */
MasqueStream masque_emit(MasqueTree *tree);
void         masque_stream_free(MasqueStream stream);
```

## Usage

```c
const char *err;
int line, col;
MasqueTree *tree = masque_parse(source, &err, &line, &col);
if (!tree) { /* syntax error at line:col */ }

MasqueErrorList errors = masque_validate(tree);
if (errors.count > 0) {
    /* validation errors — each has line, col, msg */
    masque_error_free(errors);
    masque_tree_free(tree);
    return;
}

masque_translate(tree, "en", "fr", my_lookup, userdata);

MasqueStream stream = masque_emit(tree);
/* stream.bytes, stream.size — send to Facade */
masque_stream_free(stream);
masque_tree_free(tree);
```

## Data Structures

### MasqueTree — Flat-Array AST

No pointer chasing. Parallel arrays indexed by `uint32_t`:

```c
typedef struct {
    MasqueNode     *nodes;       /* widget nodes */
    uint32_t        node_count;
    MasqueProperty *props;       /* key-value pairs */
    uint32_t        prop_count;
    uint32_t       *children;    /* indices into nodes[] */
    uint32_t        child_count;
    uint32_t        root_idx;    /* index of root node */
} MasqueTree;
```

### MasqueNode

```c
typedef struct {
    int32_t     opcode;        /* widget type (WIDGET_*) */
    uint32_t    node_id;       /* 0xFFFFFFFF until assigned */
    int         line, col;     /* source location */
    uint32_t    prop_start;    /* index into props[] (first property added) */
    uint32_t    prop_count;    /* number of properties owned */
    uint32_t    child_start;   /* index into children[] */
    uint32_t    child_count;
} MasqueNode;
```

Note: `prop_start`/`prop_count` record where properties were first added during parsing, but subsequent passes (validate, emit, translate) iterate the flat `props[]` array and filter by `node_idx` instead, since child widget parsing can interleave properties.

### MasqueProperty

```c
typedef struct {
    int32_t     opcode;        /* property key (PROP_*) */
    MasqueValue val;
    int         line, col;
    uint32_t    node_idx;      /* index of owning node in nodes[] */
} MasqueProperty;
```

Properties are stored in a flat array and may be interleaved when child widgets are parsed. For example, `Entry[ placeholder Var[ bind ] onchange ]` produces props at indices 0 (placeholder), 1 (bind), 2 (onchange) — Entry's properties are not contiguous. The `node_idx` field lets the validator, emitter, and translate passes filter properties by owner without assuming contiguous layout.

### MasqueValue

```c
typedef struct {
    masque_val_type_t type;    /* STRING, INT, FLOAT, BOOL, BINDING */
    union {
        int64_t i;
        double  f;
        uint8_t b;
        char   *s;             /* heap-allocated */
        struct {
            char var_name[64];
            int  has_default;
            masque_val_type_t default_type;
            union { int64_t i; double f; uint8_t b; char *s; } default_val;
        } binding;
    } as;
} MasqueValue;
```

## Scanner

42-line character scanner (`scanner.c`, `#include`d into `parser.c`):

- `scanner_init(source)` — initialize from string
- `scanner_peek(s)` — look at current char
- `scanner_advance(s)` — consume and return current char
- `scanner_skip_ws(s)` — skip whitespace and `#` comments

Tracks `pos`, `line`, `col` for error reporting.

## Code Generation

Widget and property opcodes are generated from spec files:

```
masque/spec/Widgets.d/W*.spec     → masque/spec/widgets.master
masque/spec/properties.d/P*.spec  → masque/spec/properties.master
                                      ↓
                              tools/compile_spec.pl
                                      ↓
                            src/masqued/parse/opcodes.h    (WIDGET_*, PROP_*)
                            src/masqued/parse/lookups.c    (name → opcode)
```

### Current Widget Opcodes

| Opcode | Widget |
|--------|--------|
| 2 | App |
| 3 | Window |
| 4 | Var |
| 5 | Box |
| 6 | Label |
| 7 | ScrolledViewport |
| 8 | Notebook |
| 9 | HSpacer |
| 10 | VSpacer |
| 11 | Image |
| 12 | Separator |
| 13 | Link |
| 14 | Entry |
| 15 | TextArea |
| 16 | Stepper |
| 17 | Slider |
| 18 | Button |
| 19 | CheckBox |
| 20 | Radio |
| 21 | ComboBox |
| 22 | ProgressBar |
| 23 | MenuBar |
| 24 | Menu |
| 25 | MenuItem |
| 26 | Toolbar |
| 27 | ToolItem |
| 28 | StatusBar |
| 29 | Grid |
| 30 | FilePicker |

To regenerate after editing `.spec` files:

```bash
cd masque
perl tools/make_master_spec.pl    # assemble .spec → .master
perl tools/compile_spec.pl        # generate opcodes.h + lookups.c
```

## Wire Format

Binary stream emitted by `masque_emit()`:

```
[widget_opcode:i32] [properties...] [children...] [0:i32]
```

Each property:
```
[-property_opcode:i32] [tag:u8] [value...]
```

| Tag | Type | Encoding |
|-----|------|----------|
| 1 | string | UTF-8, null-terminated |
| 2 | integer | i64 little-endian |
| 3 | float | f64 little-endian |
| 4 | boolean | single byte (0 or 1) |
| -1 | binding | var_name + optional default |
| 0 | end | terminator |

The `Blueprint` widget is compile-time only — the emitter skips it and emits its children directly.

## Files

| File | Purpose |
|------|---------|
| `parser.h` | Public types and API |
| `scanner.c` | Character scanner (included into parser.c) |
| `parser.c` | Recursive descent parser (Pass 1) |
| `macro_serialize.c` | Serialize/deserialize AST fragments for DB storage |
| `macro_registry.c` | Store/retrieve macro definitions by name |
| `macro_expand.c` | Clone + substitute $param + splice into tree |
| `validate.c` | Schema validation (Pass 2) |
| `translate.c` | i18n translation pass |
| `emitter.c` | Binary emission (Pass 3) |
| `opcodes.h` | Generated: widget/property opcode defines |
| `lookups.c` | Generated: name → opcode lookup functions |
