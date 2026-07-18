Property(
	id(42)
	name(margin)
	type(integer)
)
------------------------------------------------------------------------

### About

Uniform margin (padding) in pixels around all four edges of a widget.

Applied to: Box, Window, Label, Entry, Button, Checkbox, Radio,
ComboBox, Slider, Stepper, ProgressBar, ScrolledViewport, Grid,
Separator, Image, Link, TextArea, MenuBar, Toolbar, StatusBar.

The margin is applied outside the widget's border and inside its
allocated space. GTK uses margin_start/margin_end/margin_top/margin_bottom;
this property sets all four equally.

### Syntax Example

Box(
    margin(12)
    orientation("vertical")
    Label(text("Padded content"))
)
