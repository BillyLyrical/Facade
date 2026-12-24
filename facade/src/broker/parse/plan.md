# facade-parse — Parser & Emitter Implementation Plan

## Overview

Five-pass pipeline: parse `.face` text into a flat-array AST, expand macros, validate structure, translate i18n keys, and emit a compact binary stream.

```
Parse → Macro Expand → Validate → Translate → Emit
```

Internal library — only `facaded` consumes it. No shared lib, no public install.

## Meta Widgets & Properties

Facade uses negative opcodes for compile-time directives:

**Meta widgets** (negative opcodes): stripped by emitter, never reach face
- Blueprint (-1): metadata container — emitter skips it, emits its children
- Macro (-2): inline expansion at parse time — doesn't exist at emission
- Translate (-3): i18n translation entries — emitter strips entirely
- Layout (-4): container for macro body content — emitter skips, emits children
- Unresolved (-5): placeholder for unknown widget names — resolved by expansion pass

**Meta properties** (negative opcodes): metadata on specific meta widgets
- Blueprint properties: version (-1), author (-2), language (-3), url (-5), source (-6), date (-7), description (-8)
- Translate properties: translate_key (-9)
- Macro/Unresolved properties: params (-10)
- NOT allowed on runtime widgets — validator rejects them

**Pipeline behaviour**:
1. Parse creates AST with runtime nodes, WIDGET_MACRO, and WIDGET_UNRESOLVED nodes
2. Macro expand resolves Unresolved nodes against registered macros
3. Validate checks properties against generated bitmap schema (allowed_props.h)
4. Translate finds Translate blocks, collects @key entries, replaces references
5. Emit strips all negative opcodes, writes only runtime widgets/properties

**Wire format encoding**: properties are negated on the wire (`-prop->opcode`),
so sign distinguishes widgets (positive) from properties (negative). This is
separate from the basic opcode encoding where sign distinguishes meta from runtime.

## Files

| File | Purpose |
|------|---------|
| `parser.h` | Types: FacadeTree, FacadeNode, FacadeProperty, FacadeValue, FacadeStream, FacadeErrorList, MacroDef, MacroRegistry |
| `scanner.c` | Character scanner with line/col tracking — `#include`d into parser.c |
| `parser.c` | Thin orchestrator (~160 lines): context, error, tree growth, public API |
| `value_parse.c` | Value parsing: strings, numbers, bools, @key, $param, Var — `#include`d into parser.c |
| `property_parse.c` | Property parsing with ~concat — `#include`d into parser.c |
| `widget_parse.c` | Widget parsing, produces WIDGET_UNRESOLVED for unknown names — `#include`d into parser.c |
| `macro_expand_pass.c` | Pass 2: walks AST, collects macros, expands unresolved nodes (separate compilation unit) |
| `validate.c` | Pass 3: semantic validation (uses generated allowed_props.h) |
| `allowed_props.h` | Generated: bitmap schema of allowed properties per widget |
| `emitter.c` | Pass 4: binary wire format emission |
| `translate.c` | i18n translation pass (between validate and emit) |
| `macro_serialize.c` | Serialize/deserialize AST fragments for DB storage (native layout) |
| `macro_registry.c` | Store/retrieve macro definitions by name |
| `macro_expand.c` | Clone AST, substitute `$param` references, splice into tree |

Generated at build time (not checked in):

| File | Source | Generator |
|------|--------|-----------|
| `opcodes.h` | `facade/spec/widgets.master` + `properties.master` | `tools/compile_spec.pl` |
| `lookups.c` | same | `tools/compile_spec.pl` |

## Architecture

### Pass 1 — Parse (`parser.c` + included modules)

Recursive descent, LL(1). Parser is a thin orchestrator; parse logic lives in `#include`d files.

First character decides what comes next:

| First char | Meaning |
|------------|---------|
| Uppercase | Widget name → `[` |
| Lowercase | Property name → `(` |
| `@` | i18n key reference |
| `$` | Macro param reference (stored as `"$name"` string) |
| `]` | End of widget |
| `#` | Comment (skip to EOL) |

**Scanner** (`scanner.c`): `scanner_init`, `scanner_peek`, `scanner_advance`, `scanner_skip_ws`. Tracks `pos`, `line`, `col`.

**Value parsing** (`value_parse.c`): Handles strings, numbers, bools, `@key` references, `$param` references, `Var[...]` bindings. Unquoted strings read until `)` or `]` (spaces preserved).

**Property parsing** (`property_parse.c`): Parses `name(value)` with `~` concatenation. Translate properties (`@key`) handled separately.

**Widget parsing** (`widget_parse.c`): Parses `Name[ property | child ]*`. Unknown widget names (no match in `facade_lookup_widget`) produce `WIDGET_UNRESOLVED` nodes with `PROP_NAME` set to the original name. `$name(value)` syntax in widget bodies creates `PROP_PARAMS` properties on unresolved nodes.

**`$param` values**: `$name` is a valid value in any property. Stored as a
string `"$name"`. During macro expansion, `$param` references are substituted
with actual values.

**AST** — flat arrays, no pointer chasing:
- `FacadeNode[]` — opcode, node_id, prop_start/prop_count, child_start/child_count, source location
- `FacadeProperty[]` — opcode, FacadeValue, source location, node_idx (which node owns this property)
- `uint32_t[]` children — indices into nodes array, **contiguous per parent**

**Children contiguity**: Each node's children are stored contiguously in the flat children array. During parsing, child indices are collected in a local buffer per widget, then written to the global array in a single allocation.

**Property ownership**: Properties are stored in a flat array and may be interleaved when child widgets are parsed. Each `FacadeProperty` has a `node_idx` field so the validator, emitter, and translate passes can filter properties by owner node.

**Value types**: string (heap-allocated), int64, double, bool, binding (var_name + optional default).

**Var widget**: Special non-rendering widget (opcode 4). `bind` is NOT a property of other widgets — it only exists on Var.

### Pass 2 — Macro Expand (`macro_expand_pass.c`)

Separate compilation unit — operates on `FacadeTree` from parser.h.

Two-phase walk:
1. **Collect**: find `WIDGET_MACRO` nodes, extract name/params/Layout body, serialize body, register in `MacroRegistry`
2. **Expand**: find `WIDGET_UNRESOLVED` nodes, look up by `PROP_NAME`, expand via `macro_expand()` + `macro_splice()`

Iterates until no more expansions (handles nested macros). Max depth: 32.

Cleanup: marks `WIDGET_MACRO` nodes and their subtrees (Layout, body children) as `WIDGET_END`.

Unknown widget names that don't match any registered macro produce a parse error at this stage.

### Pass 3 — Validate (`validate.c`)

Schema check: each widget has an allowed property set. Iterates over all properties in the flat array, using `node_idx` to look up the owning node's widget opcode, then checks against the schema. Returns `FacadeErrorList` with per-error line/col/message.

Schema is a static bitmap array indexed by widget opcode — auto-generated by `tools/make_validate.pl` from `.spec` files.

### Translation Pass — i18n (`translate.c`)

Between validate and emit. Broker supplies a lookup callback:
```c
typedef const char *(*TranslationLookupFn)(const char *source_lang,
                                           const char *target_lang,
                                           const char *string,
                                           void *ud);
FacadeTree *facade_translate(FacadeTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud);
```

Walks AST, finds `@key` references in string properties (filtering by `node_idx`), calls lookup to replace with translated strings.

Collect side: each `Translate[]` may carry `language("…")` (plain string) and
`@key("value")` entries (`PROP_TRANSLATE_KEY`, compound `key\0value`). Map is
keyed by `(lang, key)`; omitted language = source default. Lookup order:
target lang block → source lang / unspecified → keep `@key`.

### Pass 4 — Emit (`emitter.c`)

Binary wire format:
```
[widget_opcode:i32] [properties...] [children...] [0:i32]
```

Each property:
```
[-property_opcode:i32] [tag:u8] [value...]
```

Properties are emitted by iterating the flat props array and filtering by `node_idx` to match the current widget node.

Value encoding:
| Tag | Type | Encoding |
|-----|------|----------|
| 1 | string | UTF-8, null-terminated |
| 2 | integer | i64 little-endian |
| 3 | float | f64 little-endian |
| 4 | boolean | single byte (0 or 1) |
| -1 | binding | var_name + optional default |
| 0 | end | terminator |

`Blueprint` widget is compile-time only — emitter skips it, emits its children directly.

### Lint + stats (`lint.c`)

`facade_lint` returns style warnings (L0 `=`, L1 deep nesting, L3–L6 a11y /
i18n). **No many-children rule** — dense GUIs are a style choice; any user
can edit a blueprint. `facade_blueprint_stats` reports density
(widgets, props, windows, max depth, busiest runtime container) for
`squiz --stats`; it never fails a lint gate.

## Public API

```c
/* Pass 1: Parse */
FacadeTree *facade_parse(const char *source,
                         const char **err_msg, int *err_line, int *err_col);
void        facade_tree_free(FacadeTree *tree);

/* Topology (parse-only, no macro expand): one top-level Window/Dialog =
 * one surface. window_title is the declared Window[title(...)] — a
 * one-shot stable identity captured at REGISTER, not runtime state. */
uint32_t facade_blueprint_window_count(const char *source, const char *app_name);
void     facade_tree_isolate_window(FacadeTree *tree, uint32_t window_index);
char    *facade_blueprint_window_title(const char *source, const char *app_name,
                                       uint32_t window_index);

/* Pass 2: Macro Expansion */
FacadeTree *facade_expand_macros(FacadeTree *tree,
                                 const char **err_msg, int *err_line, int *err_col);

/* Pass 3: Validate */
FacadeErrorList facade_validate(const FacadeTree *tree);
void            facade_error_free(FacadeErrorList errors);

/* Translation pass */
FacadeTree *facade_translate(FacadeTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud);

/* Pass 4: Emit */
FacadeStream facade_emit(FacadeTree *tree);
void         facade_stream_free(FacadeStream stream);

/* Macro serialization */
uint8_t   *macro_serialize(const FacadeTree *tree, uint32_t *out_size);
FacadeTree *macro_deserialize(const uint8_t *data, uint32_t size);

/* Macro registry */
MacroRegistry *macro_registry_new(void);
void           macro_registry_free(MacroRegistry *reg);
int            macro_registry_add(MacroRegistry *reg, const char *name,
                                  const char **param_names, uint32_t param_count,
                                  const FacadeTree *ast);
const MacroDef *macro_registry_lookup(const MacroRegistry *reg, const char *name);

/* Macro expansion */
FacadeTree *macro_expand(const MacroDef *macro,
                         const char **param_values, uint32_t param_count);
int macro_splice(FacadeTree *tree, uint32_t call_node_idx,
                 const FacadeTree *expanded);
```

## Verification

1. Run `cd facade && perl tools/make_master_spec.pl && perl tools/compile_spec.pl && perl tools/make_validate.pl`
2. `make -C facade/src/facaded` — compiles all files
3. `make -C facade/tests/facaded_parse && cd facade/tests/facaded_parse && ./test_macro_parse`
4. All 7 test suites should pass (251 tests total)
