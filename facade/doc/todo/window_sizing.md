# SqueezeBox — Window Sizing Proposal

> Status: Proposal — sizing model live for discussion; viewport/swell speculative
> Date: 2026-07-11 (revised 2026-12; window/surface sections corrected to settled model)
> Related: `window_positioning.md` (persistence, settled multi-window model),
> `../doc/wire.md` (three-body close protocol)

## Core Principle

Blueprints are abstract. They describe **what** the UI contains and **how** elements relate
proportionally. Faces resolve sizes to physical pixels at render time based on their
toolkit, screen context, and user preferences.

**The Blueprint never knows where it will render.** A phone, a 4K monitor, a terminal —
the same Blueprint must produce a coherent layout in all of them.

## The Problem with Absolute Sizes

Hardcoded pixel values break across contexts:

| Blueprint says | Phone (360px) | Desktop (1920px) | 4K (3840px) |
|---------------|---------------|-------------------|-------------|
| `width(400)` | Full-width | 21% of screen | 10% of screen |
| `width(800)` | Overflows! | 42% of screen | 21% of screen |

The author cannot predict the rendering context. Absolute sizes are the wrong
abstraction.

## Three Units, Three Reference Frames

| Unit | Symbol | Reference Frame | Resolution |
|------|--------|----------------|------------|
| Display unit | `du` | Screen / DPI | Face maps 1du to physical pixels based on display density |
| Percent | `%`  | Parent container | Top-down only — resolved after parent is laid out |
| Em | `em` | Font size | 1em = current font size. Text-adjacent widgets scale with text |

**One rule:** all sizing resolves top-down. A child's `%` is resolved against its
parent's resolved size. No circular dependencies. No bottom-up resolution.

**Key property:** all three units are scale-invariant together. When the face
applies a scale factor (zoom, DPI, hover-swell), every unit responds proportionally:

- `du` scales with the density/scaling transform
- `em` scales with font size, which scales with the transform
- `%` scales with the parent, which scales with the transform

### Display Units (du)

Density-independent units. Named `du` (not `px` or `dp`) to avoid confusion with
physical pixels or Android-specific terminology.

- 1 du = 1/96 inch (physical), regardless of screen DPI
- On a 96 DPI screen: 1 du = 1 physical pixel
- On a 192 DPI screen: 1 du = 2 physical pixels
- On a 384 DPI screen: 1 du = 4 physical pixels

The face reads the display DPI and multiplies. Content stays the same physical
size across screens.

For **sizing to the window** (not absolute physical size), use `%`.
For **density-independent absolute sizing** (icons, spacers, images), use `du`.

### Percent (%)

Always relative to the parent container's resolved content area.

```
Box[
  Sidebar[ width(25%) ... ]     # 25% of Box's width
  Content[ width(75%) ... ]     # 75% of Box's width
]
```

**Rules:**
- `%` resolved top-down, never bottom-up
- Parent must have a resolved size before child `%` is calculated
- `sizing("grow")` parents always have a resolved size (fills available space)
- `%` on a child of a `sizing("fit")` parent is an error (parent size depends on
  child, child depends on parent → circular)

### Em (em)

Relative to the current font size. 1em = one character width in the current font
(approximately — actual width varies by glyph, but this is the design intent).

Changed by `font` (typeface) and `font_size` (point size). A widget with a local
`font_size(18)` override has larger em than one at the default 14pt.

```
Entry[ width(24em) ... ]        # ~24 characters wide
Entry[ width(40em) ... ]        # ~40 characters wide (wider field)
```

**Use cases:**
- Text input sizing: `width(24em)` = "24 characters visible"
- Line height: implicitly handled by toolkit
- Spacing relative to text: `margin(1em)` = gap equal to one line of text

## Sizing Model

### Sizing Modes

Every widget can have a `sizing` property. A property has **one value** —
`sizing("grow")` OR `sizing("fixed")`, not both.

| Mode | Behaviour | Default for |
|------|-----------|-------------|
| `grow` | Fill available space (parent distributes remaining space equally among grow children) | Box, Window, ScrolledViewport, Grid |
| `fit` | Size to content (shrink-wrap around children) | Button, Label, Checkbox |
| `fixed` | Explicit size via width/height (in du, %, or em) | Image, Spacer |
| `percent` | Explicit percentage of parent (via width/height) | Sidebar, Panel |

The face maps these to its toolkit's layout model:

| Sizing mode | FLTK | GTK3 | Qt | HTML/CSS |
|-------------|------|------|----|----------|
| `grow` | expand | `hexpand=TRUE` | `QSizePolicy::Expanding` | `flex: 1` |
| `fit` | natural size | natural size | `QSizePolicy::Preferred` | `width: fit-content` |
| `fixed` | `set_size()` | `set_size_request()` | `setFixedWidth()` | `width: Ndu` |
| `percent` | (manual calc) | (manual calc) | (manual calc) | `width: N%` |

### Width and Height Properties

`width` and `height` accept values with units:

```
width(300du)      # 300 display units
width(50%)        # 50% of parent
width(24em)       # 24 ems
width(300)        # bare number = du (default unit)
```

**Bare numbers default to `du`** — `width(300)` is equivalent to `width(300du)`.

### Min / Max Constraints

Widgets can specify bounds that apply regardless of sizing mode:

```
Entry[
  width(24em)
  min_width(200du)
  max_width(600du)
]
```

- `min_width` / `min_height`: widget will not shrink below this
- `max_width` / `max_height`: widget will not grow beyond this
- Constraints use the same units as width/height (du, %, em)

These are the "MUST be this big to be fit for purpose" cases:
- A text entry must be at least 200du wide to be usable
- A sidebar must not exceed 40% of the window
- An icon must be exactly 32du × 32du (fixed, no constraints needed)

## Window and Surface (settled model)

**Settled (2026-12-19): one window = one surface, one surface = one window.**

An App can contain multiple Window and Dialog children. Each becomes its own
surface within the session — not windows-within-one-surface. Multi-window is
multi-surface in one session (`actual_command_flow.md` Topology A).

```
App[
  Window[ ... ]     # surface 1 — own lifecycle, own geometry row
  Window[ ... ]     # surface 2 — independent
  Dialog[ ... ]     # surface 3 — e.g. Export dialog
]
```

[X] closes that surface only. `SURFACE_CLOSED` carries `remaining` (sibling
surfaces); the **app** decides whether to close the rest and exit via QUIT.
The three-body protocol (`wire.md`) handles close/reopen per surface.

This supersedes the old "surface = window set" model. See `window_positioning.md`
for the full settled decision and its implications for geometry persistence.

### Per-surface sizing

Each surface (window) has its own:
- Geometry (x, y, w, h) — persisted per `(app_identity, surface_key)`
- Sizing constraints — declared in that Window's blueprint subtree
- Lifecycle — independent close/reopen via three-body protocol

A moving Export dialog is its own surface and its own geometry row — it cannot
steal the main window's rect.

## Examples

### Simple Single-Window App

```
Window[
  title("Notes")
  Box[
    orientation("vertical")
    Entry[ placeholder("Search...") width(100%) ]
    Box[
      orientation("horizontal")
      Sidebar[ width(25%) ... ]
      Content[ sizing("grow") ... ]
    ]
  ]
]
```

### Multi-Window App (multi-surface)

Each Window is its own surface. They are independent — different geometry,
different lifecycle, different close timing.

```
App[
  name("Photo Editor")

  Window[                          # surface 1: main editor
    title("Editor")
    Box[
      Toolbar[ ... ]
      Box[
        orientation("horizontal")
        Toolbox[ width(15%) ... ]
        Canvas[ sizing("grow") ... ]
        Properties[ width(20%) ... ]
      ]
      StatusBar[ ... ]
    ]
  ]

  Window[                          # surface 2: export dialog
    title("Export")
    width(400du) height(300du)
    Box[ ... ]
  ]
]
```

### Form with Constraints

```
Box[
  orientation("vertical")
  Entry[
    placeholder("Email")
    width(30em)
    min_width(200du)
    max_width(500du)
  ]
  Entry[
    placeholder("Password")
    width(30em)
    password(true)
  ]
  Box[
    orientation("horizontal")
    Button[ text("Cancel") onclick("cancel") ]
    Button[ text("Sign In") onclick("submit") sizing("grow") ]
  ]
]
```

## The Scale Factor

Every dynamic sizing behaviour reduces to one number: the **scale factor**.

| Behaviour | Scale factor applied to |
|-----------|------------------------|
| DPI adaptation | Root (entire UI) |
| Viewport zoom | Viewport region |
| Accessibility zoom | User-specified region |

The face maintains a scale factor tree. Each subtree inherits its parent's
scale factor and can override it. Layout resolves bottom-up (child sizes) but
scales top-down (factor inheritance).

```
Root (scale: 1.0)
├── Sidebar (scale: 1.0) — normal
├── Content (scale: 1.0)
│   ├── Article (scale: 1.5) — zoomed
│   │   ├── Heading (inherits 1.5×)
│   │   └── Body (inherits 1.5×)
│   └── Sidebar (scale: 1.0) — unaffected
└── StatusBar (scale: 1.0) — normal
```

---

## Speculative — viewport clipping and hover-to-swell

> The following sections are design exploration with no named consumer,
> no implementation, and no Committee decision. They are preserved because
> the ideas are good and the scale-invariant property makes them feasible —
> but they are NOT part of any build plan. Do not implement from here.

### Viewport Clipping

Because layout is relative (`%`, `em`), the entire view scales proportionally
when the window is resized. Content reflows, nothing breaks. This enables a
"focus lens" — cropping the UI to show only what you care about.

**Rectangle Selection Mode:**

1. Hold Ctrl+Shift → cursor changes to crosshair
2. Drag a rectangle on the screen → face clips rendering to that region
3. Ctrl+Shift+F → toggle clipped view / full view
4. Drag edges of the clipped region to resize the focus area
5. Escape → return to full view

The face clips rendering to the viewport rectangle but keeps the full layout
alive underneath. Toggling between full and clipped view is instant — no
re-layout, no re-render of hidden content.

**Use cases:**
- Focus mode: crop to a single form or panel
- Multi-tasking: show left sidebar + right content in split viewport
- Presentation: clip to just the relevant panel for screen sharing
- Accessibility: enlarge viewport for low-vision users

### Hover-to-Swell

The widget under the cursor scales up for readability. The rest of the UI stays put.

**Swell as a Widget:** `Swell` is a non-rendering container (like `Var`, like
`Blueprint`). It creates a "swell zone" — everything inside swells together as one unit.

```
Swell[ mode("read") Label[ text("Important note") ] ]
Swell[ mode("lock") Entry[ placeholder("Email") ] ]
Swell[ mode("pin")  Note[ text("Reference panel") ] ]
```

**Swell modes:**

| Mode | Rendering | Dismiss | Use case |
|------|-----------|---------|----------|
| `read` | Scale (pushes layout) | Auto on mouse leave | Labels, text panels |
| `lock` | Scale (pushes layout) | Click outside or Escape | Entries, buttons — interact at larger size |
| `peek` | Float (overlay) | Auto on mouse leave | Tooltips, hover previews |
| `pin` | Float (overlay) | Click outside or Escape | Pinned notes, reference panels |

**Scale vs Float:**
- Scale (`read`/`lock`): surrounding widgets shift to make room. Layout reflows.
- Float (`peek`/`pin`): renders above surrounding content. Nothing moves.

**Admin policy (groucho):** `swell_policy(enabled|disabled|per-widget)`, max scale, delay. Admin > app. Faces must implement swell or cannot claim SqueezeBox compliance.

### Why these are speculative

- No named consumer has asked for viewport clipping or hover-to-swell
- Both require significant face-side work (subtree scaling, overlay rendering)
- Swell would need `facade/spec/` approval (new widget + properties)
- The scale-invariant property of du/%/em makes them *feasible* — that's the
  connection to the sizing model above. When a consumer appears, the foundation
  is ready.

## Summary

| Concept | Model | Status |
|---------|-------|--------|
| Units | `du` (density), `%` (parent), `em` (font) | Proposal — live for discussion |
| Sizing modes | `grow`, `fit`, `fixed`, `percent` | Proposal |
| Constraints | `min_width`, `min_height`, `max_width`, `max_height` | Proposal |
| Windows | One window = one surface. Multi-window = multi-surface | **Settled** (2026-12-19) |
| Window lifecycle | Per-surface three-body close/reopen | **Settled** (`wire.md`) |
| Geometry persistence | Per `(app_identity, surface_key)` in DB | Committee (`window_positioning.md`) |
| Viewport clipping | Drag-to-select rectangle, toggle clipped/full | Speculative — no consumer |
| Hover-to-swell | Per-zone scale or float, lock/pin modes | Speculative — no consumer |