# SubSurface & App Composition

> Status: PARKED — post-demo Committee design. The motivating use case is real;
> the mechanism decisions are not made. Do not implement from this doc.
> Date: 2026-07-15 (revised; merged with service_app.md)
> Related: `../doc/wire.md` (signals scoped by surface_id), `capabilities.md`

## The glorious use case

Facade's true purpose is the front of reliable complex music systems.
The mental model is **Eurorack modular synthesis**:

- **Modules** = apps (oscillators, filters, sequencers — each with logic + UI)
- **Rack** = parent session that hosts them
- **Patch cables** = signals between modules (already exist, scoped by surface_id)
- **Power rails** = shared state (namespaced var bus — future, Committee)

A rack is assembled once (like a patch), not dynamically embedded mid-performance.
The style question: does each module own its look, or does the rack enforce one?

## Two kinds of embedding

### Model A — Frame holds separate faces

Each module uses its own face and style. The rack is just a frame holding
them together — a container widget that positions independent surfaces.

```
Rack (parent app)
  ├── Module 1 → own session, own face, own style
  ├── Module 2 → own session, own face, own style
  └── Module 3 → own session, own face, own style
```

- Modules are truly independent — change one without touching others
- Visual result: eclectic (each module looks like itself)
- Mechanism: facaded spawns each module as a separate surface; parent's face
  positions them in a layout. Or (Model B future): separate face processes,
  GtkSocket/GtkPlug embedding.
- Signals between modules route naturally by surface_id — patch cables work
  without any new machinery.

### Model B — Rack composes master blueprint

The rack assembles ONE blueprint from all sub-blueprints. One face renders
everything. The rack enforces style.

```
Rack logic: "I'm hosting modules A, B, C"
  → facaded merges their blueprints into one tree
  → sends ONE NEW_SURFACE to the face
  → face renders one cohesive UI
```

- Visual result: cohesive — the rack looks like one instrument
- Mechanism: facaded composes trees at assembly time (not runtime embedding).
  Each module's blueprint contributes a subtree; the rack's layout positions them.
- Style: one stylesheet applies to all. Modules that need special rendering
  declare it in their blueprint; the rack can override or respect per-module.
- Signals still route by surface_id within the composed tree (or even within
  one surface if truly merged).

### The style question (unresolved)

| | Model A: module owns style | Model B: rack enforces style |
|--|--|--|
| Analogy | Every pedal has its own enclosure art | All modules match the rack's finish |
| Flexibility | High — modules are independent | Low — style changes ripple everywhere |
| Cohesion | Eclectic | One instrument |
| Complexity | Simpler per-module | Rack must compose/merge blueprints |

For music: Model B probably wins (a Eurorack looks like one instrument).
But some modules (oscilloscope, waveform display) might genuinely need their
own rendering regardless of rack theme. Hybrid possible: rack enforces base
style, modules may declare exceptions.

Committee decides. Both models must remain open — architecture should not
close off either.

## Inter-module communication (the patch cables)

### What already works: signals

Signals are scoped by `surface_id` in the wire header. Module A sends a signal
to module B's surface — facaded routes it. No new opcodes, no new protocol.
This is the patch cable: async, fire-and-forget, naturally scoped.

```
Module A logic → signal("note_on", target=surface_2)
  → facaded routes to Module B's session
  → Module B receives on_signal callback
```

### Service contracts (signal-pair convention)

A "service app" is not special infrastructure — it's an app that responds to
signals with results. The convention:

```
Requester sends: signal "pick_file" { mode: "open", filter: "*.face" }
Service replies: signal "file_picked" { path: "/home/user/file.face" }
```

Named services (filepicker, clipboard, notifications) are a small fixed
vocabulary. Adding one is deliberate, not accidental. The request/response
shape IS the API — no free-form var namespaces to pollute.

This avoids the namespace chaos that killed inter_app_comms: no arbitrary
cross-app var reads/writes, no discovery protocol, no general-purpose bus.
Just named signal pairs between apps that declared they speak them.

### Shared state (the power rails — future)

The `@` namespaced var bind inside a SubSurface subtree:

```
SubSurface[ app("oscillator")
  Box[
    Label[ text(Var[bind("@frequency")]) ]     ← parent reads child's var
    Entry[ value(Var[bind("@waveform")]) ]     ← parent writes to child
  ]
]
```

`@` prefix = scoped to the embedded module's session. Outside a SubSurface,
`@foo` is invalid (compile error). The binding is declared in the blueprint —
visible, reviewable, lintable. Not runtime discovery.

This is contained chaos: one parent ↔ one child per SubSurface widget, static
declaration, spec pipeline can validate ("does oscillator actually expose
`frequency`?"). But it IS coupling — and coupling at scale becomes the
namespace problem inter_app_comms died from.

**v1 stance:** signals only (patch cables). The `@` bind is a future feature
if a named consumer genuinely needs shared state that signals can't express.
Architecture must not close it off, but it doesn't ship without a reason.

## Widget: SubSurface (Model A placeholder)

For Model A embedding, the blueprint declares a container:

```
SubSurface[ app("oscillator") ]
```

Properties (minimal):

| Property | Type | Description |
|----------|------|-------------|
| `app` | string (Var-bindable) | App name to embed |
| `visible` | bool (Var-bindable) | Show/hide. Default: true |
| `expandable` | bool | Fill parent container. Default: true |

One child allowed: `fallback` widget rendered while loading or on failure.

Parent logic triggers embedding via bind API:
```c
facade_bind_embed(b, "oscillator");
facade_bind_unembed(b, "oscillator");
```

SubSurface is a placeholder. Logic decides when to fill it.

### Signal routing (Model A)

Signals are naturally scoped by surface_id — no prefix needed:
- Parent app's signals: `surface_id = parent_surface`
- Embedded module's signals: `surface_id = embedded_surface`

Face routes to correct app based on surface_id in the header.

### Crash handling

Embedded module dies → facaded detects (waitpid) → notifies parent's face →
SubSurface shows fallback. Same pattern as face crash today. No new machinery.

## What exists vs what needs building

| Piece | State |
|-------|-------|
| Signals between apps | Works today (scoped by surface_id) |
| facaded spawn/attach | Works (REGISTER lifecycle) |
| SubSurface widget spec | Does not exist |
| `facade_bind_embed()` API | Does not exist |
| Blueprint composition (Model B) | Does not exist |
| `@` namespaced var bind | Does not exist; syntax undecided |
| Service registry / discovery | Does not exist; Committee territory |

## Open questions (Committee)

1. Model A vs Model B — or both, with rack choosing per-module?
2. Style enforcement: rack-wide stylesheet, per-module override, or hybrid?
3. `@` var bind: ship when? What validation does the spec pipeline do?
4. Service vocabulary: who curates the list of standard service names?
5. Blueprint composition (Model B): merge at facaded level or at app logic level?
6. Embed allowlist: user prefs via groucho, or blueprint declaration sufficient?
7. Multiple SubSurface widgets per parent — any limit?
8. Hot reload of embedded module: re-send tree, or full restart?

## Migration path (when picked up)

1. **Signals-only composition** — no new code needed; apps already talk via signals
2. **SubSurface widget (Model A)** — spec + veneer implementation + bind API
3. **Blueprint composition (Model B)** — facaded tree merge + single NEW_SURFACE
4. **`@` var bind** — syntax, spec validation, runtime resolution
5. **Service conventions** — named signal pairs, optional registry

Steps 1–2 are implementable with a named consumer. Steps 3–5 are Committee design.

---

## Appendix: Embedded Surface widget (from new_widgets.md)

A widget that renders another app's UI inside the parent app's window.
Like an `<iframe>` for facade — one app embeds another's surface.

### Blueprint syntax

```
App[ Window[ Box[ orientation("vertical")
  Label[ text("Font Manager") ]
  Surface[ app("fonzie") expandable(true) ]
  Button[ text("Close") onclick("closeEmbedded") ]
] ] ]
```

### Architecture

```
Parent App (groucho)              Embedded App (fonzie)
       │                                │
       ├──BIND──▶ facaded              ├──BIND──▶ facaded
       │          │                     │          │
       │          ├── spawn veneer──────┤          │
       │          │   (parent face)   │          │
       │          │                     │          │
       │          ├── receives parent   │          │
       │          │   tree + embedded   │          │
       │          │   surface ref       │          │
       │          │                     │          │
       │          ├── sends embedded    │          │
       │          │   tree into GTK     │          │
       │          │   container of      │          │
       │          │   parent widget     │          │
```

### Two rendering models

**Model A: Same face process (recommended)**
- Parent's veneer renders both trees
- Embedded app's tree arrives via facaded, veneer creates GTK widgets inside parent's container
- Signals from embedded widgets routed back through parent's face connection
- Pros: Low overhead, single process, no extra windows
- Cons: Embedded app's tree must fit parent's widget model

**Model B: Separate face process**
- Embedded app gets its own veneer process
- Veneer creates an offscreen window, parent embeds it via GtkSocket/GtkPlug (X11) or GtkFixed (Wayland)
- Pros: Full isolation, each app can use different face
- Cons: Extra process, platform-specific embedding, more complex

### Wire protocol additions (stale proposals — opcodes 80–83 unassigned)

```
MSG_EMBED_SURFACE  (opcode 80)  parent → facaded
  - app_name: string (target app to embed)

MSG_EMBED_TREE     (opcode 81)  facaded → parent face
  - parent_surface_id: u16
  - embedded_surface_id: u16
  - tree data: bytes (embedded app's widget tree)

MSG_EMBED_VAR      (opcode 82)  bidirectional
  - embedded_surface_id: u16
  - var updates routed between parent and embedded app

MSG_EMBED_SIGNAL   (opcode 83)  embedded → parent
  - embedded_surface_id: u16
  - signal_name: string
  - prefixed as "embedded_<app>_<signal>"
```

### Parent app API (bind library)

```c
// Register an embedded surface handler
facade_bind_on_embed(b, "fonzie", on_embed, userdata);

// Push vars to embedded app
facade_bind_send_embed_var_string(b, "fonzie", "status", "hello");

// Close embedded surface
facade_bind_close_embed(b, "fonzie");
```

### Veneer implementation

In widget.c, new `w_surface()`:
1. Read `app("fonzie")` property
2. Create a GtkBox as placeholder container
3. When MSG_EMBED_TREE arrives, parse embedded tree and build GTK widgets inside the container
4. Wire signals from embedded widgets to parent's face connection (prefixed)

### Use cases

- **Groucho + Fonzie**: Embed font picker inside groucho's Language tab
- **Groucho + any app**: Preview an app's UI before launching it
- **Dashboard**: Multiple app surfaces in a single window
- **Wizard**: Step-by-step flow where each step is a separate app

### Complexity: High

Requires changes to: spec (new widget), wire protocol (3 new messages),
facaded (embed routing), veneer (widget creation + signal routing),
bind library (embed API), parent app (embed handling).

### Migration path

Start with Model A (same face). The face receives the parent tree
with a Surface widget, then receives the embedded tree separately.
The face builds both into the same GTK hierarchy. No extra processes.
Later, Model B can be added for cross-face embedding.