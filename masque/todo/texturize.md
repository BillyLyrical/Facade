# Texturize — Texture Rendering Engine

> Status: Proposal
> Date: 2026-07-12

## What it is

The broker renders themed textures. The facade is a pure consumer. It
receives bitmap arrays and blits them. Even terminal facades get bitmaps.

```
masqued (broker)
  Receives theme rules from config
  Renders all textures via libmasque-texture
  Caches rendered bitmaps
  Sends bitmap arrays to facades
        │
        ▼
Facade (rapture, veneer, waxeye, terminal, VR, pdf)
  Just calls draw_texture(x, y, texture_id)
  Optionally applies cheap overlays (tint, opacity, scale)
```

## Why broker renders

1. **Radical facade simplicity.** No shader pipeline, no filter VM.
   Facade calls `draw_texture()`. Even ncurses gets bitmaps.
2. **Deterministic consistency.** Same texture ID + params produce
   bit-identical output on desktop, web, terminal, VR, PDF.
3. **Efficient caching.** Broker caches rendered textures. Shared
   across all logic processes. User texture library shared across
   all apps.
4. **Offloading.** Smartphone facade blits from shared memory,
   GPU stays idle. Cloud broker can render remotely and stream
   compressed textures.
5. **Security.** Facade never parses filter expressions or loads
   arbitrary files. Broker validates all textures.
6. **Versioned ABI.** Facade negotiates texture protocol version
   during handshake. Older facades get bitmaps; newer ones can
   optionally render locally.

## Geometric primitives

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

## Material textures

20 seamless photorealistic tiles shipped with the library:

brushed_metal, wood_oak, wood_walnut, wood_ash, leather, velvet,
carbon_fiber, stone_marble, stone_slate, fabric_linen, fabric_tweed,
plastic, rubber, paper_watercolor, glass_frosted, enamel_baked

## Composited textures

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

Photoshop-style pipeline, applied in order:

| Filter | Params | Description |
|--------|--------|-------------|
| hue_shift | angle | Rotate hue wheel |
| saturation | amount | -100 to +100 |
| brightness_contrast | bright, contrast | Adjust tone |
| levels | low, mid, high | Tone mapping |
| color_overlay | color, opacity | Flat colour wash |
| gradient_map | colors[] | Map luminance to gradient |
| blur | radius | Gaussian blur |
| sharpen | amount | Unsharp mask |
| emboss | angle, depth | Emboss effect |
| noise | amount, monochrome | Add grain |
| tile_scale | scale_x, scale_y | Tile and scale |
| rotate_angle | angle | Rotation |

### Blend modes (two-layer compositing)

multiply, screen, overlay, soft_light, hard_light, difference

### Layer effects

drop_shadow, inner_shadow, bevel_emboss, stroke, satin, pattern_overlay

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

Cache is per-broker-process, shared across all facade connections.
Same texture ID + same params = same bitmap. Hash the params, check
cache, return cached or render new.

## Hybrid model

Broker pre-renders static theme textures. Facade applies cheap
per-instance overlays for dynamic states:

- **tint** — colour wash over pre-rendered texture
- **opacity** — fade in/out for hover transitions
- **scale** — swell/shrink for hover-to-swell

This keeps the broker's rendering load predictable while letting
facades handle per-widget dynamics without round-tripping to the broker.

## Animated textures

Broker produces frame sequences:

```
RULE_ANIMATION: [key:u16][frame_count:u16][frame_duration_ms:u16]
                [frame1_data...][frame2_data...]...
```

Facade loops through frames. Used for loading spinners, toggle
animations, progress bar fill, hover transitions.

## Widget state mapping

```
Button:
  state=0 → button_normal
  state=1 → button_hover  (facade applies tint + opacity)
  state=2 → button_active (facade applies tint + scale)
  state=3 → button_disabled (facade applies opacity)

Slider:
  state=0 → slider_track
  state=1 → slider_handle_normal
  state=2 → slider_handle_hover  (facade applies tint)
  state=3 → slider_handle_active (facade applies scale)

Progress:
  state=0 → progress_track
  state=1 → progress_fill

Menu:
  state=0 → menu_bg
  state=1 → menu_item_hover  (facade applies tint)
  state=2 → menu_item_active (facade applies tint)
```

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
1. masqued receives theme data from config
2. masque_texture_load_theme() parses rules
3. Facade requests texture: masque_texture_render(widget_type, state)
4. Texture engine:
   a. Hash from (widget_type + state + rule_params)
   b. Check cache → return if hit
   c. Generate base geometry (rounded_rect, circle, etc.)
   d. Apply material (if any)
   e. Apply filter stack (ordered)
   f. Composite layers with blend modes
   g. Store in cache, return texture_id
5. Facade blits: draw_texture(x, y, texture_id)
```

## Offline preview

CLI for theme designers:

```bash
masque-texture --theme mytheme.json --output textures/
masque-texture --theme mytheme.json --widget button --state hover --preview
```

Same rendering engine as runtime. Designers preview theme packs
before deployment.

## Connection to masque architecture

- Theme data arrives via MSG_CONFIG (type 35) — already exists
- Stylesheet system sends font/theme data — extend with texture rules
- Font Types (from font_type.md) feed into texture font rendering
- Title widget effects (flashing, marquee, drop_shadow) use texture pipeline
- Hot reload: facade reconnects, broker replays cached textures
- libmasque-texture links to libmasque-bind for IPC — sends rendered
  bitmaps to facades over the existing BIND channel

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

11. Widget state mapping (button, slider, progress, menu, etc.)
12. Hybrid model: broker static + facade dynamic overlays
13. Integration with rapture and veneer

### Phase 5: Animation

14. Frame sequence support
15. Hover transition rendering

### Phase 6: Offline tool

16. CLI for theme preview and export
17. Theme pack format (.masquetheme)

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
