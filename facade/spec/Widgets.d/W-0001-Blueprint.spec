Widget(
	id(-1)
	name(Blueprint)
	properties(name version author language url source date description)
)
------------------------------------------------------------------------

### About

Compile-time only. Container for meta-properties describing a .facade layout file.

### Role

- **Parser only**: The emitter skips Blueprint entirely. It never reaches the face.
- **Meta container**: Holds metadata about the layout (name, version, author, etc.)
- **Not in emitted tree**: The widget tree starts at App or Window after emission.

### Syntax Example

Blueprint(
	name("My App")
	version("1.0")
	author("Developer")
)
App[ Window[ ... ] ]
