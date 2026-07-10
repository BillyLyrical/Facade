# Masque Spec Pipeline

Source-of-truth for widget and property definitions. Individual `.spec`
files are assembled into master specs and compiled into C headers.

## Directory Layout

```
masque/spec/
├── properties.d/         Property definitions (P*.spec)
├── properties.master     Generated: all properties as one-line entries
├── properties.gperf      Generated: gperf input for property name lookup
├── Widgets.d/            Widget definitions (W*.spec)
├── widgets.master        Generated: all widgets as one-line entries
├── widgets.gperf         Generated: gperf input for widget name lookup
└── plan.md               This file
```

## How to Add a Property

### Step 1: Create the spec file

Create `properties.d/P<NNNN>-<name>.spec`:

```
Property(
	id(47)
	name(send_mode)
	type(string)
)
------------------------------------------------------------------------

### About

When onchange fires for Entry widgets.
"change" = every keystroke (default).
"enter" = on Enter key only.
"submit" = Enter or focus loss.
```

**Rules:**
- Filename: `P<NNNN>-<name>.spec` where NNNN is the opcode (zero-padded)
- Opcodes: sequential positive integers, no gaps
- Types: `string`, `integer`, `float`, `bool`, `special`
- Negative opcodes (-1 to -8) are metadata-only (parser never emits them)

### Step 2: Run the pipeline from `masque/` directory

```bash
cd masque/
perl tools/make_master_spec.pl    # → properties.master, properties.gperf
perl tools/compile_spec.pl        # → src/parse/opcodes.h, src/parse/lookups.c
```

### Step 3: Copy generated files to masqued

```bash
cp src/parse/opcodes.h src/masqued/parse/opcodes.h
cp src/parse/lookups.c src/masqued/parse/lookups.c
```

### Step 4: Allow on widget in validate.c

If adding to an existing widget, update `src/masqued/parse/validate.c`:

```c
// Entry (widget 14) — add PROP_SEND_MODE (47) to the list
[14 - WIDGET_ERROR] = { {1, 2, 17, 18, 19, 20, 15, 13, 47, 3}, 10 },
```

### Step 5: Update facade widgets

Each facade must handle the new property in its widget creation code.

**veneer** (`facades/veneer/widget.c`):
- Read the property in the widget build function
- Apply it to the GTK widget (e.g., change signal connection behavior)

**rapture** (`facades/rapture/widget.c`):
- Read the property in the Clay render function
- Store it in the widget struct for event handling

### Step 6: Update documentation

- `masque/doc/blueprint.md` — add to Common Properties table

### Files touched (property)

| File | What to update |
|------|---------------|
| `masque/spec/properties.d/P*.spec` | New file |
| `masque/spec/properties.master` | Regenerated |
| `masque/spec/properties.gperf` | Regenerated |
| `masque/src/parse/opcodes.h` | Regenerated |
| `masque/src/parse/lookups.c` | Regenerated |
| `masque/src/masqued/parse/opcodes.h` | Copy from src/parse/ |
| `masque/src/masqued/parse/lookups.c` | Copy from src/parse/ |
| `masque/src/masqued/parse/validate.c` | Add prop to widget schema |
| `facades/veneer/widget.c` | Handle new property |
| `facades/rapture/widget.c` | Handle new property |
| `masque/doc/blueprint.md` | Document property |

## How to Add a Widget

### Step 1: Create the spec file

Create `Widgets.d/W<NNNN>-<Name>.spec`:

```
Widget(
	id(30)
	name(MyWidget)
	properties(text onclick hint alt_text)
)
------------------------------------------------------------------------

### About

What the widget does.

### Properties

- text: Description.
- onclick: Event slot name.
- hint: Facade tokens.
- alt_text: Accessibility.

### Syntax Example

MyWidget(
    text("Hello")
    onclick("on_click")
)
```

**Rules:**
- Filename: `W<NNNN>-<Name>.spec` where NNNN is the opcode
- Name: CamelCase
- Properties: space-separated list of property names (must exist in `properties.d/`)
- Opcodes: sequential positive integers, no gaps (negative = parser directives)

### Step 2: Run the pipeline

```bash
cd masque/
perl tools/make_master_spec.pl    # → widgets.master, widgets.gperf
perl tools/compile_spec.pl        # → opcodes.h, lookups.c
cp src/parse/opcodes.h src/masqued/parse/opcodes.h
cp src/parse/lookups.c src/masqued/parse/lookups.c
```

### Step 3: Add schema in validate.c

```c
[30 - WIDGET_ERROR] = { {PROP_TEXT, PROP_ONCLICK, PROP_HINT, PROP_ALT_TEXT}, 4 },
```

### Step 4: Implement in facades

**veneer** — add `w_mywidget()` function + entry in dispatch table
**rapture** — add render function + entry in dispatch table

### Files touched (widget)

| File | What to update |
|------|---------------|
| `masque/spec/Widgets.d/W*.spec` | New file |
| `masque/spec/widgets.master` | Regenerated |
| `masque/spec/widgets.gperf` | Regenerated |
| `masque/src/parse/opcodes.h` | Regenerated (WIDGET_XXX) |
| `masque/src/parse/lookups.c` | Regenerated |
| `masque/src/masqued/parse/opcodes.h` | Copy |
| `masque/src/masqued/parse/lookups.c` | Copy |
| `masque/src/masqued/parse/validate.c` | Add widget schema entry |
| `facades/veneer/widget.c` | Implement widget |
| `facades/rapture/widget.c` | Implement widget |
| `masque/doc/blueprint.md` | Document widget |

## Generated Files

| File | Generated By | Purpose |
|------|-------------|---------|
| `spec/properties.master` | `make_master_spec.pl` | Human-readable property list |
| `spec/widgets.master` | `make_master_spec.pl` | Human-readable widget list |
| `spec/properties.gperf` | `make_master_spec.pl` | gperf input for property lookup |
| `spec/widgets.gperf` | `make_master_spec.pl` | gperf input for widget lookup |
| `src/parse/opcodes.h` | `compile_spec.pl` | C `#define` for all opcodes |
| `src/parse/lookups.c` | `compile_spec.pl` | String-to-opcode lookup functions |
| `src/masqued/parse/validate.c` | Manual | Schema: allowed properties per widget |

## How to Modify an Existing Widget

1. Edit the `.spec` file in `Widgets.d/`
2. If adding a new property, create the property spec first (see above)
3. Update `validate.c` schema entry for the widget
4. Run the pipeline

## How to Tweak Properties or Widgets

- Change a property type or description: edit the `.spec` in `properties.d/`
- Change a widget's allowed properties: edit the `.spec` in `Widgets.d/` and update `validate.c`
- Change an opcode: rename the file with the new number, update all references

**Never change an existing opcode number** — it breaks binary compatibility.

## Opcodes Convention

| Namespace | Positive | Negative | Zero |
|-----------|----------|----------|------|
| Widgets | Runtime (Facade sees) | Parser directives (Blueprint, Macro, Error) | Terminator |
| Properties | Runtime | Metadata (version, author, language, etc.) | Terminator |
| Value tags | Literal types (1-4) | Var binding types (-1 to -4) | End |

## Quick Reference

```bash
# Full rebuild from spec changes
cd masque/
perl tools/make_master_spec.pl
perl tools/compile_spec.pl
cp src/parse/opcodes.h src/masqued/parse/opcodes.h
cp src/parse/lookups.c src/masqued/parse/lookups.c
make clean && make

# Just check what changed
diff <(cat spec/properties.master) spec/properties.master
```

## References

- `masque/doc/blueprint.md` — Blueprint format, widget catalog, property table
- `masque/doc/ipc_flow.md` — IPC protocol, wire format, message types
- `masque/src/parse/` — Parser, emitter, validator
- `masque/src/masqued/parse/` — masqued's copy of parser (uses same generated files)
