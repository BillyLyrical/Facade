Property(
	id(-10)
	name(params)
	type(string)
)
------------------------------------------------------------------------

### About

Meta-property for Macro widget. Space-separated list of parameter names
that the macro accepts. Parser-only, never sent to facade.

### Syntax

```
Macro[
    name(Channel)
    params(track_num)
    Layout[ ... ]
]
```

The parser splits the string on spaces to get param names. Each `$param`
reference in the macro body is substituted with the corresponding value
passed at instantiation.
