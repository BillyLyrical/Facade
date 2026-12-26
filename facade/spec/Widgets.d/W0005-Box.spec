Widget(
	id(5)
	name(Box)
	properties(orientation title align margin hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

One-dimensional linear layout container. Children arranged on a single axis.

Without title: invisible layout guide. With title: visible Group Box with border and title text.

### Properties

- orientation: "horizontal" or "vertical". Default "vertical".
- title: When present, draws a visible border with title text.
- align: Title align: "left", "center", "right". Default "left".
- margin: Uniform padding in pixels around all four edges.
- hint: Cosmetic tokens. "panel-dark", "border-thin", "toolbar".
- alt_text: Accessibility.

### Canonical References

- GTK 3: GtkBox. With title, wrap in GtkFrame.
- FLTK: Fl_Pack. With title, Fl_Group with custom box.

### Syntax Example

Box(
    orientation("vertical")
    title("Volume")
    margin(12)
    Label(text("Master"))
    Slider(min(0) max(100) value(80))
)
