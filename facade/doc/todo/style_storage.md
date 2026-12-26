# Style Classification, Labelling & Storage

> Status: Direction set (2026-07-19 discussion); details are committee/post-demo work
> Date: 2026-07-19
> Related: `../vision.md`, `texturize.md`, `capability_checking.md`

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

## Settled direction (2026-07-19)

A universal styling system is (imo) impossible — that's a problem for the
Facade Committee to thrash out, post-demo. What we DO know:

1. **Face-specific CSS-like dialects are a reality to accommodate.** GUI
   frameworks accept text styles; refusing users' native styling would be
   unfriendly and pointlessly self-limiting (LLMs can now design styles from
   facade-acme + surface screencaps — proven). Version these **by face**;
   let users copy stylesheets between faces with **no Facade guarantees**
   (same unowned-space philosophy as private opcodes).

2. **Three-layer composition:**

   ```
   Semantic styles    "Cyber", "Dark", ...        ← registry names + mood boards
          ↓ implemented as
   kv role bundles    background=#…, accent=…     ← machine-readable core, agreed keys
          ↓ material values rendered by
   libfacade-texturize  recipes → bitmaps         ← portable materials, local render
   ```

   The semantic style is the *name*; facade-kv is the *carrier*; texturize is
   the *material vocabulary*. Graceful degradation at every layer: no
   texturize → flat colors for texture roles; CSS-only face → map role bundle
   into native dialect.

3. **Semantic styles** — agreed names with mood board + description; each face
   implements them however it chooses. Start with ~10 defaults (cool, cyber,
   dark...); the committee wrangles ~10 more per year alongside Expansion
   Packs. Face devs & their LLMs implement after each yearly spec drop (they'll
   prolly have been ready for weeks).

4. **Mood boards** = pages on a facade spec website, or maybe just PDF files.
   Medium undecided.

5. **Naming / collision policy — candidates, none chosen:**
   - Capitalized first letter = formal styles, lowercase = user styles; or
   - `my-` prefix for user styles wanting collision avoidance; or
   - general namespaceing (only makes sense if names proliferate).

6. **Design competition between face vendors is an expected outcome, not a
   risk:** "my Cyber looks better than your Cyber", "I prefer Face Foo's
   Cyber". Same semantic name, per-face implementations, differentiation on
   quality — exactly the ecosystem promise (compete on quality, not
   distribution).

7. **Texturize gives one source of truth** for how a texture definition
   processes — recipe semantics fixed by the library, so "corroded brass"
   means the same computation everywhere. Raw material files may still differ
   per person (stock 64×64 tiles vs high-grade 2000×2000 scans) — input
   variation, not semantic variation. Texturize caches created textures.

8. **Out of scope here:** complex widget drawing/skinning rules (ideas exist,
   parked for another discussion). Materials yes; whole-widget bitmap skins
   are a separate question that drifts toward Law B territory.

## Still open (committee/post-demo)

- Storage shape: official style **packs** as directories (`{name}/style.kv +
  moodboard + description`) published by the committee, referenced by name in
  the DB? User styles live wherever users put them. The unread `styles/` tree
  could become the canonical library.
- Do per-user style overrides follow the i18n override_level pattern, or is
  that over-engineering for styles?
- Does style selection interact with face capability checking
  (`capability_checking.md`) — e.g. a theme referencing widgets a face lacks?
- Which naming/collision scheme from (5) above.

## Current state inventory (verified 2026-07-19; updated 2026-12-28)

| Piece | State |
|-------|-------|
| Dialect constants + FACE_HELLO negotiation | working |
| facade-kv parser in libfacade-face | working (font, font_size, ≤32 named colors — a palette+font floor) |
| CSS parser | does not exist (veneer hands .css bytes to GTK screen-global) |
| `bp_resolve_stylesheet()` | DB style_prefs → global config text |
| `$FACADE_HOME/styles/<face>/` | **user library** — populated by groucho Discover Styles; read by Control sheet style combo |
| `styles` DB table | `(face_id, name, path)` — catalog of discovered skins (T7) |

## Face-local style directory — adopted, needs formalizing (2026-12-23)

Convention taken up: a face that ships **selectable** style files keeps
them in `{face}/styles/` (plural — it's a collection of skins, and it
matches the existing `~/.facade/styles/` user library). veneer's five
`gtk-*.css` skins moved from the flat face dir to
`faces/veneer/styles/`.

What the convention does NOT settle — formalize later:

- **Who resolves it.** Nothing scans that dir today; every style path
  is explicit (squiz `-s`, CMD_SET_STYLE → style_prefs DB, `[face]`
  config fallback). Should squiz/broker offer a resolution step
  (`--style gtk-aqua` → the face's `styles/gtk-aqua.css`), or is the
  dir purely a source-tree convention for callers to hardcode against?
- **Scope.** Selectable skins only — a face's *internal* assets (e.g.
  dandy's served `style.css`) stay at the face root.
- **Relation to the other two stores**: user library
  `~/.facade/styles/` (read by `squiz --show-stylesheets`) and the
  unread `$FACADE_HOME/styles/{facade-kv,gtk3}/` from setup.sh.
- **Install/packaging**: does `make install` / a face distribution
  copy `styles/` along with the binary?

Status: files moved; `update.sh` copies to `$FACADE_HOME/lib/<face>/styles/`;
groucho Discover Styles copies to `$FACADE_HOME/styles/<face>/` + registers
in `styles` table. Control sheet style combo reads the table.

## Next step when picked up

Post-demo: committee canvasses face vendors on the semantic-style registry and
naming scheme; texturize.md carries the material layer's design.

## Storage map — four places people call "styles" (2026-12-24)

Wire delivery, DB binding, user files, and face-local skins are different
roles. Mixing them is the confusion.

| Place | What it holds | User-editable? | Who reads it |
|-------|----------------|----------------|--------------|
| **Wire** (`NEW_SURFACE` / `CMD_CONFIG`) | Resolved stylesheet **text** | no (delivery) | face `on_config` |
| **`style_prefs` DB** | `(face_id, app_identity) → **path**` | no (binding) | `bp_resolve_stylesheet()` |
| **`styles` DB table** | `(face_id, name, path)` — discovered skin catalog | no (auto-registered) | groucho Control sheet style combo |
| **`$FACADE_HOME/config` `[face]`** | facade-kv **text** (global fallback) | yes | broker, as global style |
| **`faces/*/styles/`** | Face-pack **skin library** (source tree) | only via repo edit | `update.sh` (copies to lib) |
| **`$FACADE_HOME/lib/<face>/styles/`** | Installed **shipped skins** | no (managed) | Discover Styles (copies to user library) |
| **`$FACADE_HOME/styles/<face>/`** | **User library** (per-face skins) | yes | Discover Styles registers; Control sheet combo reads `styles` table |

Wire is not storage — it is the **delivery** of whatever
`bp_resolve_stylesheet()` just read. The only durable *binding* is the path
in `style_prefs`. Content lives in files on disk.

### What the DB actually stores

`store_style_set()` writes `stylesheet_path` only — never content. Empty
`app_identity` is a global-for-this-face row (NULL, not `''`). Lookup
(`store_style_get`) accepts face id or basename of a path so groucho's short
id matches a surface `face_type` that is a full path.

### How groucho learns about styles

**Discover Styles** button (Faces pane) scans `$FACADE_HOME/lib/<face>/styles/`
and the face binary's `styles/` dir, copies skins into
`$FACADE_HOME/styles/<face>/` (user library), and registers them in the
`styles` DB table `(face_id, name, path)`. The Control sheet's per-row
style combo queries this table for the row's current face. `—` = no
override; `Custom…` = free-typed path. App Config remains a free-typed
path Entry + Apply (`CMD_SET_STYLE`). `squiz --show-stylesheets` lists
files under `~/.facade/styles/*/`.

### Do faces know their own styles?

Only if they implement a name resolver. There is no shared "this face
offers skins X,Y,Z" contract.

| Face | `styles/` | Name resolution |
|------|-----------|-----------------|
| **dandy** | `*.css` themes | yes — `--theme NAME` → `styles/NAME.css`; update.sh copies to `$FACADE_HOME/lib/dandy/styles/` |
| **trinket** | `*.tcl` themes | yes — facade-kv `theme=NAME` → source `styles/NAME.tcl` beside the binary |
| **veneer** | `gtk-*.css` | **no name resolver** — explicit path only (`CMD_SET_STYLE` / squiz `-s`) |
| **pewter** | `pewter-default.css` | sample / local dialect, not a picker |
| **flintlock** | **none** | built-in light bluesteel + facade-kv role overrides on the wire |

### How files get copied

- `CMD_SET_STYLE` stores a **path**; the file is not copied into the DB or
  `$FACADE_HOME`.
- `tools/update.sh` installs `faces/*/styles/` → `$FACADE_HOME/lib/<face>/styles/`
  for **every** face (not just dandy).
- groucho **Discover Styles** copies from `$FACADE_HOME/lib/<face>/styles/`
  (and `dirname(face_binary)/styles/`) into `$FACADE_HOME/styles/<face>/`
  and registers in the `styles` table.
- `setup.sh` still `mkdir -p` the dialect dirs as a fallback.

### Topology

```
  face pack styles/       $FACADE_HOME/lib/<face>/styles/    $FACADE_HOME/styles/<face>/
  (source tree)           (shipped, update.sh)               (user library, Discover Styles)
         │                         │                                │
         │    update.sh copies     │    Discover Styles copies      │
         └──────────┬──────────────┴───────────────┬────────────────┘
                    ▼                              ▼
                    │                     styles DB table (face_id,name,path)
                    │                              │
                    │                              ▼
                    │                    Control sheet style combo
                    │                              │
                    ▼                              ▼
             style_prefs (path)  ──►  bp_resolve_stylesheet()
                                              │
                                              ▼  text on wire
                                         face on_config
```

Per-face dialects (CSS / facade-kv / tcl) stay — settled in
`writing_facades.md`. No committee needed for that.

## Committee vs pin now (2026-12-24)

Matches the division already stated above: semantics go to the committee;
file mechanics do not.

**Leave to the committee (semantic / ecosystem):**

- Named semantic styles ("Cyber", "Dark"), mood boards
- Naming / collision policy
- Cross-face style portability (explicitly **no Facade guarantees**)
- Texturize material layer
- Whether official **style packs** (name + mood + `style.kv`) replace ad hoc
  files

**Not committee — mechanics to pin (groucho / visage need these):**

1. ✅ **Two roles, two homes**
   - **Library (shipped skins):** face-owned `styles/`; `update.sh` copies to
     `$FACADE_HOME/lib/<face>/styles/` for every face.
   - **User (editable):** `$FACADE_HOME/styles/<face>/` is the one place users
     edit. Groucho Discover Styles populates here; Control sheet reads the
     `styles` table.
2. ✅ **`style_prefs` stays a path binding.** Do not stuff content into the DB.
3. ✅ **Discovery** — groucho Discover Styles scans + registers in `styles` DB
   table (`face_id, name, path`). Not a new STATE; admin apps are on-box and
   use sqlite3 CLI directly.
4. **Optional later:** `CMD_STATE_STYLES` if broker-owned read-back of
   *bindings* is wanted (groucho's "can't reload the path field" is the real
   pain). Not a library catalog.
5. ✅ **Install story:** `update.sh` copies `faces/*/styles/` for every face.

That gives groucho a combo of *discovered* skins + free path override,
without inventing a style registry.

**For visage's Style pane:** bind + light browse, not a second library —
list skins from the `styles` DB table (same source as groucho's Control
sheet combo), Apply → `CMD_SET_STYLE(face, app_identity, path)`. Content
editing is not required for that design.