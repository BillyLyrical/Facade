Widget(
	id(32)
	name(Emoji)
	properties(char size colour onclick tooltip alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Emoji icon widget. Lightweight Button that renders a Unicode glyph instead
of text. Clickable, colourable, stateful. Replaces icon assets with
universal Unicode glyphs.

### Properties

- char: Emoji character(s) to display (e.g. "💾", "✅", "🔒").
- size: Display size in pixels. Default 24.
- colour: Tint/stroke colour (CSS format).
- onclick: Signal name sent to Logic on click.
- tooltip: Hover text.
- alt_text: Accessibility description ("save button", "lock icon").

### Syntax Example

Emoji(char("💾") size(24) onclick("save") tooltip("Save"))
Emoji(char("✅") size(20) colour("#28a745"))
Emoji(char("🔒") size(24) onclick("toggle_lock") tooltip("Lock"))
