# SubSurface Widget — Embedded App Surface

> Status: Design exploration (speculative, not ready to implement)
> Date: 2026-07-15
> Complexity: High

## What It Does

SubSurface is a widget that renders another app's UI inside the parent app's
window. Like an `<iframe>` for Masque — one app embeds another's surface.

Each embedded app has its own session, logic process, and signal scope.
The parent app and embedded app communicate through masqued's normal IPC.

SubSurface is one consumer of inter-app comms (see `todo/inter_app_comms.md`).
Other consumers include service apps, admin monitoring, and general app-to-app
data sharing.

## Design Decisions

### Rendering Model: Start with A, upgrade path to B

**Model A (v1):** Same facade process. Parent's veneer renders both trees.
Embedded app's tree arrives via masqued, veneer creates GTK widgets inside
SubSurface's GtkBox container.

**Model B (future):** Separate facade process. Embedded app gets its own
veneer. Parent embeds it via GtkSocket/GtkPlug (X11) or similar.

Architecture must not close off Model B. The facade API and wire format
should work for both models.

### Data Flow: Opaque, open for hybrid

SubSurface is opaque by default. Parent and embedded app communicate
through masqued's normal signal mechanism — no special routing, no
namespaced vars. Signals are naturally scoped by `surface_id` in the
message header.

Architecture should be open to future hybrid mode (namespaced var
exposure via inter-app comms) without breaking the opaque model.

### Security: Logic requests, masqued enforces

```
Parent logic: "I want to embed fonzie"
    → masqued checks user prefs / allowlist
    → If allowed: spawn/attach, send tree
    → If denied: send error, SubSurface shows fallback
```

Facade never starts apps. masqued is the gatekeeper.

### Embed Trigger: Hybrid

Blueprint declares the capability:
```
SubSurface[ app("fonzie") ]
```

Parent logic triggers the actual embedding via bind API:
```c
masque_bind_embed(b, "fonzie");   // start embedding
masque_bind_unembed(b, "fonzie"); // stop embedding
```

SubSurface is a placeholder. The logic decides when to fill it.

## Blueprint Syntax

### Minimal
```
SubSurface[ app("fonzie") ]
```

### With fallback content
```
SubSurface[ app("fonzie")
  fallback(Button[ text("Click to load") onclick("load_font_picker") ])
]
```

### Dynamic app name (Var binding)
```
SubSurface[ app(Var[bind("target_app")]) fallback(Label[ text("Select an app")]) ]
```

### Visible control
```
SubSurface[ app("fonzie") visible(Var[bind("show_picker")]) ]
```

## Properties (v1 — minimal)

| Property | Type | Description |
|----------|------|-------------|
| `app` | string (Var-bindable) | App name to embed. Supports Var for dynamic switching. |
| `visible` | bool (Var-bindable) | Show/hide embedded surface. Default: true. |
| `expandable` | bool | Fill parent container. Default: true. |

## Child Widgets

SubSurface allows exactly one child: the `fallback` widget. This is
rendered while the embedded app is loading or if embedding fails.

```
SubSurface[ app("fonzie")
  fallback(Label[ text("Loading...") ])
]
```

If no fallback is declared, SubSurface shows nothing until embedded
app connects.

## Architecture

### Model A: Same Facade Process

```
Parent App Logic
    │
    ├──masque_bind_embed("fonzie")──▶ masqued
    │                                  │
    │                                  ├── spawn fonzie logic
    │                                  ├── fonzie registers blueprint
    │                                  ├── masqued parses fonzie tree
    │                                  │
    │                                  ├── sends MSG_NEW_SURFACE (parent tree)
    │                                  │   to parent's facade
    │                                  │
    │                                  └── sends MSG_NEW_SURFACE (embedded tree)
    │                                      to parent's facade
    │
    ▼
Parent's Veneer
    │
    ├── builds parent tree (SubSurface is a GtkBox placeholder)
    ├── receives embedded tree
    ├── builds embedded widgets inside SubSurface's GtkBox
    └── routes signals by surface_id back to correct app
```

### Tree Handling

Two separate trees, each with its own 256-widget budget:
- Parent tree: normal widget tree with SubSurface node
- Embedded tree: the embedded app's full widget tree

masqued sends both trees to the parent's facade. The facade maintains
them as separate `VeneerTree` instances. SubSurface's `w_surface()`
function renders the embedded tree inside its GtkBox.

### Signal Routing

Signals are naturally scoped by `surface_id` in the message header:
- Parent app's signals: `surface_id = parent_surface_id`
- Embedded app's signals: `surface_id = embedded_surface_id`

No prefix needed. The facade routes signals to the correct app's
connection based on surface_id.

### Veneer Implementation

New `w_surface()` function in `facades/veneer/widget.c`:

1. Read `app()` property (string or Var binding)
2. Create a `GtkBox` (vertical, expandable)
3. If fallback child exists, build it inside the GtkBox
4. Register with facade as a SubSurface container
5. When embedded tree arrives, destroy fallback, build embedded widgets
6. Route embedded signals back to masqued with correct surface_id

New `on_embed()` callback in `facades/veneer/main.c`:
- Receives embedded tree from masqued
- Finds the SubSurface widget by app name
- Builds embedded tree inside SubSurface's GtkBox
- Wires signal routing

### Wire Protocol

No new opcodes needed for Model A. masqued handles the embedding
internally:

1. Parent logic sends `masque_bind_embed("fonzie")` → MSG_EMBED (new)
2. masqued checks allowlist, spawns fonzie if needed
3. masqued sends embedded tree as MSG_NEW_SURFACE with embedded surface_id
4. Parent's facade receives both trees, renders both

For Model B (future), new opcodes would be needed for cross-facade
embedding (MSG_EMBED_SURFACE, MSG_EMBED_TREE, etc.).

## Files to Modify

### Spec (new files)
- `masque/spec/Widgets.d/W0036-SubSurface.spec` — widget definition
- `masque/spec/properties.d/P0066-app.spec` — app name property (if not exists)
- `masque/spec/properties.d/P0067-visible.spec` — visibility property (if not exists)
- `masque/spec/properties.d/P0068-fallback.spec` — fallback child marker (if needed)

### Regenerated
- `masque/spec/widgets.master`
- `masque/spec/properties.master`
- `masque/spec/widgets.gperf`
- `masque/spec/properties.gperf`
- `masque/src/masqued/parse/opcodes.h`
- `masque/src/masqued/parse/lookups.c`
- `masque/src/masqued/parse/allowed_props.h`

### Facade
- `facades/veneer/widget.c` — add `w_surface()`, dispatch table entry
- `facades/veneer/main.c` — add `on_embed()` callback
- `facades/veneer/veneer.h` — add SubSurface-related structs if needed

### masqued
- `masque/src/masqued/session/surface.c` — handle embed requests
- `masque/src/masqued/masqued.h` — add embed-related types

### Bind library
- `masque/src/bind/bind.h` — add `masque_bind_embed()`, `masque_bind_unembed()`
- `masque/src/bind/bind.c` — implement embed/unembed

### Wire protocol
- `masque/src/com/wire.h` — add MSG_EMBED (if needed)

### Documentation
- `masque/doc/all_widgets.md` — add SubSurface
- `masque/doc/blueprint.md` — add SubSurface syntax

## Migration Path

1. **v1:** Model A in veneer. Opaque data flow. Logic-driven embedding.
2. **v2:** Model B (separate facade). Cross-facade embedding.
3. **v3:** Hybrid data flow (namespaced var exposure via inter-app comms).

## Use Cases

- **Groucho + Fonzie**: Embed font picker inside groucho's Language tab
- **Dashboard**: Multiple app surfaces in a single window
- **Wizard**: Step-by-step flow where each step is a separate app
- **Plugin system**: Host app embeds plugin UIs
- **Preview**: Show app UI before launching it standalone

## Open Questions

1. How does masqued track which apps are embedded? Need embed registry
   in the session/surface state.

2. What happens when embedded app crashes? Model A: SubSurface shows
   fallback. Model B: facade detects crash, shows fallback.

3. How does hot reload work for embedded apps? When embedded app's
   blueprint changes, masqued re-sends the embedded tree to parent's
   facade.

4. Should SubSurface support multiple embedded apps? The widget embeds
   one app, but a parent can have multiple SubSurface widgets.

5. What's the fallback for "app not allowed by masqued"? Show error
   message or just empty?

## Verification

1. Create a test blueprint with SubSurface embedding a simple app
2. Verify fallback shows while embedded app loads
3. Verify signals route correctly between parent and embedded app
4. Verify dynamic app switching via Var binding
5. Verify crash recovery (embedded app dies, fallback shows)
6. Verify hot reload (embedded app blueprint changes, SubSurface updates)
