Widget(
	id(4)
	name(Var)
	properties(bind default)
)
------------------------------------------------------------------------

### About

Non-rendering binding between a Facade property and a Logic variable. Nested child of the widget whose property it binds. Var never renders — it only declares a data connection.

### Binding resolution

Var is a child widget in the tree (opcode 4), but it does not get its own renderable node. During tree parsing, the face library detects Var children and registers the binding on the **parent** widget's node_id. The prop_key defaults to the parent widget's primary update property:

| Parent widget | Bound prop_key |
|---------------|---------------|
| Label         | PROP_TEXT (2)  |
| Entry         | PROP_TEXT (2)  |
| Button        | PROP_TEXT (2)  |
| ComboBox      | PROP_OPTIONS (24) |
| Slider        | PROP_VALUE (23) |
| Checkbox      | PROP_CHECKED (22) |
| ProgressBar   | PROP_VALUE (23) |
| StatusBar     | PROP_TEXT (2)  |

When the app pushes a var update, the facade receives on_var(sid, parent_node_id, prop_key, ...) and updates the parent widget accordingly.

### Properties

- bind: Variable name in Logic.
- default: Fallback value when Logic has no initial value.

### Syntax Example

Label[
    text( Var[ bind("status_text") default("Ready") ] )
]

ComboBox[
    options( Var[ bind("language_options") default("") ] )
    onchange("on_lang_change")
]
