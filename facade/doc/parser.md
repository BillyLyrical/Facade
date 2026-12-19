# facade-parse — Parser & Emitter

Internal library used by `facaded` to parse `.face` Blueprint files into a binary wire format for Faces.

## Pipeline

```
.face text → Parse → Macro Expand → Validate → Translate → Emit → binary stream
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

Facade has two classes of opcodes:

**Runtime** (positive opcodes): Widgets and properties that are sent to
the face. The face renders widgets and applies properties.

**Meta** (negative opcodes): Compile-time directives that are stripped
before emission. They exist only in the parser's AST.

| Class | Widgets | Properties |
|-------|---------|------------|
| Runtime (positive) | Window(3), Box(5), Label(6), ... | name(1), text(2), onclick(16), ... |
| Meta (negative) | Blueprint(-1), Macro(-2), Translate(-3) | version(-1), author(-2), language(-3), ... |

Meta widgets are valid in the AST — the validator accepts them. The
emitter skips negative opcodes entirely, emitting their children directly.
The face never sees meta widgets or meta properties.

### Pipeline behaviour

1. **Parse**: Creates AST with both runtime and meta nodes
2. **Validate**: Allows negative opcodes on any widget (meta properties
   are universal). Runtime properties are checked against widget schema.
3. **Translate**: Finds Translate blocks (opcode -3), collects @key
   entries (opcode -9), replaces `@key` references in string properties
4. **Emit**: Strips all negative opcodes (meta widgets + their properties),
   writes only runtime widgets and properties to the wire format

## Wire Format

Binary stream emitted by `facade_emit()`:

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
FacadeTree *facade_parse(const char *source,
                         const char **err_msg, int *err_line, int *err_col);
void        facade_tree_free(FacadeTree *tree);

/* Pass 2: Validate */
FacadeErrorList facade_validate(const FacadeTree *tree);
void            facade_error_free(FacadeErrorList errors);

/* Translation pass (between validate and emit) */
typedef const char *(*TranslationLookupFn)(const char *source_lang,
                                           const char *target_lang,
                                           const char *string,
                                           void *ud);
FacadeTree *facade_translate(FacadeTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud);

/* Pass 3: Emit */
FacadeStream facade_emit(FacadeTree *tree);
void         facade_stream_free(FacadeStream stream);
```

## Usage

```c
const char *err;
int line, col;
FacadeTree *tree = facade_parse(source, &err, &line, &col);
if (!tree) { /* syntax error at line:col */ }

FacadeErrorList errors = facade_validate(tree);
if (errors.count > 0) {
    /* validation errors — each has line, col, msg */
    facade_error_free(errors);
    facade_tree_free(tree);
    return;
}

facade_translate(tree, "en", "fr", my_lookup, userdata);

FacadeStream stream = facade_emit(tree);
/* stream.bytes, stream.size — send to Face */
facade_stream_free(stream);
facade_tree_free(tree);
```

## Data Structures

### FacadeTree — Flat-Array AST

No pointer chasing. Parallel arrays indexed by `uint32_t`:

```c
typedef struct {
    FacadeNode     *nodes;       /* widget nodes */
    uint32_t        node_count;
    FacadeProperty *props;       /* key-value pairs */
    uint32_t        prop_count;
    uint32_t       *children;    /* indices into nodes[] */
    uint32_t        child_count;
    uint32_t        root_idx;    /* index of root node */
} FacadeTree;
```

### FacadeNode

```c
typedef struct {
    int32_t     opcode;        /* widget type (WIDGET_*) */
    uint32_t    node_id;       /* 0xFFFFFFFF until assigned */
    int         line, col;     /* source location */
    uint32_t    prop_start;    /* index into props[] (first property added) */
    uint32_t    prop_count;    /* number of properties owned */
    uint32_t    child_start;   /* index into children[] */
    uint32_t    child_count;
} FacadeNode;
```

Note: `prop_start`/`prop_count` record where properties were first added during parsing, but subsequent passes (validate, emit, translate) iterate the flat `props[]` array and filter by `node_idx` instead, since child widget parsing can interleave properties.

### FacadeProperty

```c
typedef struct {
    int32_t     opcode;        /* property key (PROP_*) */
    FacadeValue val;
    int         line, col;
    uint32_t    node_idx;      /* index of owning node in nodes[] */
} FacadeProperty;
```

Properties are stored in a flat array and may be interleaved when child widgets are parsed. For example, `Entry[ placeholder Var[ bind ] onchange ]` produces props at indices 0 (placeholder), 1 (bind), 2 (onchange) — Entry's properties are not contiguous. The `node_idx` field lets the validator, emitter, and translate passes filter properties by owner without assuming contiguous layout.

### FacadeValue

```c
typedef struct {
    facade_val_type_t type;    /* STRING, INT, FLOAT, BOOL, BINDING */
    union {
        int64_t i;
        double  f;
        uint8_t b;
        char   *s;             /* heap-allocated */
        struct {
            char var_name[64];
            int  has_default;
            facade_val_type_t default_type;
            union { int64_t i; double f; uint8_t b; char *s; } default_val;
        } binding;
    } as;
} FacadeValue;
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
facade/spec/Widgets.d/W*.spec     → facade/spec/widgets.master
facade/spec/properties.d/P*.spec  → facade/spec/properties.master
                                      ↓
                              facade/tools/compile_spec.pl
                                      ↓
                            src/broker/parse/opcodes.h    (WIDGET_*, PROP_*)
                            src/broker/parse/lookups.c    (name → opcode)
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
| 31 | Dialog |
| 32 | Emoji |
| 33 | Title |
| 34 | Expander |
| 35 | Markdown |

To regenerate after editing `.spec` files:

```bash
cd facade
perl tools/make_master_spec.pl    # assemble .spec → .master
perl tools/compile_spec.pl        # generate opcodes.h + lookups.c
```

## Wire Format

Binary stream emitted by `facade_emit()`:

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
