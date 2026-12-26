Widget(
	id(10)
	name(VSpacer)
	properties(height expandable hint row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Invisible vertical spring. Pushes sibling widgets apart inside vertical Boxes.

### Properties

- height: Minimum height in pixels. Default 0.
- expandable: Bool. Expands to fill available space. Default true.
- hint: Cosmetic tokens.

### Syntax Example

Box(
    orientation("vertical")
    Label(text("Top"))
    VSpacer()
    Label(text("Bottom"))
)
