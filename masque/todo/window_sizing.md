# SqueezeBox — Window Sizing Proposal

> Status: Proposal — under discussion
> Author: Masque Team
> Date: 2026-07-11
>
> **SqueezeBox** — the Masque windowing paradigm. Viewport clipping, hover-to-swell,
> proportional scaling via du/%/em. Like an accordion that expands and contracts.

## Core Principle

Blueprints are abstract. They describe **what** the UI contains and **how** elements relate
proportionally. Facades resolve sizes to physical pixels at render time based on their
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
| Display unit | `du` | Screen / DPI | Facade maps 1du to physical pixels based on display density |
| Percent | `%`  | Parent container | Top-down only — resolved after parent is laid out |
| Em | `em` | Font size | 1em = current font size. Text-adjacent widgets scale with text |

**One rule:** all sizing resolves top-down. A child's `%` is resolved against its
parent's resolved size. No circular dependencies. No bottom-up resolution.

**Key property:** all three units are scale-invariant together. When the facade
applies a scale factor (zoom, DPI, hover-swell), every unit responds proportionally:

- `du` scales with the density/scaling transform
- `em` scales with font size, which scales with the transform
- `%` scales with the parent, which scales with the transform

This means viewport clipping, hover-to-swell, and DPI adaptation all work with
zero special cases. The facade maintains one number — the current scale factor —
and everything else follows.

### Display Units (du)

Density-independent units. Named `du` (not `px` or `dp`) to avoid confusion with
physical pixels or Android-specific terminology.

- 1 du = 1/96 inch (physical), regardless of screen DPI
- On a 96 DPI screen: 1 du = 1 physical pixel
- On a 192 DPI screen: 1 du = 2 physical pixels
- On a 384 DPI screen: 1 du = 4 physical pixels

The facade reads the display DPI and multiplies. Content stays the same physical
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

The facade maps these to its toolkit's layout model:

| Sizing mode | Clay | GTK3 | Qt | HTML/CSS |
|-------------|------|------|----|----------|
| `grow` | `CLAY_SIZING_GROW` | `hexpand=TRUE` | `QSizePolicy::Expanding` | `flex: 1` |
| `fit` | `CLAY_SIZING_FIT` | natural size | `QSizePolicy::Preferred` | `width: fit-content` |
| `fixed` | `CLAY_SIZING_FIXED` | `set_size_request()` | `setFixedWidth()` | `width: Ndu` |
| `percent` | `CLAY_SIZING_PERCENT` | (manual calc) | (manual calc) | `width: N%` |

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

## Window and Surface

### App Has Multiple Windows, Window Does Not

An App can contain multiple Window and Dialog children. Each becomes an OS-level
window within the same surface (session). A Window cannot contain sub-windows.

```
App[
  Window[ ... ]     # OS window #1
  Window[ ... ]     # OS window #2
  Dialog[ ... ]     # OS-level dialog
]
```

### Surface = Session = Window Set

A surface tracks the set of windows belonging to one app session. When an app
opens a new window dynamically, it's added to the surface's window list. The
surface ID is the session identifier — one surface, many OS windows.

### Static Window Lifecycle

All windows are declared in the Blueprint upfront. The facade creates all of them
at startup. Window lifecycle:

- **Show/hide** is controlled by signals — the app sends `onclick("show_settings")`,
  the facade shows the corresponding window
- **Close = hide** — the facade hides the GTK/Qt window but keeps it alive
- **No destroy** — windows are reused, not recreated
- **App counts visible windows** — when count reaches 0, app sends QUIT to masqued

### Closing a Window

When the user closes a window (OS close button, Escape, etc.):

1. Facade sends signal to app: `onclick("window_closed")` with window identifier
2. App decides: hide the window, or quit the entire session
3. If app wants to quit: sends `QUIT` to masqued
4. If app wants to keep running: hides the window, waits for next show signal

**Facade must NOT call `gtk_main_quit()` or equivalent on window close.**
The app owns the session lifecycle, not the facade.

## Viewport Clipping

Because layout is relative (`%`, `em`), the entire view scales proportionally
when the window is resized. Content reflows, nothing breaks. This enables a
"focus lens" — cropping the UI to show only what you care about.

### Rectangle Selection Mode

The primary viewport interaction is drag-to-select:

```
1. Hold Ctrl+Shift → cursor changes to crosshair
2. Drag a rectangle on the screen → facade clips rendering to that region
3. Ctrl+Shift+F → toggle clipped view / full view
4. Drag edges of the clipped region to resize the focus area
5. Escape → return to full view
```

The facade clips rendering to the viewport rectangle but keeps the full layout
alive underneath. Toggling between full and clipped view is instant — no
re-layout, no re-render of hidden content.

### Keyboard Shortcuts (Secondary)

For quick viewport adjustments without dragging:

| Shortcut | Action |
|----------|--------|
| `Ctrl+Shift+F` | Toggle clipped / full view |
| `Ctrl+Shift+R` | Reset to default (full) viewport |
| `Ctrl+Shift+H` | Clip to focused widget |
| `Ctrl+Shift+0` | Reset zoom level |

### Why This Works

The scale-invariant property of du/%/em means the layout is always coherent at
any viewport size. `%` children adjust to the window dimensions. `du` elements
maintain density-independence. `em` text scales with font size. You're panning
across a complete, proportionally-scaled UI — not zooming into a broken one.

### Use Cases

- **Focus mode**: Crop to a single form or panel. Block out distractions.
- **Multi-tasking**: Show left sidebar + right content side by side in split viewport.
- **Presentation**: Clip to just the relevant panel for screen sharing.
- **Accessibility**: Enlarge viewport to show more context for low-vision users.

## Hover-to-Swell

The widget under the cursor scales up for readability. The rest of the UI stays put.

**This is NOT trivially simple.** There are real UX problems to solve:

### The Problems

| Problem | Detail |
|---------|--------|
| **Which widgets?** | Swelling a Box swells everything inside — may be too much. Swelling just an Entry might break layout. |
| **Cursor slip** | User is typing in a swelled Entry, mouse drifts off → Entry shrinks → user loses context mid-keystroke. |
| **Lock/unlock** | Need a way to "pin" the swell so cursor can move freely while interacting. |
| **Scope** | Subtree scaling works for reading, not for interaction. An input field needs different treatment than a label. |

### Swell as a Widget

`Swell` is a non-rendering widget (like `Var`, like `Blueprint`). It creates a
"swell zone" — everything inside swells together as one unit.

```
Swell[
  mode("read")
  Label[ text("Important note") ]
]

Swell[
  mode("lock")
  Entry[ placeholder("Email") ]
]

Swell[
  mode("pin")
  Note[ text("Reference panel") ]
]
```

**Why a widget, not a property:**
- Scope is explicit — the children of Swell[] swell together
- No ambiguity about "which widgets swell" — it's the container's subtree
- Follows existing patterns (Var for bindings, Blueprint for i18n, Swell for zoom)
- The facade knows exactly which subtree to scale

**Swell properties:**

| Property | Values | Default | Description |
|----------|--------|---------|-------------|
| `mode` | `read`, `lock`, `peek`, `pin` | `read` | Swell behaviour |
| `scale` | 1.0–5.0 | 1.5 | Scale factor (capped by admin max) |
| `delay` | 0–2000 | 300 | Milliseconds before swell activates |

**Swell modes:**

| Mode | Rendering | Dismiss | Use case |
|------|-----------|---------|----------|
| `read` | Scale (pushes layout) | Auto on mouse leave | Labels, text panels — "just want to read this" |
| `lock` | Scale (pushes layout) | Click outside or Escape | Entries, buttons — "want to interact at larger size" |
| `peek` | Float (overlay) | Auto on mouse leave | Tooltips, hover previews — quick peek, no disruption |
| `pin` | Float (overlay) | Click outside or Escape | Pinned notes, reference panels — keep visible while working |

**Scale vs Float:**
- **Scale** (`read`/`lock`): surrounding widgets shift to make room. Layout reflows.
- **Float** (`peek`/`pin`): renders above surrounding content. Nothing moves.

**Scope nesting:**
```
Swell[ mode("read") Box[ Label[...] Label[...] ] ]
# The entire Box and both Labels swell as one unit

Swell[ mode("peek") Label[...] ]
# Just the Label swells, floats above
```

### Swell Lifecycle

**Scale mode (`read`/`lock`):**
```
1. Cursor enters Swell zone → delay (~300ms)
2. All children swell (scale factor applied to subtree), surrounding widgets shift
3. For mode("read"): mouse leave → auto-unswell, layout returns to normal
4. For mode("lock"): user CLICKS inside → swell LOCKS, lock icon appears top-right
5. User can move cursor freely — swell stays locked
6. User clicks lock icon, clicks outside, OR presses Escape → swell unlocks
7. If user hovers another Swell zone → previous unlocks, new one swells
```

**Float mode (`peek`/`pin`):**
```
1. Cursor enters Swell zone → delay (~300ms)
2. Children render as floating overlay above surrounding content
3. For mode("peek"): mouse leave → auto-dismiss, overlay disappears
4. For mode("pin"): user CLICKS → overlay pins in place, lock icon appears top-right
5. User clicks lock icon, clicks outside, OR presses Escape → overlay unpins
```

### Lock Indicator

When a Swell zone is in `lock` or `pin` mode and is active, a lock emoji appears
in the top-right corner of the swelled region:

```
┌──────────────────────┐
│ Content       🔒     │  ← lock emoji (U+1F512)
│                      │
│  Swelled widget      │
│  stays locked...     │
│                      │
└──────────────────────┘
```

- **Appears**: only when lock/pin mode is active and swell is locked
- **Emoji**: `🔒` (locked), `🔓` (unlocked) — Unicode, no custom assets
- **Clicked**: unlocks the swell (alternative to Escape or click-outside)
- **Scales with swell**: emoji is text, scales with `em` sizing
- **Non-intrusive**: small glyph, does not interfere with content

Why emojis work here: they're universal (every system renders them), scalable
(vector glyphs), instantly readable (everyone knows what a lock means), and
require zero assets — just Unicode text rendered by the facade's text engine.

### Swell Configuration

```
# Per Swell zone (Swell[] widget)
Swell[ mode("lock") scale(1.5) delay(200) ... ]
```

Swell is opt-in — only widgets inside a `Swell[]` zone swell. Widgets outside
Swell zones are unaffected regardless of admin policy.

### Admin Policy (Groucho)

The admin controls global swell behaviour via policy. This follows the same
trust hierarchy as translations: **admin > app**.

```
# Global policy (admin-controlled via groucho)
swell_policy("per-widget")      # default — respect Blueprint swell(true/false)
swell_policy("enabled")         # force ALL widgets to swell (accessibility)
swell_policy("disabled")        # NO widgets swell (kiosk, public terminal)
swell_max_scale(2.0)            # cap the scale factor
swell_delay(300)                # ms before swell activates
```

**Per-app overrides:**
```
swell_policy("disabled", app="public-terminal")   # kill swell for this app
swell_policy("enabled", app="notes-app")           # force swell for accessibility
```

**Resolution order (facade checks in this order):**
1. Admin policy for this app — `disabled` means no Swell zones activate, period
2. Admin global policy — `enabled` means all Swell zones activate, overriding mode to `lock`
3. Blueprint `Swell[]` zone — only checked if policy is `per-widget`
4. Default: no Swell zones unless explicitly declared

**Facades must implement swell.** It is a required capability, not optional.
If a facade cannot do subtree scaling, it must at minimum scale text for
readability when swell is active. A facade without swell support cannot claim
SqueezeBox compliance.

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

### Multi-Window App with Viewport

```
App[
  name("Photo Editor")
  version("2.0")

  Window[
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

  Dialog[
    title("Export")
    width(400du) height(300du)
    ...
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
    swell(false)
  ]
  Entry[
    placeholder("Password")
    width(30em)
    password(true)
    swell(false)
  ]
  Box[
    orientation("horizontal")
    Button[ text("Cancel") onclick("cancel") swell(true) ]
    Button[ text("Sign In") onclick("submit") sizing("grow") swell(true) ]
  ]
]
```

## The Scale Factor

Every dynamic sizing behaviour reduces to one number: the **scale factor**.

| Behaviour | Scale factor applied to |
|-----------|------------------------|
| DPI adaptation | Root (entire UI) |
| Hover-to-swell | Swelled subtree |
| Viewport zoom | Viewport region |
| Accessibility zoom | User-specified region |

The facade maintains a scale factor tree. Each subtree inherits its parent's
scale factor and can override it. Layout resolves bottom-up (child sizes) but
scales top-down (factor inheritance).

```
Root (scale: 1.0)
├── Sidebar (scale: 1.0) — normal
├── Content (scale: 1.0)
│   ├── Article (scale: 1.5) — swelled, locked
│   │   ├── Heading (inherits 1.5×)
│   │   └── Body (inherits 1.5×)
│   └── Sidebar (scale: 1.0) — unaffected
└── StatusBar (scale: 1.0) — normal
```

## Summary

| Concept | Model |
|---------|-------|
| Units | `du` (density), `%` (parent), `em` (font) |
| Sizing modes | `grow`, `fit`, `fixed`, `percent` |
| Constraints | `min_width`, `min_height`, `max_width`, `max_height` |
| Windows | App has multiple, Window does not. Surface = session = window set |
| Window lifecycle | Static — all declared upfront, show/hide via signals |
| Viewport | Drag-to-select rectangle, toggle clipped/full view |
| Swell | Per-widget property (`swell(off|read|lock|peek|pin)`), scale or float, auto-unswell or lock |
| Admin policy | Groucho: `swell_policy(enabled|disabled|per-widget)`, max scale, delay. Admin > app |
| Resolution | Top-down only, no circular dependencies |
