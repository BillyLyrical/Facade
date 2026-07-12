Widget(
	id(-3)
	name(Translate)
	properties(translate_key)
)
------------------------------------------------------------------------

### About

Compile-time only. Meta-widget for internationalisation (i18n). Contains
@key translation entries that map keys to source-language strings.

### Role

- **Parser only**: The emitter skips Translate entirely. It never reaches the facade.
- **Meta container**: Holds translation key-value pairs for the i18n pass.
- **Not in emitted tree**: After the translate pass, Translate blocks are stripped.

### Syntax Example

```
Translate[
  @cancel("Cancel")
  @ok("OK")
  @welcome("Welcome, @username")
]
```

The `@` prefix in blueprints is syntactic sugar. The parser stores each
entry as a `translate_key` property with a compound string "key\0value".
The translate pass builds a map from these entries and replaces `@key`
references in other string properties.
