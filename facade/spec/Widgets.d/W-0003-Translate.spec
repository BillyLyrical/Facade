Widget(
	id(-3)
	name(Translate)
	properties(translate_key language)
)
------------------------------------------------------------------------

### About

Compile-time only. Meta-widget for internationalisation (i18n). Contains
@key translation entries that map keys to source-language strings.

### Role

- **Parser only**: The emitter skips Translate entirely. It never reaches the face.
- **Meta container**: Holds translation key-value pairs for the i18n pass.
- **Not in emitted tree**: After the translate pass, Translate blocks are stripped.

### Syntax Example

```
Translate[
  language("en")
  @cancel("Cancel")
  @ok("OK")
  @welcome("Welcome, @username")
]

Translate[
  language("fr")
  @cancel("Annuler")
  @ok("D'accord")
]
```

`language("…")` tags which target language this block’s entries apply to.
Multiple Translate blocks may appear in one blueprint (one per language).
Omit `language` for source-language defaults (usually `en`).

The `@` prefix in blueprints is syntactic sugar. The parser stores each
entry as a `translate_key` property with a compound string "key\0value".
The translate pass builds a map from these entries and replaces `@key`
references in other string properties.
