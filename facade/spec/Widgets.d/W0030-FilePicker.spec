Widget(
	id(30)
	name(FilePicker)
	properties(name text filter mode onchange tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

File selection button. Opens a native file chooser dialog. Selected file path sent via onchange signal.

### Properties

- name: Widget identifier for signal routing.
- text: Button label. Default "Browse...".
- filter: File filter pattern (e.g. "*.png", "*.face").
- mode: 0 = open, 1 = save, 2 = directory.
- onchange: Signal name fired with selected file path.
- tooltip: Hover text.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

FilePicker(
    name("my_picker")
    text("Choose image")
    filter("*.png")
    onchange("file_selected")
)
