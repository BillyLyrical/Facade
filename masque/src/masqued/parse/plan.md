# masque-parse — Parser & Emitter Implementation Plan

## Overview

Four-pass pipeline: parse `.masque` text into a flat-array AST, validate structure, translate i18n keys, and emit a compact binary stream.

Internal library — only `masqued` consumes it. No shared lib, no public install.

## Meta Widgets & Properties

Masque uses negative opcodes for compile-time directives:

**Meta widgets** (negative opcodes): stripped by emitter, never reach facade
- Blueprint (-1): metadata container — emitter skips it, emits its children
- Macro (-2): inline expansion at parse time — doesn't exist at emission
- Translate (-3): i18n translation entries — emitter strips entirely

**Meta properties** (negative opcodes): metadata on specific meta widgets
- Blueprint properties: version (-1), author (-2), language (-3), url (-5), source (-6), date (-7), description (-8)
- Translate properties: translate_key (-9)
- NOT allowed on runtime widgets — validator rejects them

**Pipeline behaviour**:
1. Parse creates AST with both runtime and meta nodes
2. Validate checks properties against generated bitmap schema (allowed_props.h)
3. Translate finds Translate blocks, collects @key entries, replaces references
4. Emit strips all negative opcodes, writes only runtime widgets/properties

**Wire format encoding**: properties are negated on the wire (`-prop->opcode`),
so sign distinguishes widgets (positive) from properties (negative). This is
separate from the basic opcode encoding where sign distinguishes meta from runtime.

## Files

## Files to Create

All in `masque/src/parse/`. Headers are internal.

| File | Purpose |
|------|---------|
| `parser.h` | Types: MasqueTree, MasqueNode, MasqueProperty, MasqueValue, MasqueStream, MasqueErrorList, MacroDef, MacroRegistry |
| `scanner.c` | Character scanner with line/col tracking — `#include`d into parser.c |
| `parser.c` | Pass 1: recursive descent parser → flat-array AST (includes scanner.c, macro_parse.c) |
| `macro_parse.c` | Macro definition parsing + expansion — `#include`d into parser.c |
| `validate.c` | Pass 2: semantic validation (uses generated allowed_props.h) |
| `allowed_props.h` | Generated: bitmap schema of allowed properties per widget |
| `emitter.c` | Pass 3: binary wire format emission |
| `translate.c` | i18n translation pass (between validate and emit) |
| `macro_serialize.c` | Serialize/deserialize AST fragments for DB storage (native layout) |
| `macro_registry.c` | Store/retrieve macro definitions by name |
| `macro_expand.c` | Clone AST, substitute `$param` references, splice into tree |
| `test_parse.c` | Test driver: parse → validate → emit → hexdump |

Generated at build time (not checked in):

| File | Source | Generator |
|------|--------|-----------|
| `opcodes.h` | `masque/spec/widgets.master` + `properties.master` | `tools/compile_spec.pl` |
| `lookups.c` | same | `tools/compile_spec.pl` |

## Architecture

### Pass 1 — Parse (`parser.c` + `macro_parse.c`)

Recursive descent, LL(1). First character decides what comes next:

| First char | Meaning |
|------------|---------|
| Uppercase | Widget name → `[` |
| Lowercase | Property name → `(` |
| `@` | i18n key reference |
| `$` | Macro param reference (stored as `"$name"` string) |
| `]` | End of widget |
| `#` | Comment (skip to EOL) |

**Scanner** (`scanner.c`, 42 lines): `scanner_init`, `scanner_peek`, `scanner_advance`, `scanner_skip_ws`. Tracks `pos`, `line`, `col`.

**Inline macro expansion** (`macro_parse.c`): During parsing, `Macro[...]` blocks
are consumed, their Layout body parsed into a temporary tree, serialized, and
registered in a file-scoped `MacroRegistry`. When an unknown widget name matches
a registered macro, the parser expands it inline: deserialize cached AST,
substitute `$param` values, remap indices, append to main tree.

**`~` concatenation**: `parse_property` handles the `~` operator for joining
strings and `$param` references. `"Track " ~ $num` becomes `"Track $num"` in
the AST. Concatenation is purely textual.

**`$param` values**: `$name` is a valid value in any property. Stored as a
string `"$name"`. During macro expansion, `$param` references are substituted
with actual values.

**AST** — flat arrays, no pointer chasing:
- `MasqueNode[]` — opcode, node_id, prop_start/prop_count, child_start/child_count, source location
- `MasqueProperty[]` — opcode, MasqueValue, source location, node_idx (which node owns this property)
- `uint32_t[]` children — indices into nodes array, **contiguous per parent**

**Children contiguity**: Each node's children are stored contiguously in the flat children array. During parsing, child indices are collected in a local buffer per widget, then written to the global array in a single allocation. This prevents interleaving with subtrees of sibling nodes. A post-parse compaction pass handles any siblings added via the top-level sibling loop.

**Property ownership**: Properties are stored in a flat array and may be interleaved when child widgets are parsed (e.g., `Entry[ placeholder Var[ bind ] onchange ]` puts Entry's props at indices 0 and 2, with Var's prop at index 1). Each `MasqueProperty` has a `node_idx` field so the validator, emitter, and translate passes can filter properties by owner node without assuming contiguous storage.

**Value types**: string (heap-allocated), int64, double, bool, binding (var_name + optional default).

**Var widget**: Special non-rendering widget (opcode 4). `bind` is NOT a property of other widgets — it only exists on Var. To bind a property, use `Var[ bind("name") default(val) ]` as a child widget.

### Pass 2 — Validate (`validate.c`)

Schema check: each widget has an allowed property set. Iterates over all properties in the flat array, using `node_idx` to look up the owning node's widget opcode, then checks against the schema. Returns `MasqueErrorList` with per-error line/col/message.

Schema is a static array indexed by widget opcode — same pattern as v1.

### Translation Pass — i18n (`translate.c`)

Between validate and emit. Broker supplies a lookup callback:
```c
typedef const char *(*TranslationLookupFn)(const char *source_lang,
                                           const char *target_lang,
                                           const char *string,
                                           void *ud);
MasqueTree *masque_translate(MasqueTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud);
```

Walks AST, finds `@key` references in string properties (filtering by `node_idx`), calls lookup to replace with translated strings. The `Blueprint` widget carries `language()` and `Translate[ @key("value") ]` blocks.

### Pass 3 — Emit (`emitter.c`)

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

### Macro Expansion (during parse)

Inline macro expansion happens during Pass 1. Four modules handle it:

**macro_parse.c** — `#include`d into parser.c. Contains:
- `parse_macro_definition()`: parses `Macro[...]` blocks, extracts name/params/Layout,
  serializes Layout body, registers in file-scoped registry
- `expand_macro_call()`: deserializes cached AST, substitutes `$param` values,
  appends expanded tree to main tree with remapped indices

**macro_serialize.c** — Serialize/deserialize AST fragments for DB storage.
Native struct layout, no byte-order conversion (same machine).

**macro_registry.c** — Store and retrieve macro definitions by name.
Each `MacroDef` holds the macro name, param names, and a serialized AST fragment.

**macro_expand.c** — Clone AST, substitute `$param` references in string values.

**Expansion flow**:
1. Parser encounters `Macro[...]` → `parse_macro_definition()` registers it
2. Parser encounters unknown widget name → `macro_registry_lookup()` finds it
3. `expand_macro_call()`: deserialize → clone → substitute → append → remap
4. Cycle detection via expansion stack (max depth 32)
5. Ownership transfer: string pointers move to main tree, expanded tree freed without freeing strings

See `masque/doc/macro.md` for the full specification.

## Public API

```c
/* Pass 1: Parse */
MasqueTree *masque_parse(const char *source,
                         const char **err_msg, int *err_line, int *err_col);
void        masque_tree_free(MasqueTree *tree);

/* Pass 2: Validate */
MasqueErrorList masque_validate(const MasqueTree *tree);
void            masque_error_free(MasqueErrorList errors);

/* Translation pass */
MasqueTree *masque_translate(MasqueTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud);

/* Pass 3: Emit */
MasqueStream masque_emit(MasqueTree *tree);
void         masque_stream_free(MasqueStream stream);

/* Macro serialization */
uint8_t   *macro_serialize(const MasqueTree *tree, uint32_t *out_size);
MasqueTree *macro_deserialize(const uint8_t *data, uint32_t size);

/* Macro registry */
MacroRegistry *macro_registry_new(void);
void           macro_registry_free(MacroRegistry *reg);
int            macro_registry_add(MacroRegistry *reg, const char *name,
                                  const char **param_names, uint32_t param_count,
                                  const MasqueTree *ast);
const MacroDef *macro_registry_lookup(const MacroRegistry *reg, const char *name);

/* Macro expansion */
MasqueTree *macro_expand(const MacroDef *macro,
                         const char **param_values, uint32_t param_count);
int macro_splice(MasqueTree *tree, uint32_t call_node_idx,
                 const MasqueTree *expanded);
```

## Implementation Order

1. **`parser.h`** — all types, forward declarations
2. **`scanner.c`** — character scanner
3. **`parser.c`** — recursive descent parser (includes scanner.c)
4. **`allowed_props.h`** — generated bitmap schema (via `tools/make_validate.pl`)
5. **`validate.c`** — schema validation (includes allowed_props.h)
6. **`emitter.c`** — binary emission
7. **`translate.c`** — i18n translation
8. **`test_parse.c`** — test driver
9. **`Makefile`** — build rules (generate opcodes.h/lookups.c/allowed_props.h, compile all .c files)
10. **Verify**: `make -C masque/src/parse` compiles clean, test_parse runs

## Verification

1. Run `perl masque/tools/compile_spec.pl` from repo root — generates `opcodes.h` and `lookups.c`
2. `make -C masque/src/parse` — compiles all files, produces `test_parse`
3. `./test_parse masque/spec/Widgets.d/W0003-Window.spec` — parse → validate → emit → hexdump
4. Test error cases: unterminated widget, unknown widget, bad property, unterminated string
5. Test i18n: Blueprint with Translate block, verify @key replacement
6. Test binding: Var widget, implicit bind shorthand, verify emission
