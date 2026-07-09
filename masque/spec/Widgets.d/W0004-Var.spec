Widget(
	id(4)
	name(Var)
	properties(bind default)
)
------------------------------------------------------------------------

### About

Non-rendering binding between a Facade property and a Logic variable. Nested child of the widget whose property it binds. The parser extracts bind/default, maps var_name to (node_id, prop_key), and strips Var before the Facade sees it.

### Properties

- bind: Variable name in Logic.
- default: Fallback value when Logic has no initial value.

### Syntax Example

Label(
    Var[ bind("status_text") default("Ready") ]
)
