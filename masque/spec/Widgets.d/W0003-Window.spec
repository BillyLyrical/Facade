Widget(
	id(3)
	name(Window)
	properties(type title width height resizable alt_text)
)
------------------------------------------------------------------------

### About

Top-level display surface. Each Window opens as a separate OS window.

### Role

- **Visual root**: The first widget that has a visual representation in the widget tree.
- **Window container**: Holds UI elements (Box, Label, Button, etc.)
- **Required**: Every layout must have at least one Window.

### Behavior

- Facades render Window as an OS window with the specified dimensions.
- Properties like title, width, height configure the window appearance.
- Window contains child widgets that make up the UI.

### Syntax Example

Window[ title("Settings") width(400) height(300) ]
