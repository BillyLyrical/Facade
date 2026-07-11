# Texturize — Texture Rendering Engine

> Status: Proposal
> Date: 2026-07-12

## What it is

A facade-side library that renders themed textures from style definitions.
masqued sends theme rules (colours, fonts, filter stacks). The facade
renders bitmaps locally. Same theme, different output per toolkit.

```
masqued (broker)
  Defines: themes, colours, fonts, filter stacks
  Sends theme data via MSG_CONFIG (type 35)
        │
        ▼
libmasque-face.so
  Receives theme data, calls libmasque-texture
        │
        ▼
libmasque-texture.so  ← this library
  Renders textures locally, caches bitmaps
  Adapts to facade capabilities (GPU/terminal/whatever)
        │
        ▼
Facade (rapture, veneer, waxeye, etc.)
  Blits rendered bitmaps via native draw calls
```

## Why render on the facade side

1. **No network transfer of bitmaps.** Theme rules are KB. Rendered
   textures are MB. Send rules, render locally.
2. **Native rendering.** Facade uses its GPU, Cairo, or ASCII art
   renderer. Same theme, different output per toolkit.
3. **Capability adaptation.** Terminal facade gets ASCII art. GPU facade
   gets shader-rendered textures. Same theme definition.
4. **Local caching.** Rendered textures cached per facade process.
   Shared across all app connections.
5. **Security.** Facade parses theme rules (trusted), not arbitrary
   bitmap data.

## Theme definition

masqued sends theme data as masque-kv text, same format as the existing
stylesheet. Human-readable, user-editable, versionable.

### Colour definitions

```
colour background = #1a1a2e
colour foreground = #e0e0e0
colour accent = #5080c0
colour shadow = #00000080
```

### Texture recipes

Human-readable composition rules:

```
texture button = rounded_rect + gradient_accent + drop_shadow
texture slider = rounded_rect + gradient_horizontal + inner_shadow
texture handle = circle + gradient_accent + drop_shadow
texture progress = rounded_rect + gradient_accent + glow
texture menu = rounded_rect + material_glass + blur
texture panel = rounded_rect + material_metal + bevel
```

### Primitive definitions

```
primitive rounded_rect = rounded_rect(8)
primitive circle = circle(16)
primitive gradient_accent = gradient_linear(background, accent, 180)
primitive gradient_horizontal = gradient_linear(background, accent, 0)
primitive drop_shadow = shadow(2, 2, 4, shadow)
primitive inner_shadow = inner_shadow(1, 1, 3, shadow)
primitive glow = glow(accent, 8)
primitive bevel = bevel(2, #ffffff40, #00000040)
primitive blur = blur(4)
```

### Material references

```
material glass = glass_frosted.png
material metal = brushed_metal.png
```

### What this replaces

Instead of binary RULE_COLOR/RULE_FONT messages, the theme arrives as
a masque-kv block — the same format the stylesheet already uses. The
texture parser reads it like any other masque-kv section. No new wire
format, no new message type. Just new keys.

## Texture types

### Geometric primitives (generated)

Power-of-two textures (16x16, 32x32) generated from theme rules:

| Category | Textures |
|----------|----------|
| Fills | solid_white, solid_black, checkerboard |
| Shapes | circle, rounded_rect |
| Gradients | horizontal, vertical, diagonal |
| Effects | drop_shadow, inner_glow |
| Icons | arrow_up/down/left/right, close_x, hamburger, check_mark, radio_dot, slider_handle, progress_chunk |

### Transforms

scale, rotate, stretch, flip, crop, tile, tint, colorize, opacity,
blend_mode, blur, outline, rounded_corners

### Material textures (loaded)

20 seamless photorealistic tiles shipped with the library:

brushed_metal, wood_oak, wood_walnut, wood_ash, leather, velvet,
carbon_fiber, stone_marble, stone_slate, fabric_linen, fabric_tweed,
plastic, rubber, paper_watercolor, glass_frosted, enamel_baked

### Composited textures (rendered)

Built by combining primitives + materials + filters:

```
button     = rounded_rect + gradient + drop_shadow
slider     = rounded_rect + gradient_horizontal + inner_shadow
handle     = circle + gradient + drop_shadow
progress   = rounded_rect + gradient + glow
menu       = rounded_rect + material_glass_frosted + blur
panel      = rounded_rect + material_brushed_metal + bevel
```

One texture per name. The facade applies tint, opacity, and scale for
hover/active/disabled states — cheap per-instance overlays, not separate
textures. Textures are static. Interaction effects are transforms.

## Filter stack

Filters are applied in the order they appear in the recipe. Human-readable:

```
filter drop_shadow(x=2, y=2, blur=4, colour=shadow)
filter inner_shadow(x=1, y=1, blur=3, colour=shadow)
filter glow(colour=accent, radius=8)
filter blur(radius=4)
filter bevel(depth=2, highlight=#ffffff40, shadow=#00000040)
filter hue_shift(angle=30)
filter saturation(amount=20)
filter brightness_contrast(bright=0, contrast=10)
filter color_overlay(colour=accent, opacity=0.3)
filter sharpen(amount=50)
filter noise(amount=10, monochrome=true)
```

### Blend modes

Two-layer compositing when combining textures:

multiply, screen, overlay, soft_light, hard_light, difference

### Layer effects

drop_shadow, inner_shadow, bevel, stroke, satin, pattern_overlay

## Texture cache

```c
typedef struct {
    uint32_t texture_id;
    uint32_t hash;          // hash of (rule_params + filter_stack)
    uint8_t *pixels;        // rendered RGBA bitmap
    uint32_t width, height;
    uint32_t ref_count;
    int dirty;              // needs re-render
} cached_texture_t;
```

Cache is per-facade-process. Same texture ID + same params = same bitmap.
Hash the params, check cache, return cached or render new.

## Rendering pipeline

```
1. masque-face receives theme data from masqued
2. masque_texture_load_theme() parses rules into internal state
3. Facade requests texture: masque_texture_render(texture_key)
4. Texture engine:
   a. Compute hash from (texture_key + rule_params)
   b. Check cache → return if hit
   c. Generate base geometry (rounded_rect, circle, etc.)
   d. Apply material (if any)
   e. Apply filter stack (ordered)
   f. Composite layers with blend modes
   g. Store in cache, return texture_id
5. Facade blits: draw_texture(x, y, texture_id)
6. Facade applies per-instance transforms: tint, opacity, scale
```

## Offline preview

CLI for theme designers:

```bash
masque-texture --theme mytheme.json --output textures/
masque-texture --theme mytheme.json --widget button --state hover --preview
```

Same rendering engine as runtime. Designers preview theme packs
before deployment.

## Texture explorer

A GUI tool (groucho tab or standalone) for browsing and editing textures.
Shows the 20 material textures, geometric primitives, composites, and
filter stacks. Live preview. Drag and drop into themes.

## v0.1 texture set

Small tiling reference textures shipped with the library. Minimal set
to prove the pipeline works:

```
assets/
  solid_white.png          16x16
  solid_black.png          16x16
  checkerboard.png         16x16
  gradient_h.png           16x16
  gradient_v.png           16x16
  circle.png               32x32
  rounded_rect.png         32x32
  drop_shadow.png          16x16
  brushed_metal.png        64x64  (tileable)
  wood_oak.png             64x64  (tileable)
  stone_slate.png          64x64  (tileable)
  fabric_linen.png         64x64  (tileable)
```

12 textures to start. Expand later.

## How textures get into the GUI

Textures are called from stylesheets. The existing stylesheet system
sends font and theme data via MSG_CONFIG. Textures would be additional
keys in the stylesheet — or a new stylesheet section, or a separate
stylesheet format. This is an ongoing design question.

What's clear:
- Textures are stylesheet-driven, not Blueprint-driven
- masqued owns the stylesheet, sends it to facades
- GUIs we write will be texturized. Older GUIs may not be.
- Textures are optional — facade renders normally without them

What's open:
- Do textures go in the existing masque-kv stylesheet, or a new format?
- Can apps override texture recipes per-blueprint (like Translate blocks)?
- Is there a separate `.texture` file, or everything in `[facade]` config?
- How does the texture explorer (groucho tab) browse and edit textures?

## Integration with masque architecture

- Theme data arrives via MSG_CONFIG (type 35) as masque-kv text
- Same format as existing stylesheet — no new wire format, no new message
- Texture parser reads colour/texture/primitive/filter definitions
- Font Types (from font_type.md) feed into texture font rendering
- Hot reload: facade reconnects, replays cached textures from theme rules
- libmasque-face calls and caches libmasque-texture

## Implementation

### Phase 1: Core library

1. Theme parser (rule types → internal state)
2. Geometric primitive generation (rounded_rect, circle, etc.)
3. RGBA bitmap cache with hash lookup
4. Basic API: create, load_theme, render, pixels, free

### Phase 2: Filters

5. Filter stack implementation (blur, shadow, glow, etc.)
6. Blend modes for two-layer compositing
7. Layer effects (drop_shadow, inner_shadow, bevel_emboss, stroke)
8. Invalidate on theme change

### Phase 3: Materials

9. Load material textures from shipped assets (stb_image)
10. Material + primitive compositing

### Phase 4: Widget integration

11. Integration with rapture and veneer
12. Capability adaptation (GPU vs terminal)

### Phase 5: Offline tool

13. CLI for theme preview and export
14. Theme pack format (.masquetheme)

## File layout

```
masque/src/texture/texture.c      Theme parsing, cache management
masque/src/texture/render.c       Texture rendering pipeline
masque/src/texture/primitives.c   Geometric primitive generation
masque/src/texture/filters.c      Filter stack implementation
masque/src/texture/materials.c    Material texture loading
masque/src/texture/texture.h      Public API
masque/src/texture/assets/        Material texture PNGs
```
