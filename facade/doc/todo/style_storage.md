# Style Classification, Labelling & Storage

> Status: Design needed (current CSS is a demo hack)
> Date: 2026-07-19
> Related: `../Vision.md` (open frontiers), `capabilities.md`

## The problem

Current style support is a demo hack and needs a real design:

- **Dialects exist as constants** — STYLE_DIALECT_NONE/FACADE_KV/CSS in wire.h,
  faces declare up to 4 preferred dialects in FACE_HELLO, broker filters
  stylesheets by `dialect_in_list()`. The negotiation plumbing works.
- **But CSS is not real.** libfacade-face parses facade-kv only; there is no
  CSS parser anywhere in the face path. STYLE_DIALECT_CSS exists so squiz can
  emit it and the demo can point at a `.css` file — nothing consumes it.
- **Storage is ad hoc.** `bp_resolve_stylesheet()` checks DB style_prefs
  (app-specific, then global) → falls back to global facade-kv config text.
  `$FACADE_HOME/styles/{facade-kv,gtk3}/` directories are created by setup.sh
  but no code reads them.

## What needs designing

1. **Classification** — what kinds of style exist and how they relate:
   - dialect (facade-kv vs CSS vs future formats)
   - scope (global / per-face-type / per-app / per-user override?)
   - purpose (theme, accessibility preset, device adaptation?)
2. **Labelling** — how a stylesheet identifies itself: name, dialect, target
   widgets/engines, version? The face declares dialect preferences today;
   labels would let selection be smarter than "first DB hit wins".
3. **Storage** — where styles live and how they're resolved:
   - the unread `styles/` tree vs DB style_prefs vs config text — pick one
     coherent story (or a deliberate precedence chain)
   - whether real CSS support is wanted at all, or facade-kv extended

## Open questions

- Is CSS a target dialect worth implementing a parser for, or should facade-kv
  grow and the CSS label be dropped?
- Do per-user style overrides follow the i18n override_level pattern, or is
  that over-engineering for styles?
- Does style selection interact with face capability checking
  (`capability_checking.md`) — e.g. a theme referencing widgets a face lacks?

## Current state inventory (verified 2026-07-19)

| Piece | State |
|-------|-------|
| Dialect constants + FACE_HELLO negotiation | working |
| facade-kv parser in libfacade-face | working |
| CSS parser | does not exist |
| `bp_resolve_stylesheet()` | DB style_prefs → global config text |
| `$FACADE_HOME/styles/` dirs | created by setup.sh, unread by code |

## Next step when picked up

Decide the CSS question first (implement vs drop) — it determines whether
this is a parser project, a storage project, or both.