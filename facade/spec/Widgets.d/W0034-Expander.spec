Widget(
	id(34)
	name(Expander)
	properties(text expanded onchange tooltip alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Collapsible section. Click header to show/hide child content.
GTK3/4 uses GtkExpander, Qt uses checkable QGroupBox,
wxWidgets uses wxCollapsiblePane.

### Properties

- text: Header label text.
- expanded: Bool. Initial state. Default false.
- onchange: Signal sent when expanded/collapsed.
- tooltip: Hover text.
- alt_text: Accessibility description.

### Syntax Example

Expander(text("Settings") expanded(false) onchange("toggle_settings")
  Box[ orientation("vertical")
    Label[ text("Font") ]
    Label[ text("Size") ]
  ]
)
