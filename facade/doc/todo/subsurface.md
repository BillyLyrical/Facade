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