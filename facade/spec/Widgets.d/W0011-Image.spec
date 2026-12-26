Widget(
	id(11)
	name(Image)
	properties(name uri scaling mode alt_text onclick hint row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Image display. Supports file paths and URIs.

### Properties

- name: Widget identifier for Var binding and signal routing.
- uri: File path or URL.
- scaling: "fit", "fill", "stretch", "none". Default "fit".
- mode: "uri", "buffer", "embedded". Default "uri".
- alt_text: Accessibility.
- onclick: Event slot on click.
- hint: Cosmetic tokens.

### Syntax Example

Image(uri("/path/to/image.png") scaling("fit"))
