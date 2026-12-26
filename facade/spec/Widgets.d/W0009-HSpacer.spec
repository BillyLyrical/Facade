Widget(
	id(9)
	name(HSpacer)
	properties(width expandable hint row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Invisible horizontal spring. Pushes sibling widgets apart inside horizontal Boxes.

### Properties

- width: Minimum width in pixels. Default 0.
- expandable: Bool. Expands to fill available space. Default true.
- hint: Cosmetic tokens.

### Syntax Example

Box(
    orientation("horizontal")
    Button(text("Left"))
    HSpacer()
    Button(text("Right"))
)
