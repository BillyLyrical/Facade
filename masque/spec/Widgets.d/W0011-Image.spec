Widget(
	id(11)
	name(Image)
	properties(uri scaling mode alt_text onclick hint)
)
------------------------------------------------------------------------

### About

Image display. Supports file paths and URIs.

### Properties

- uri: File path or URL.
- scaling: "fit", "fill", "stretch", "none". Default "fit".
- mode: "uri", "buffer", "embedded". Default "uri".
- alt_text: Accessibility.
- onclick: Event slot on click.
- hint: Cosmetic tokens.

### Syntax Example

Image(uri("/path/to/image.png") scaling("fit"))
