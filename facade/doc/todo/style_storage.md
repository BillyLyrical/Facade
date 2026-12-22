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

## Current state inventory (verified 2026-07-19)

| Piece | State |
|-------|-------|
| Dialect constants + FACE_HELLO negotiation | working |
| facade-kv parser in libfacade-face | working (font, font_size, ≤32 named colors — a palette+font floor) |
| CSS parser | does not exist (veneer hands .css bytes to GTK screen-global) |
| `bp_resolve_stylesheet()` | DB style_prefs → global config text |
| `$FACADE_HOME/styles/` dirs | created by setup.sh, unread by code |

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

Status: files moved; no resolver consumes the convention yet.

## Next step when picked up

Post-demo: committee canvasses face vendors on the semantic-style registry and
naming scheme; texturize.md carries the material layer's design.