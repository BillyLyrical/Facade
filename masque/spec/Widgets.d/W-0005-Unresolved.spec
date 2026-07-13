Widget(
	id(-5)
	name(Unresolved)
	properties(name params)
)
------------------------------------------------------------------------

### About

Compile-time only. Placeholder for an unknown widget name during parse.
The expansion pass resolves these to real widget trees (from Macro
definitions) or reports an error if no matching Macro exists.

### Role

- **Parser only**: The parser produces Unresolved nodes for any widget
  name that doesn't match a known opcode. The facade never sees them.
- **Expansion target**: The macro expansion pass looks up Unresolved
  nodes by name, expands matching Macros, and replaces them with the
  expanded subtree.
- **Not in emitted tree**: After expansion, all Unresolved nodes should
  be gone — replaced by real widgets or flagged as errors.

### Properties

- **name**: The original widget name (e.g. "FontRow", "Greeting").
  Used to look up the Macro definition.
- **params**: Macro instantiation parameters. Each `$foo("bar")` at the
  call site becomes a PROP_PARAMS property. The expansion pass
  substitutes these into the macro body's `$foo` references.

### Expansion Flow

1. Parser encounters `FontRow[ $desc("Sans") ... ]`
2. `masque_lookup_widget("FontRow")` returns 0 (unknown)
3. Parser creates Unresolved node with PROP_NAME="FontRow"
4. `$desc("Sans")` parsed as PROP_PARAMS property on the node
5. Expansion pass: `macro_registry_lookup("FontRow")` finds the Macro
6. Macro body cloned, `$desc` substituted with "Sans"
7. Expanded tree spliced in, replacing the Unresolved node

### Syntax Example

```
# After parse, before expansion:
Unresolved[
    name("FontRow")
    params("Sans-serif")
    params("sel_sans")
    params("pick_sans")
]

# After expansion:
Box[ orientation("horizontal")
    Label[ text("Sans-serif") ]
    Label[ text("--") Var[ bind("sel_sans") ] ]
    Button[ text("Select") onclick("pick_sans") ]
]
```
