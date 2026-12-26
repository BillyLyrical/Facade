Widget(
	id(7)
	name(ScrolledViewport)
	properties(h_scroll v_scroll hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Scrollable container. Children overflow and become scrollable. Scroll position managed by Face.

### Properties

- h_scroll: Bool. Horizontal scrollbar. Default false.
- v_scroll: Bool. Vertical scrollbar. Default true.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

ScrolledViewport(v_scroll(true))[
    Label(text("Long content..."))
]
