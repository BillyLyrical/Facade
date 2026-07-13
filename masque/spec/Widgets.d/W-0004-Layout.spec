Widget(
	id(-4)
	name(Layout)
	properties()
)
------------------------------------------------------------------------

### About

Compile-time only. Container for macro body content. The emitter skips
Layout and emits its children directly (same as Blueprint).

### Role

- **Parser only**: The emitter skips Layout entirely. It never reaches the facade.
- **Body container**: Wraps the widget tree that a Macro expands to.
- **Not in emitted tree**: After expansion, Layout vanishes — its children become the expansion result.

### Syntax Example

```
Macro[
    name(FilePicker)
    params(path_var on_browse)
    Layout[
        Box[
            orientation("horizontal")
            Entry[ placeholder("Select file...") Var[ bind($path_var) ] ]
            Button[ text("...") onclick($on_browse) ]
        ]
    ]
]
```

The Layout block marks where the macro body starts. Properties like
`name` and `params` are metadata on the Macro node; everything inside
Layout is the expansion template.
