Property(
	id(-9)
	name(translate_key)
	type(string)
)
------------------------------------------------------------------------

### About

Meta-property for Translate widget entries. Stores translation key-value
pairs as compound strings "key\0value". Parser-only, never sent to facade.

### Syntax

In blueprints, use `@key("value")` inside a `Translate[...]` block.
The parser strips the `@` prefix and stores the entry as a
`translate_key` property on the Translate node.
