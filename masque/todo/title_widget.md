# Title Widget

> Status: Proposal — under discussion
> Date: 2026-07-12

## Principle

A prominent text display widget for headers, countdowns, clocks, dashboards,
and any value that needs to be big, bold, and unmistakable. Distinct from
Label (lightweight body text) — Title owns its font, colours, and visual effects.

## Opcode

`WIDGET_TITLE = 32` (next after WIDGET_DIALOG)

## Properties

| Property | Type | Values | Default |
|----------|------|--------|---------|
| `text` | string | Display content (Var-bindable) | — |
| `font` | string | Font Type (see below) | "system" |
| `style` | string | "bold", "italic", "bold-italic" | — (normal) |
| `size` | int | Size in pt | 14 |
| `colour` | string | Foreground colour (CSS colour string) | theme text colour |
| `bg_colour` | string | Background colour (CSS colour string) | transparent |
| `align` | string | "left", "center", "right" | "left" |
| `effect` | string | "flashing", "marquee", "drop_shadow" | — (none) |
| `speed` | string | "fast", "slow" | "slow" |

### Font Types

| Type | Resolves to | Use case |
|------|-------------|----------|
| `"led"` | Px ToshibaLCD 8x8 or similar | Digital clocks, countdowns, instruments |
| `"pixel"` | Px ATI 8x8 or similar | Retro UIs, terminal aesthetics |
| `"mono"` | Liberation Mono / DejaVu Sans Mono | Code, terminal, aligned columns |
| `"sans"` | Liberation Sans / Noto Sans | Clean headings, modern UI |
| `"serif"` | Liberation Serif / Noto Serif | Formal text, documents |
| `"display"` | Bold/decorative face | Headlines, titles, prominent text |
| `"small"` | Small-cap or compact face | Footnotes, captions, tiny writing |
| `"cursive"` | Script/handwriting face | Decorative accents, signatures |
| `"system"` | Platform default | Safe fallback |

Facade maps types to installed fonts. If the preferred font isn't installed,
facade falls back to the closest available variant, then to system default.

Literal font family names are NOT supported — avoids "font not found" errors
and keeps blueprints portable across systems.

### Font style

Weight/variant modifier applied on top of font type. Only applied if the
font has that variant — facade falls back gracefully if not available.

- `"bold"` — heavier weight
- `"italic"` — slanted
- `"bold-italic"` — both

### Effects

Effects are mutually exclusive — a Title has at most one.

| Effect | Behaviour | Speed param |
|--------|-----------|-------------|
| `"flashing"` | Toggle visibility at rate | "fast" ≈ 200ms, "slow" ≈ 800ms |
| `"marquee"` | Scroll text horizontally | "fast" ≈ 2s/width, "slow" ≈ 5s/width |
| `"drop_shadow"` | Shadow behind text | Ignored |

Flashing and marquee are animated. Facades that don't support animation
(e.g. a future headless renderer) silently ignore animated effects.
Drop shadow is always supported (static).

### Background colour

When specified, Title renders its own background rectangle behind the text.
This overrides the theme for this widget only — useful for high-contrast
displays (white-on-black, red warning backgrounds).

When omitted, Title is transparent (theme background shows through).

## Examples

### Section header

```
Title[
    text("Settings")
    font("sans")
    size(28)
    style("bold")
    colour("#1a1a2e")
]
```

### LED countdown

```
Title[
    text(Var[bind("count") default("100")])
    font("led")
    size(72)
    colour("#00ff00")
    bg_colour("#000000")
    align("center")
]
```

### Flashing warning

```
Title[
    text(Var[bind("status") default("OK")])
    font("mono")
    size(24)
    style("bold")
    colour("#ffffff")
    bg_colour("#cc0000")
    align("center")
    effect("flashing")
    speed("fast")
]
```

### Scrolling ticker

```
Title[
    text(Var[bind("ticker")])
    font("sans")
    size(18)
    effect("marquee")
    speed("slow")
]
```

### Digital clock

```
Title[
    text(Var[bind("time") default("00:00:00")])
    font("led")
    size(96)
    colour("#ff3300")
    bg_colour("#0a0a0a")
    align("center")
]
```

## Showcase update

Replace the Label countdown in showcase.masque with:

```
Title[
    text(Var[bind("count") default("100")])
    font("led")
    size(72)
    colour("#00ff00")
    bg_colour("#000000")
    align("center")
]
```

## Implementation

### Parser

1. Add `WIDGET_TITLE = 32` to opcodes.h
2. Add property opcodes: `PROP_FONT`, `PROP_STYLE`, `PROP_SIZE`,
   `PROP_COLOUR`, `PROP_BG_COLOUR`, `PROP_EFFECT`, `PROP_SPEED`
3. Register "Title" in widget lookup table
4. Register property names in property lookup table
5. Add validation rules: effect/speed only valid on Title

### Emitter

6. Emit Title widget nodes like Label (leaf node, no children expected)
7. Pack all properties into wire message

### Facades

8. **rapture**: Map Font Types to Raylib font loading. LED fonts loaded
   from system font paths. Effects: flashing via alpha toggle in render loop,
   marquee via horizontal offset animation, drop shadow via offset text draw.
9. **veneer**: Map Font Types to Pango font descriptions. GTK CSS for
   background colour. Effects: flashing via `g_timeout_add()` toggle,
   marquee via scrolling container, drop shadow via CSS `text-shadow`.
10. **waxeye**: Map Font Types to platform font APIs.
