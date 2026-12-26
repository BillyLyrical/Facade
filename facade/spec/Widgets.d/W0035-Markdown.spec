Widget(
	id(35)
	name(Markdown)
	properties(name text editable onchange row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Rich text display with CommonMark rendering and optional source editing.
Renders Markdown as styled text using Pango attributes.
When editable(true), a toggle button switches between rendered and source editor.

### Properties

- name: Widget identifier for Var binding and signal routing.
- text: Markdown source content.
- editable: Enable editing toggle. Default false.
- onchange: Event slot on text change.

### Syntax Example

Markdown[ text("# Hello\n\n**Bold** and _italic_.") editable(true) onchange("on_md") ]
