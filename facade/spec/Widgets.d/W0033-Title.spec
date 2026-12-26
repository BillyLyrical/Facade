Widget(
	id(33)
	name(Title)
	properties(text font style size colour bg_colour align effect speed row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Prominent text display for headers, countdowns, clocks, dashboards.
Distinct from Label — Title owns its font, colours, and visual effects.

### Properties

- text: Display content (Var-bindable).
- font: Font type ("led", "pixel", "mono", "sans", "serif", "display", "small", "cursive", "system").
- style: Font style ("bold", "italic", "bold-italic").
- size: Font size in pt. Default 14.
- colour: Foreground colour (CSS colour string).
- bg_colour: Background colour (CSS colour string). Transparent if omitted.
- align: Text align ("left", "center", "right"). Default "left".
- effect: Visual effect ("flashing", "marquee", "drop_shadow").
- speed: Animation speed ("fast", "slow"). Default "slow".

### Syntax Example

Title(text("Settings") font("sans") size(28) style("bold") colour("#1a1a2e"))
Title(text(Var[bind("count") default("100")]) font("led") size(72) colour("#00ff00") bg_colour("#000000") align("center"))
