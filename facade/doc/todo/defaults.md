# Var `default` — Honest Initial Values

> Status: DONE (slices 0 + 1) — commit `81d8b80`. Also includes quiet
> seed + `get_var`/origin (slice 2 minus a new opcode). Slice 3 parked.
> Spec changes (`facade/spec/`) need approval; none were needed.
> Date: 2026-12-24
> Related: `../doc/var.md`, `../spec/Widgets.d/W0004-Var.spec`,
> `../spec/properties.d/P0010-default.spec`,
> `../doc/serendipities/bindings.md`, `../src/face/face_tree.c`

## The bug

`default` is specified, parsed, and written on the wire — then dropped
on the floor by the face library.

| Layer | Status |
|---|---|
| Spec (`W0004`, `P0010`) | `default` is a real Var property |
| Parse (`value_parse.c`) | fills `has_default` / `default_val` |
| Wire (`emitter.c`) | writes the default after the var name (or `TAG_END`) |
| `face_binding` struct | has `has_default`, `default_val`, `default_str[64]` |
| Public API (`face.h`) | exports `face_binding_has_default()` / `face_binding_default()` |
| Docs (`serendipities/bindings.md`) | "check `face_binding_has_default()` before rendering" |
| **`face_tree.c`** | **skips the bytes, never stores them** |

Consequence: both accessors are dead API (`has_default` always 0). Faces
cannot see defaults. Apps must push initial values or the UI is blank.

Two latent rot spots in the same feature:

1. **`face_binding_default()` type check is wrong** (`face.c`): tests
   `val_type == (uint8_t)TAG_BIND_STRING` (= 255), but `face_tree.c`
   stores the absolute tag (`-1 → 1`). String defaults would return the
   wrong pointer even after a parse fix.
2. **Emitter always tags bindings `TAG_BIND_STRING`** (`emitter.c`)
   regardless of the default's real type. The type only appears in the
   inner default tag. `val_type` from the wire never distinguishes
   int/float/bool bindings.

## The design question

Two facts the semantics must honour together:

1. **What the user sees is the value.** Face shows `8080`, user never
   edits, hits Apply — the app must see `8080`, not `undefined`. A
   display-only placeholder is a lie.
2. **Defaults belong to the blueprint.** A user may run two blueprints
   (different use cases) with different defaults for the same var name.
   Seeding one shared Logic value from `default` makes those fight.

Resolution from the discussion: **different blueprints mean different
sessions.** Independent Logic state. The fight disappears.

## Contract (one line)

> `default("X")` = **this session's binding starts the var at X**, on the
> face and in Logic. Later live values replace it. Other sessions do
> not see it.

Value source priority (per var, per session):

```
effective = live value in this session
          = default from the declaring binding
          = nothing
```

| Case | Behaviour |
|---|---|
| Session A, blueprint `default("simple")` | A starts at `simple` |
| Session B, blueprint `default("advanced")` | B starts at `advanced` |
| Same session, 2 surfaces, same var | one value, both paint it |
| User edits | live update, fans out |
| App pushes after init | live wins |
| Logic already pushed before ready | that wins; default is not applied |
| Rebuild / new surface | repaint `live ?? default` — never resurrect a stale default over live |

## Who applies it, when

**The face library, at surface init** (`mark_built`), not each face.

`mark_built` already flushes the var stash. Extend that point:

```
mark_built(surface):
  for each binding on this surface:
    v = live ?? default
    if v: on_var(v)                    # paint — existing face path
    if v came from default:
        seed to Logic                  # see slice 1
```

Faces learn nothing new. `on_var` stays the single paint path. Trinket,
veneer, dandy, and future faces get it for free.

**Not doing:** faces reading the accessor at build to pre-paint (avoids
a one-frame flash only; optional later). Auto-clearing back to default
if Logic "unsets" a var (no such signal today).

## Does the app get an event?

**No — a default is not a change.**

| Channel | Meaning |
|---|---|
| `on_var` | **live** updates only (app push, user edit, face push) |
| default seed | inserted into the **value space**, origin = `default` |
| `facade_bind_get_var` | returns `live ?? default` + origin |

Firing `on_var` for a seed is a hazard: countdown's Title binds
`count` with `default("100")`, and `count` is app-owned. A phantom
`on_var(count, 100)` at init can reset a running timer.

So:
- **origin** = `unset | default | live` (live always overwrites)
- **`on_var`** = live only (no signature break)
- **`get_var`** = effective value + origin (pristine vs dirty if the app cares)

Wire form of the seed is a slice-2 choice: flag on the existing var
message, or a separate `CMD_VAR_DEFAULT`. Separate opcode is clearer
(`on_var` means live, `VAR_DEFAULT` means initialise) but is protocol
and needs a spec note.

## Sizing

### Slice 0 — the actual bug — DONE

| Work | Where | Size |
|---|---|---|
| Store default instead of skipping it | `face_tree.c` parse | ~20 lines |
| Fix string-type check in accessor | `face.c` | ~3 lines |
| Fields/API already exist | `face_internal.h`, `face.h` | 0 |

**~25 lines, 2 files.** Makes `face_binding_has_default()` /
`face_binding_default()` real. No protocol, no app change.

### Slice 1 — face shows the default, Logic gets a value — DONE

| Work | Where | Size |
|---|---|---|
| At `mark_built`, for each binding: `live ?? default` | `face.c` | ~30 lines |
| Paint via existing `on_var` → face | already works | 0 |
| If from default, `facade_face_send_var` to Logic | `face.c` | ~15 lines |
| Minimal session "has live value" set (skip seed if Logic spoke) | face lib | ~40 lines |
| trinket/veneer: nothing new | | 0 |

**~85 lines, 1–2 files.** Solves Start-sees-value and two-session
independence. No new opcode, no spec change. App gets `on_var` like any
update. Rebuild-without-cache stays status quo (apps re-push on
`surface_ready`, as countdown does).

**Cheap mitigation** for the countdown phantom without slice 2:
**only seed to Logic for bindings on editable widgets** (Entry / Spin /
Check / Radio / Combo / Slider). Display-only (Title / Label / StatusBar)
defaults paint but do not write to Logic.

### Slice 2 — origin, quiet seed, pull API — DONE (via flag, no new opcode)

| Work | Where | Size |
|---|---|---|
| `CMD_VAR_DEFAULT` (or flag on existing var msg) | opcode + wire + broker route | ~80 lines |
| bind cache `origin` bit | `bind.c` / `bind_recv.c` | ~30 lines |
| Suppress `on_var` for seeds | `bind_recv.c` | ~15 lines |
| `facade_bind_get_var()` + origin | `bind.h` / `bind.c` | ~60 lines |
| Spec opcode note | `facade/spec/` (**needs approval**) | doc |

**~185 lines, 5–6 files, protocol.** Solves phantom-`on_var` on
app-owned vars, `get_var` without a handler, dirty/pristine.

### Slice 3 — last-value cache (rebuild correctness) — PARTIAL / parked

| Work | Where | Size |
|---|---|---|
| Session-scoped last live value per var | face lib | ~60 lines |
| Repaint on rebuild / new surface | `mark_built` | ~15 lines |

**~75 lines.** Apps can stop re-pushing on every `surface_ready`.
Optional while apps keep doing that.

### Totals

| Path | Lines | Protocol | Solves Start? | Solves 2 blueprints? | Status |
|---|---|---|---|---|---|
| Slice 0 only | ~25 | no | no (display only) | n/a | shipped |
| **0 + 1** | **~110** | **no** | **yes, via `on_var`** | **yes** | **shipped (`81d8b80`)** |
| 0 + 1 + 2 | ~295 | flag only | yes, via `get_var` | yes | shipped (same commit) |
| all | ~370 | yes | yes | yes + rebuild | slice 3 parked |

## Recommendation

**Shipped as slice 0 + 1 + quiet seed + get_var** (commit `81d8b80`).
The planned "cheap mitigation" (editable-only seed) was not needed:
`TAG_FLAG_DEFAULT` keeps the app quiet, so display-only defaults never
look like live writes.

Parked until something actually needs them:

- Slice 3 — only if apps stop re-pushing on `surface_ready`

## Explicitly not doing

- Seeding one shared Logic value from `default` (breaks per-blueprint
  starting points if those ever share a session)
- Display-only placeholder semantics (Start reads `undefined`)
- Defaults overwriting a live value
- Changing `facade_var_fn` to carry origin (signature break)
- Spec edits — `W0004` / `P0010` already say "Fallback value when Logic
  has no initial value"; the implementation just fills that in.

## Implementation status (2026-12-24)

Implemented in-tree (slices 0 + 1 + quiet seed + get_var). Slice 2's new
opcode was replaced by **`TAG_FLAG_DEFAULT` (0x80)** OR'd into the type
byte of the existing var payload — no broker changes, no new opcode.

| Piece | Where |
|---|---|
| Parse stores default | `face_tree.c` (staged `prop_def_*` → `face_binding`) |
| Emitter bind tag = default type | `emitter.c` |
| Accessor type check (`TAG_STRING`) | `face.c` |
| Session last-value (live only) | `face_bind_session_t.last_vals` |
| Paint + seed at parse end and `mark_built` | `face_apply_initial_values` |
| App cache seed, no `on_var` | `bind_recv.c` strips flag, `bind_var_cache_set_default` |
| Live overwrites default | `bind_var_cache_update` sets `origin=LIVE`; default never demotes |
| Replay/snapshot preserve origin | `bind.c` re-ORs the flag |
| Read | `facade_bind_get_var(..., int *origin)` |

`origin`: `FACADE_BIND_ORIGIN_UNSET / _DEFAULT / _LIVE` in `bind.h`.

Not done (still parked): apps that only keep a C variable and never call
`facade_bind_get_var` still miss seeds — they must register `on_var` or
read the cache. Slice 3 (stop re-pushing on `surface_ready`) not done.

