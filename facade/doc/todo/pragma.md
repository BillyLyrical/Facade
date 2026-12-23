# Pragma — Program Manager for Facade

> Status: PROPOSAL — design sketch, not a work plan. Spec changes need
> approval. Do not implement from this doc.
> Date: 2026-12-23
> Related: `drag_drop.md` (drop conventions Pragma would consume),
> `new_widgets.md` (grid/box widgets, TreeTable), `window_positioning.md`,
> `../vision.md`, `../doc/writing_facades.md` (multi-surface)

## What it is

A revival of **PROGMAN.EXE** — Windows 3.11's Program Manager: an MDI
shell housing program groups, each group a spatial grid of launch-pad
icons. Double-click launches; drag moves an icon between groups.

The formal UI architecture was an **MDI parent housing a spatial
application launcher** — a dashboard of launch pads, a nested canvas
launcher. In Facade terms it maps onto exactly what a blueprint is
good at: **a simple container/grid-of-buttons tree**.

```
Pragma (one session)
  ├── Group "Network"   → Box of Buttons (launch pads)
  ├── Group "Tools"     → Box of Buttons
  └── Group "Games"     → Box of Buttons
```

## Why it's a good Facade citizen

- **Pure blueprint** — groups are Boxes, pads are Buttons. No new
  widgets required for v1.
- **Signals already fit** — `launch(item_id)`, `move(item_id, group)`
  are ordinary signals; no wire extension.
- **Exercises multi-surface** — the MDI-flavoured shape registers one
  surface per group window (same session, many surfaces — the model
  dandy now renders).
- **A natural DnD consumer** — "drag icon between groups" is the
  motivating case for `drag_drop.md` phase 1 (same-surface) and,
  in the multi-window shape, phase 2 (cross-surface).

## Two shapes

### Shape A — one surface, grid-of-buttons tree (v1)

A single window: each program group is a `Box` of `Button`s inside a
larger grid layout. Everything is one blueprint.

- `launch(item_id)` — signal to Pragma's logic, which spawns the
  process (the broker has no launch API; spawning is the app's own
  business, `subprocess`/`exec` in its logic)
- `move(item_id, group)` — signal for reordering; **menu path first**
  (select pad → Move to…), exactly like classic PROGMAN's menu move

**No DnD required for v1.** Drag-to-move lands later as phase-1
same-surface DnD once `drag_drop.md` conventions exist.

### Shape B — one surface per group (authentic MDI feel)

Each group window is its own surface of the Pragma session; File →
New Group registers a new surface. Closer to the PROGMAN experience
and a live demonstration of multi-surface.

**Tradeoffs:**

- Facade windows are real toplevels, not MDI children — no clipping
  to a parent window; placement is the WM's business
  (`window_positioning.md` territory).
- Dragging an icon *between* group windows is `drag_drop.md` **phase
  2** (cross-surface drag state) — unlanded protocol. Until then,
  `move` goes through the menu/signal path.

## Data model

Group contents are app state, not frozen blueprint — Pragma's logic
owns the tree and pushes it as vars (or re-emits the blueprint on
change):

```
groups[] = { name, items[] = { id, label, icon, command } }
```

Blueprint renders from that; `launch`/`move` signals mutate it; the
next var push reflects the change. Classic MVC, no new machinery.

## Launching

Pragma's logic resolves `item_id → command` and spawns it. Nothing
broker-side: no `CMD_LAUNCH`, no app-launch API exists today, and
none is needed — an app that launches apps is just an app.

## Non-goals

- MDI child-window semantics (clipping, z-order inside a parent) —
  Facade surfaces are toplevels; don't fake MDI in the broker.
- A broker-level "launch app" API — Pragma's logic spawns.
- DnD in v1 — menu Move first; drag is progressive enhancement per
  `drag_drop.md` phases.

## Phases

1. **v1, Shape A** — single window, group Boxes of Buttons,
   `launch`/`move` signals, menu-driven Move. Pure blueprint, zero
   protocol.
2. **DnD enhancement** — same-surface drag between group Boxes once
   `drag_drop.md` phase 1 (`draggable`/`droppable`/`ondrop`) is spec'd.
3. **Shape B** — one surface per group, File → New Group, window
   placement polish; cross-surface drag waits for `drag_drop.md`
   phase 2.

## Open questions

- Persistence: does Pragma save its layout (INI — vision says config
  is INI) between runs?
- Icons: emoji via Label/Button text v1, or a real icon widget later?
- Does Pragma become the demo app that *drives* `drag_drop.md` phase 1
  spec work (consumer-first), or does TreeTable's deferred DnD land
  first and Pragma inherit it?
