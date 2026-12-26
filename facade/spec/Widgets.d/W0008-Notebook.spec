Widget(
	id(8)
	name(Notebook)
	properties(tab_position selected tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Tabbed container. Each child becomes a tab page. Only active tab renders.

### Properties

- tab_position: "top", "bottom", "left", "right". Default "top".
- selected: Active page index (0-based). Set via Var to switch tabs programmatically.
- tooltip: Hover text.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

Notebook(tab_position("top"))[
    Box(title("General"))[ ... ]
    Box(title("Advanced"))[ ... ]
]

### Var Binding

Notebook binds `selected` to control which tab is active:

    Notebook[ Var[ bind("current_tab") ] ]

Sending `facade_bind_send_var_string(b, "current_tab", "1")` switches to the second tab.
