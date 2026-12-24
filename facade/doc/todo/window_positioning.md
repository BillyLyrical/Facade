# Window Positioning — Persistence & Policy

> Status: **Planning discussion — for the Facade Central Committee**
> Date: 2026-08-18
>
> Persist surface positions so reopened apps land where you left them.
> Faces own layout; apps never do. This note gathers the design space,
> storage/wire options, and policy knobs (global / per-app / per-window)
> so the Committee can pick a direction before any code or spec edits.

## Goal

- Remember **x, y, w, h** per durable window role across close/reopen.
- Apply a **small sane minimum size** and **sensible onscreen defaults**
  when there is no saved rect, or when the saved rect no longer fits.
- **Opt-in**, default off — ephemeral demos stay clean; face swaps are not
  forced into a stale rect; multi-window apps participate only once
  blueprints declare a stable surface role.
- Cost target: one store path + one wire message + face cooperation.

## Non-goals (v1 unless the Committee says otherwise)

- No app-side layout (apps still never own geometry — faces do).
- No full SqueezeBox / du-%-em work (see `window_sizing.md`).
- No `facade/spec/**` edits until explicitly approved.
- No replacing groucho Setup / fonzie; this is broker + face + admin policy.
- No QUIC / peer / in-car story; local seat only.

## Current reality (as of this note)

| Fact | Where |
|------|--------|
| Blueprint `width`/`height` → `gtk_window_set_default_size` | veneer/flintlock `w_window` (defaults **400×300**) |
| No move/resize persistence, no face→broker rect | no `PROP_X`/`geometry` in broker |
| Identity pattern for prefs | `style_prefs (face_id, app_identity)` |
| Durable app identity | `app_identity` (`name=hash8` from `/proc/pid/exe`) |
| Surface role-ish name from REGISTER | `surf->bp_name` (name) vs `surf->bp_text` (inline tree) |
| Face→broker lifecycle cmds | FACE_HELLO / FACE_READY / FACE_CLOSE (reason only) |
| Prefs / config tables | `user_prefs`, `broker_config` (SQLite under `~/.facade/db/`) |
| Screen size knowledge | **Face only** (GDK); broker has no display |
| Multi-window model (settled 2026-12-19) | **one window = one surface, one surface = one window** (user). `App[Window … Window …]` = N surfaces in one session. [X] closes that surface only; the app decides whether to close siblings. `window_sizing.md`'s old "surface = window set" pitch is superseded — do not implement it. |

**Answer already leaning:** write to the **DB**, not `~/.facade/app/` files.
Apps dir = shipped blueprints + pins; geometry is broker-owned runtime state,
same class as `style_prefs`. Files race concurrent surfaces and buy no query.

---

## Proposed storage (baseline)

New table beside `style_prefs` in `store/face.c` (module ownership TBD —
maybe its own `geometry.c` when implemented):

```sql
CREATE TABLE IF NOT EXISTS window_geometry (
  app_identity TEXT NOT NULL,
  surface_key  TEXT NOT NULL,   -- durable role, NOT ephemeral surface_id
  x INTEGER NOT NULL,
  y INTEGER NOT NULL,
  w INTEGER NOT NULL,
  h INTEGER NOT NULL,
  updated_at TEXT DEFAULT (datetime('now')),
  PRIMARY KEY (app_identity, surface_key)
);
```

- **Key:** `(app_identity, surface_key)` — same identity pattern as
  `style_prefs`; `surface_key` is a durable **role**, not `surface_id`.
- **Apply path:** on surface create / FACE_READY, broker looks up the row,
  **clamps to current screen**, pushes rect to the face.
- **Store path:** face reports rect (timing TBD below); broker UPSERT.
- **Opt-in:** see Policy section — default **off**.

---

## Design axes (the Committee choices)

Three axes compose; pick one option per axis (or a named package).

### Axis 1 — When does the broker learn the rect? (timing)

#### A. Close-only

- Report on FACE_CLOSE (and optionally once at FACE_READY for late-join
  observers — but *store* only on close).
- **Pros:** zero extra messages while running; simplest face duty.
- **Cons:** facaded/machine crash **loses** the last placement; table is a
  *last session* snapshot, not live truth; future “where are my windows?”
  admin view would be stale.

#### B. Live debounce + close (recommended if durability matters)

- Face debounces configure/move (e.g. 300–500ms after user lets go) →
  face→broker GEOM → UPSERT; final report on close as belt-and-suspenders.
- **Pros:** kill -9 / reboot still lands roughly where you left it; table
  can be current truth; faces that skip live report still work via close.
- **Cons:** one new face→broker message; debounce logic per face
  (veneer, flintlock, dandy, …); graceful degradation if older faces only
  report on close.

#### Wire sketch (either timing)

| Direction | Msg | Payload (illustrative) |
|-----------|-----|-------------------------|
| face → broker | `FACE_GEOM` (new) or extend FACE_CLOSE | `x,y,w,h` (+ optional `surface_key` if not implied) |
| broker → face | push after FACE_READY (new face-bound frame or field) | saved rect after clamp |

**Spec fence:** new opcodes/props may need `facade/spec/**` + `abi.md`
checklist — **Committee approval required** before any spec file is touched.

---

### Axis 2 — What is `surface_key` when REGISTER sent text not a name?

REGISTER carries either a blueprint **name** (`bp_name`) or **inline text**
(`bp_text`). Only the name is stable and re-resolvable.

#### A. Require `bp_name` (skip otherwise)

- Geometry only for apps that `facade_bind_register("name")`.
- **Pros:** key ⇔ something in `blueprints` / disk; no orphan rows; matches
  existing `(app_identity, bp_name)` pin pattern; two text surfaces cannot
  silently share one row.
- **Cons:** tutorials / hello-world that still send text see the feature
  as “not working”; need a log or doc: *register with a name to remember
  placement.*

#### B. Fallback key `"primary"` for inline text

- **Pros:** every app participates immediately; demos feel complete.
- **Cons:** convention not identity; two inline surfaces in one app
  collide (one row, last writer wins); when app migrates text → named
  `.face`, key flips `primary` → `admin` and the old rect is **orphaned**
  (one “forgot my window” moment); no version story for text.

#### C. Explicit per-app opt-in even without name

- Row only if user/admin enabled remember for that `app_identity`
  (Policy), even when key would be synthetic.
- Middle ground: synthetic key is **policy-gated**, not silent default.

---

### Axis 3 — Multi-window roles (surface = window)

**Settled (2026-12-19): one window = one surface, one surface = one window.**
Multi-window is multi-surface in one session (`actual_command_flow.md`
Topology A). [X] closes that surface only; `remaining` counts sibling
surfaces (other windows); the **app** decides whether to close the rest
and exit. No "prime surface" flag. No surface-as-window-set.

So a moving Export dialog is its **own** surface and its own geometry
row — it cannot steal the main window's rect. What is left of roles is
only the **durable key** (what to store under), not a container concept.

#### A. Defer roles (v1 non-goal)

- Ship single-window honesty: one rect per `(identity, bp_name)` (or
  policy-gated synthetic key).
- Document: *multi-window + remember_geometry unsupported until a stable
  per-window key exists.*
- **Pros:** no spec now; migration later is easy (few rows, rewrite key).
- **Cons:** risk someone hardcodes title/index as a fake role — forbid
  that in this note; i18n/reorder make derived keys wrong.

#### B. Design role property now (design only until Committee approves spec)

Open questions to settle **before** any `facade/spec/**` append (per
window = per surface):

1. Where does the role live — `Window` only, or `Dialog` too?
2. Syntax — `role("editor")` vs `id("editor")` vs existing `name` if any?
3. Default when omitted — `"main"` / first window / do not remember?
4. Key composition — `bp_name` vs `bp_name + ":" + role` always?
5. Duplicate roles in one blueprint — lint error?
6. Does role affect anything beyond geometry (focus, restore order,
   per-window style)? If yes, design once; if no, keep geometry-only.

**Recommendation shape:** defer *implementation* of roles; capture the six
questions here (done) so the discussion is not lost; optionally a short
todo when multi-window work starts.

#### Role key candidates (for when B proceeds)

| Candidate | Problem |
|-----------|---------|
| Window title | i18n; user-editable; unstable |
| Child index | Reorder / show-hide breaks it |
| Ephemeral `surface_id` | Dies with session — explicitly wrong |
| Declared `role` / `id` on Window | Durable, app-authored — **intended** |
| `bp_name` alone | OK only for single-window apps; multi-window is multi-surface and needs a per-window key |

---

## Apply-time policy: min size, defaults, clamp

Broker stores **raw ints**. **Face clamps** on apply — only the face knows
this screen’s work area (GDK). Do not teach facaded about displays.

### No saved rect

| Input | Behavior (proposed) |
|-------|---------------------|
| Blueprint `width`/`height` set | Use them (current veneer/flintlock behavior) |
| Neither set | Default **400×300** (current code default) |
| Position | OS default (GTK roughly centers); optional light **cascade** so two apps don’t stack exactly — *Committee: cascade or leave to toolkit?* |

### Saved rect

1. Clamp `w,h` up to **minimum** (proposal: **320×240** — below that
   chrome eats content; never refuse to show, always clamp up).
2. Clamp `x,y` so the **title bar stays on the work area**.
   - Full window onscreen? Nice, not required — half-off is a real
     placement the user chose.
   - Multi-monitor: clamp against the monitor that would own the largest
     intersection (or the monitor where the rect *was*); face-only logic.
3. If clamp changes geometry meaningfully, log once at debug/info.

### Screen size (“how big is the view screen anyway?”)

- Face already has it (e.g. GDK monitor geometry / work area).
- Optional: face logs work area once at FACE_READY for ops debugging.
- Not stored in `window_geometry` per row (that would duplicate and go
  stale on monitor change); clamp is always **at apply time**, current screen.

### Min size ownership

- Floor above is a **face apply-time** guard (and optional face
  `set_size_request`).
- Blueprint `min_width` / `min_height` (SqueezeBox) remain the
  *content* constraint — different layer; do not conflate with window
  chrome floor.

---

## Policy: who is allowed to remember? (groucho)

**Default: OFF.** Ephemeral demos, tests, and squiz one-shots stay clean.
Enable is a deliberate user/admin act.

Precedent: swell / language trust hierarchy **admin > app**; style is
per `(face, app)` in `style_prefs`. Geometry is placement, not theme —
scoped by **app**, not face, unless the Committee wants face-scoped rows
(not recommended: same physical screen, different face = same rect is
usually right after a swap).

### Knobs (proposal)

| Scope | Mechanism | Meaning |
|-------|-----------|---------|
| **Global** | `user_prefs` or `broker_config` key `remember_geometry` = `0\|1` | Master switch; default `0` |
| **Per app** | pref under `app_identity` (same pattern as `bp_pref_get` app-first) `remember_geometry=0\|1` | Override global for one app (enable demos selectively, or silence a kiosk app while global is on) |
| **Per window** | Only meaningful once Axis 3 roles exist: `remember_geometry` keyed with `surface_key` / role, or blueprint `remember(false)` on that Window | e.g. remember main editor, never remember floating palette |

### Resolution order (proposed)

```
per-window / role override
  → per-app override
    → global pref
      → default OFF
```

Same shape as blueprint language resolution (specific beats general).
Admin (groucho) writes the prefs; faces do **not** decide policy — they
only apply a rect the broker chose to push, and report what the toolkit
gave them when policy allows store.

### Groucho UI sketch (not built yet)

- **Global:** checkbox “Remember window positions” (Setup or Prefs tab).
- **Per app:** app list + tri-state (inherit / on / off) — same mental
  model as style bind list.
- **Per window:** blocked until roles exist; column can appear later
  keyed by `surface_key`.

### What policy gates

| Path | When OFF (default) | When ON |
|------|--------------------|---------|
| face → broker report | Face may skip send; broker **discards** if it receives anyway (defense in depth) | UPSERT row |
| broker → face push | No push; blueprint / toolkit defaults | Push clamped saved rect |
| close-time final report | Discarded | UPSERT |

Broker must enforce (don’t trust faces to omit messages) so a confused
face cannot write rows while policy is off.

---

## Packages (combinations for a quick vote)

| Package | Axis 1 timing | Axis 2 key | Axis 3 roles | Policy | Fit |
|---------|---------------|------------|--------------|--------|-----|
| **Minimal** | Close-only | Require `bp_name` | Defer + non-goal | Global + per-app | Smallest honest v1; apps must name blueprints |
| **Friendly** | Close-only | `"primary"` fallback | Defer + non-goal | Global + per-app | Demo-complete; orphan risk on text→name migration |
| **Durable** | Live debounce + close | Require `bp_name` | Defer + design note | Global + per-app | Crash-safe; more face work; cleanest keys |
| **Committee full** | Live + close | Policy-gated synthetic or `bp_name` | Roles designed now, spec later | Global + per-app + per-window stub | Matches this note’s full scope; longest path |

**Lean from discussion so far (not a decision):** Durable or Minimal for
v1 keys/timing; Friendly only if willing to log when `primary` → real name
orphans a row; roles deferred with the six questions above; groucho global
+ per-app first, per-window after roles.

---

## Open questions for the Facade Central Committee

1. **Package:** Minimal / Friendly / Durable / Committee full — or mix?
2. **Timing:** close-only vs live debounce (crash story matters?).
3. **Inline text:** skip vs `"primary"` vs policy-gated synthetic key.
4. **Roles:** defer with non-goal, or schedule spec design now?
5. **Default position without saved rect:** toolkit default vs cascade.
6. **Min window floor:** accept **320×240**, or another number?
7. **Policy storage:** `user_prefs` vs `broker_config` for global;
   confirm app-scoped pref key pattern for per-app.
8. **Face-scoped geometry rows:** never, or Committee wants them?
9. **New wire opcodes:** who signs the `facade/spec/**` + `abi.md` fence
   for FACE_GEOM / push-rect?
10. **Groucho surface:** which tab for global checkbox; app list later?

## Implementation sketch (after decisions — not scheduled)

Ordered so nothing lands before the vote:

1. Committee picks package + answers above.
2. Store: `window_geometry` schema + CRUD (+ tests beside `facaded_store`).
3. Policy read path: resolve global / per-app (per-window later).
4. Wire: FACE_GEOM + push-after-FACE_READY (spec approval if new opcodes).
5. Face: clamp + apply push; report on close (+ debounce if Durable);
   honor min 320×240; log work area once.
6. Groucho: global checkbox; per-app inherit/on/off.
7. Docs: `facaded.md` opcodes, `writing_facades.md` face duties,
   `store/plan.md` table row.
8. Lifecycle: keep **20/20** green; no `facade/spec/` without explicit OK.

## 2026-12-24 desk check (not decided — after the demo)

User: forgetting position is an **annoyance, not a disaster**. Do not
over-engineer. **Leave implementation until after the demo (2026-12-25).**

Lean from the chat (still Committee’s to pin):

- Key stays `(app_identity, surface_key)`. App name+hash
  (`tools/identity.c`, `identity_hash.h`) is already the durable app id —
  do **not** put blueprint content-hash in the geometry key (edits would
  orphan the rect). Content checksum stays on the file pin.
- `surface_key` = `bp_name` or `"primary"` for inline text is enough for
  v1. Multi-window roles can wait — last-close-wins on `"primary"` is an
  annoyance, not a disaster.
- Store in the user DB (`window_geometry` beside `style_prefs`).
- No `facade/spec/**` if we avoid new opcodes/properties: optional trailing
  rect on `CMD_CLOSE` (report) and `NEW_SURFACE` (apply). Face clamps.
- Close-only timing is fine for v1. Live debounce optional later.
- Default policy (on/off) still open; user’s “we want remember” leans ON
  with a global kill-switch, not opt-in-only.

## Related

- `window_sizing.md` — SqueezeBox, multi-window model, min_width
- `new_widgets.md` — widget/property requests (role may land here)
- `a11y.md` — notes wire focus/geometry also sits behind spec fence
- `style_prefs` / `store/face.c` — identity + admin write patterns
- `tools/setup.sh`, `apps/facade-wiz` — first-run; geometry not in wizard
