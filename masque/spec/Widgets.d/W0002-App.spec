Widget(
	id(2)
	name(App)
	properties(name)
)
------------------------------------------------------------------------

### About

Root container in the emitted widget tree. One per layout file, always top-level.

### Role

- **Passthrough container**: App has no visual representation. Facades should treat it as a pass-through that renders its children.
- **Optional**: If present, it's the root of the emitted tree. If not present, Window is the root.
- **Metadata holder**: May carry app-level metadata (name, etc.) that facades can optionally use.

### Behavior

- The emitter includes App in the emitted tree (unlike Blueprint which is skipped).
- Facades should handle App by simply rendering its children.
- If a facade doesn't handle App, it should still work — just skip it.

### Syntax Example

App[ Window[ title("My App") width(800) height(600) ] ]
