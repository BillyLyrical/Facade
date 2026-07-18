Widget(
	id(31)
	name(Dialog)
	properties(name title width height resizable hint alt_text)
)
------------------------------------------------------------------------

### About

Separate top-level window. Built as a child of App alongside Window. Each Dialog becomes an independent GTK window.

### Properties

- name: Widget identifier for signal routing.
- title: Window title bar text.
- width: Default width in pixels.
- height: Default height in pixels.
- resizable: Bool. Allow user resize. Default true.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

App[
    Window[ ... ]
    Dialog[ title("Settings") width(400) height(300)
        Box[ ... ]
    ]
]
