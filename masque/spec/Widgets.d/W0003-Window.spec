Widget(
	id(3)
	name(Window)
	properties(type title width height resizable alt_text)
)
------------------------------------------------------------------------

### About

Top-level display surface. Each Window opens as a separate OS window.

### Properties

- type: "standard", "dialog", "utility", or "splash". Default "standard". splash forces resizable=false.
- title: Title bar text.
- width: Canvas width in pixels.
- height: Canvas height in pixels.
- resizable: Bool. Forced false when type=splash.
- alt_text: Accessibility.

### Syntax Example

Window(title("Settings") width(400) height(300))
