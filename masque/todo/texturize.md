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

masqued sends theme data as a structured message. Rules are small,
declarative, toolkit-agnostic.

### Rule types

```
RULE_COLOR:       [key:u16][r:u8][g:u8][b:u8][a:u8]
RULE_FONT:        [key:u16][size:u16][weight:u8][name_len:u16][name:utf8]
RULE_CORNER:      [key:u16][radius:u16]
RULE_SHADOW:      [key:u16][offset_x:i16][offset_y:i16][blur:u16][color_key:u16]
RULE_GRADIENT:    [key:u16][type:u8][color1_key:u16][color2_key:u16]
RULE_FILTER:      [key:u16][filter_type:u8][param_count:u8][params...]
RULE_TEXTURE:     [key:u16][source:u8][source_data...]
```

### Semantic keys

Keys map to widget properties via the Masque property system:

```
0x0010 = background_color
0x0011 = foreground_color
0x0012 = border_color
0x0013 = highlight_color
0x0014 = shadow_color
0x0020 = corner_radius
0x0021 = border_width
0x0030 = font_family
0x0031 = font_size
0x0032 = font_weight
0x0040 = shadow_offset_x
0x0041 = shadow_offset_y
0x0042 = shadow_blur
0x0050 = gradient_type
0x0051 = gradient_angle
```

## Texture types

### Geometric primitives (generated)

Power-of-two textures (16x16, 32x32) generated from theme rules:

| Category | Textures |
|----------|----------|
| Fills | solid_white, solid_black, checkerboard |
| Shapes | circle, rounded_rect, diamond, triangle |
| Gradients | horizontal, vertical, diagonal, radial |
| Effects | drop_shadow, inner_glow, bevel |
| Icons | arrow_up/down/left/right, close_x, hamburger, check, radio_dot, slider_handle |

### Material textures (loaded)

20 seamless photorealistic tiles, shipped with the library:

brushed_metal, wood_oak, wood_walnut, leather, velvet, carbon_fiber,
stone_marble, stone_slate, fabric_linen, fabric_tweed, plastic, rubber,
paper_watercolor, glass_frosted, enamel_baked, concrete, rust, denim,
cork, bamboo

### Composited textures (rendered)

Built by combining primitives + materials + filters:

```
button_normal = rounded_rect + gradient + drop_shadow
button_hover  = rounded_rect + gradient_lighter + drop_shadow + glow
button_active = rounded_rect + gradient_darker + inner_shadow
slider_track  = rounded_rect + gradient_horizontal + inner_shadow
slider_handle = circle + gradient + drop_shadow
progress_fill = rounded_rect + gradient_animated + glow
menu_bg       = rounded_rect + material_glass_frosted + blur
```

## Filter stack

Photoshop-style filter pipeline, applied in order:

| Filter | Params | Description |
|--------|--------|-------------|
| hue_shift | angle | Rotate hue wheel |
| saturation | amount | -100 to +100 |
| brightness | amount | -100 to +100 |
| contrast | amount | -100 to +100 |
| color_overlay | color, opacity | Flat colour wash |
| gradient_map | colors[] | Map luminance to gradient |
| blur | radius | Gaussian blur |
| sharpen | amount | Unsharp mask |
| emboss | angle, depth | Emboss effect |
| noise | amount, monochrome | Add grain |
| drop_shadow | x, y, blur, color | Drop shadow |
| inner_shadow | x, y, blur, color | Inner shadow |
| bevel_emboss | style, depth, size | Bevel effect |
| stroke | width, color, position | Border stroke |
| rounded_corners | radius | Clip to rounded rect |

### Blend modes (two-layer compositing)

multiply, screen, overlay, soft_light, hard_light, difference,
exclusion, color_dodge, color_burn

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

## API — `texture.h`

```c
typedef struct masque_texture masque_texture_t;

// Lifecycle
masque_texture_t *masque_texture_create(void);
void              masque_texture_free(masque_texture_t *t);

// Theme management
int masque_texture_load_theme(masque_texture_t *t, const uint8_t *data, uint32_t len);
int masque_texture_set_rule(masque_texture_t *t, uint16_t key, uint8_t type, const void *val);

// Texture rendering
uint32_t masque_texture_render(masque_texture_t *t, uint32_t widget_type,
                               uint32_t state, uint32_t *width, uint32_t *height);
const uint8_t *masque_texture_pixels(masque_texture_t *t, uint32_t texture_id);
int masque_texture_invalidate(masque_texture_t *t, uint16_t rule_key);

// Cache management
uint32_t masque_texture_cache_size(const masque_texture_t *t);
void     masque_texture_cache_clear(masque_texture_t *t);
```

## Rendering pipeline

```
1. masque-face receives theme data from masqued
2. masque_texture_load_theme() parses rules into internal state
3. Facade requests texture: masque_texture_render(widget_type, state)
4. Texture engine:
   a. Compute hash from (widget_type + state + rule_params)
   b. Check cache → return if hit
   c. Generate base geometry (rounded_rect, circle, etc.)
   d. Apply material (if any)
   e. Apply filter stack (ordered)
   f. Composite layers with blend modes
   g. Store in cache, return texture_id
5. Facade blits: draw_texture(x, y, texture_id)
```

## Widget state mapping

Each widget state maps to a texture:

```
Button:
  state=0 → button_normal
  state=1 → button_hover
  state=2 → button_active
  state=3 → button_disabled

Slider:
  state=0 → slider_track
  state=1 → slider_handle_normal
  state=2 → slider_handle_hover
  state=3 → slider_handle_active

Progress:
  state=0 → progress_track
  state=1 → progress_fill

Menu:
  state=0 → menu_bg
  state=1 → menu_item_hover
  state=2 → menu_item_active
```

## Facade capability negotiation

During handshake, facade declares rendering capabilities:

```
CAPABILITY_GPU        = 0x01  // hardware acceleration
CAPABILITY_ALPHA      = 0x02  // alpha blending
CAPABILITY_GRADIENT   = 0x04  // native gradients
CAPABILITY_BLUR       = 0x08  // blur filters
CAPABILITY_BITMAP     = 0x10  // raw bitmap blit
CAPABILITY_TEXT       = 0x20  // text rendering
```

Adaptation:
- GPU facade (rapture): shaders, high quality
- Cairo facade: Cairo API, medium quality
- Terminal facade: ASCII art blocks, low quality

## Animated textures

masqued can send frame sequences:

```
RULE_ANIMATION: [key:u16][frame_count:u16][frame_duration_ms:u16]
                [frame1_data...][frame2_data...]...
```

Facade loops through frames. Used for loading spinners, toggle
animations, progress bar fill, hover transitions.

## Offline preview

CLI tool for theme designers:

```bash
masque-texture --theme mytheme.json --output textures/
masque-texture --theme mytheme.json --widget button --state hover --preview
```

Same rendering engine as runtime. Designers preview theme packs
before deployment.

## Integration with masque-face

```c
void on_config(masque_face_t *f, const uint8_t *data, uint16_t len) {
    masque_texture_load_theme(texture, data, len);
}

void render_button(MyWidget *w) {
    uint32_t tex_id = masque_texture_render(texture, WIDGET_BUTTON, w->state, &w, &h);
    const uint8_t *pixels = masque_texture_pixels(texture, tex_id);
    draw_bitmap(w->x, w->y, w->w, w->h, pixels);
}
```

## Connection to existing masque architecture

- Theme data arrives via MSG_CONFIG (type 35) — already exists
- Stylesheet system sends font/theme data to facades — extend with texture rules
- Font Types (from font_type.md) feed into texture font rendering
- Title widget effects (flashing, marquee, drop_shadow) use texture pipeline
- Hot reload: facade reconnects, replays cached textures from theme rules

## Implementation

### Phase 1: Core library

1. Theme parser (rule types → internal state)
2. Geometric primitive generation (rounded_rect, circle, etc.)
3. RGBA bitmap cache with hash lookup
4. Basic API: create, load_theme, render, pixels, free

### Phase 2: Filters

5. Filter stack implementation (blur, shadow, glow, etc.)
6. Blend modes for two-layer compositing
7. Invalidate on theme change

### Phase 3: Materials

8. Load material textures from shipped assets (stb_image or libpng)
9. Material + primitive compositing

### Phase 4: Widget integration

10. Widget state mapping (button, slider, progress, menu, etc.)
11. Integration with rapture and veneer
12. Capability negotiation during FACE_HELLO

### Phase 5: Animation

13. Frame sequence support
14. Hover transition rendering

### Phase 6: Offline tool

15. CLI for theme preview and export
16. Theme pack format (.masquetheme)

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
