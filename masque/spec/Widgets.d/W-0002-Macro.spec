Widget(
	id(-2)
	name(Macro)
	properties(name params)
)
------------------------------------------------------------------------

### About

Compile-time only. Defines a reusable widget template that expands into
standard primitives at parse time. The facade never sees Macro nodes.

### Role

- **Parser only**: The emitter skips Macro entirely. It never reaches the facade.
- **Expansion template**: Contains a name, parameter list, and Layout body.
- **Not in emitted tree**: After expansion, Macro is replaced by its expanded children.
- **Expansion is a separate pass**: The expansion pass (`macro_expand_pass.c`) walks the AST after parse, collects Macro definitions, then resolves Unresolved nodes against them.

### Properties

- **name**: Macro name (PascalCase). Used to instantiate the macro elsewhere in blueprints.
- **params**: Space-separated, '$' prefixed,  parameter names. Each `$param` in the body is substituted.

### Expansion

When the parser encounters an unknown widget name that matches a registered
macro, it:

1. Deserializes the cached AST fragment
2. Clones it (so substitution doesn't mutate the cache)
3. Substitutes `$param` references with values from the instantiation
4. Splices the expanded tree into the main AST
5. The macro call node is replaced by the expanded primitives

### Concatenation

`$param` can appear as a substring within a value. The `~` operator
concatenates strings and params:

```
Label[ text("Track " ~ $track_num) ]
Slider[ Var[ bind("vol_" ~ $track_num) ] ]
```

Concatenation is purely textual — no arithmetic, no type coercion.

### Cycle Detection

The parser tracks an expansion stack. If macro A references macro B
which references macro A, the parser halts with a cyclic dependency error.

### Syntax Example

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

FilePicker[ $path_var("file_path") $on_browse("open_picker") ]
```

The second block expands into flat Box/Entry/Button primitives.
