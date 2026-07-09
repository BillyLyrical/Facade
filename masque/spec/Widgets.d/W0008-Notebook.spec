Widget(
	id(8)
	name(Notebook)
	properties(tab_position tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

Tabbed container. Each child becomes a tab page. Only active tab renders.

### Properties

- tab_position: "top", "bottom", "left", "right". Default "top".
- tooltip: Hover text.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

Notebook(tab_position("top"))[
    Box(title("General"))[ ... ]
    Box(title("Advanced"))[ ... ]
]
