# Var Bindings

## Overview

Var is a compile-time value type that declares a data binding between a widget
property and a Logic variable. The face receives var updates and refreshes
the bound widget automatically.

## Opcode

`FACADE_VAL_BINDING = -5` (value type, not a widget opcode)

## Syntax

Var goes **inside** a property value, not as a child widget:

```
Label[ text(Var[ bind("status_text") default("Ready") ]) ]
ComboBox[ options(Var[ bind("language_options") default("") ]) onchange("on_lang_change") ]
Entry[ placeholder(Var[ bind("search_ph") default("Search...") ]) ]
```

### Properties

- **bind**: Variable name in Logic (string)
- **default**: Fallback value when Logic has no initial value (optional)

## How It Works

### Parse

`parse_var_ref()` in `value_parse.c` detects `Var[` inside a property value
and produces a `FACADE_VAL_BINDING` with:
- `var_name`: the bound variable name
- `has_default` / `default_val`: optional default

### Emit

The emitter writes bindings as `TAG_BIND_STRING` (tag -1) followed by the
var_name string. The face library parses this and registers the binding.

### Face Routing

The face library (`face_tree.c`) handles binding registration internally:
1. Receives `TAG_BIND_STRING` during tree parse
2. Registers `(var_name, node_id, prop_key)` in a hash table
3. When `CMD_FACE_VAR` (app channel) or `CMD_VAR_SET` (facaded channel) arrives, looks up the binding by var_name
4. Fires `on_var(sid, node_id, prop_key, type, val, len)` on the face

The face's `on_var` callback updates the GTK widget:
```c
if (pkey == PROP_TEXT && GTK_IS_LABEL(w->gtk))
    gtk_label_set_text(GTK_LABEL(w->gtk), str);
```

### Macro Expansion

`$param` references inside binding var_names are substituted during macro
expansion. `substitute_in_tree()` in `macro_expand.c` handles:
- String values (`FACADE_VAL_STRING`)
- Binding var_names (`FACADE_VAL_BINDING.var_name`)
- Binding default strings (`FACADE_VAL_BINDING.default_val.s`)

Example:
```
Macro[
    name(FontRow)
    params(bind_name)
    Layout[
        Label[ text(Var[ bind($bind_name) default("--") ]) ]
    ]
]
FontRow[ bind_name("sel_sans") ]
```

Expands to:
```
Label[ text(Var[ bind("sel_sans") default("--") ]) ]
```

## App-Side Updates

Apps push var updates via the bind library:

```c
facade_bind_send_var_string_to(b, surface_id, "status_text", "Hello");
facade_bind_send_var_int_to(b, surface_id, "count", 42);
```

The face receives the update and refreshes the bound widget.

## Value Types

| Binding Type | Tag | Value Format |
|-------------|-----|--------------|
| TAG_BIND_STRING | -1 | `const char *` |
| TAG_BIND_INT | -2 | `int32_t *` |
| TAG_BIND_FLOAT | -3 | `double *` |
| TAG_BIND_BOOL | -4 | `uint8_t *` |

## Common Patterns

### Label with dynamic text
```
Label[ text(Var[ bind("status") default("Ready") ]) ]
```

### ComboBox with dynamic options
```
ComboBox[ options(Var[ bind("font_sans") default("") ]) onchange("pick_sans") ]
```

### Entry with dynamic placeholder
```
Entry[ placeholder(Var[ bind("search_ph") default("Search...") ]) onchange("search") ]
```

### StatusBar with var
```
StatusBar[ text(Var[ bind("status") default("Ready") ]) ]
```
