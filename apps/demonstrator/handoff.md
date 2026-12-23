# Demonstrator — handoff

Written after the copy-rewrite walk. Script of record is `script.md`;
code is `demonstrator.py`. When they disagree, the script wins — keep
them in sync.

Updated after the sizing/copy pass: window `height(480)`, all
narration paragraph breaks collapsed to single line breaks, A2
trimmed. TextArea sizing itself is deferred — see issue 1.

Updated after the i18n-restructure pass (see "Where things stand"):
i18n is Stage B / broker DB only, retargeted at Countdown and moved
before visage, Blueprint `Translate[]` carries the words packs do not.
Two new open issues from the human tour — 9 (slow flip) and 10 (walk
races ahead). Nothing in this file is committed yet as of this note.

Updated after the pacing/debug pass: issue 10 resolved (flip pacing
gate), Bug 5 debug tags stripped (issue 5 open item 1 closed), scenes
renamed **Pages** with one contiguous range across stages.

Updated after the issue-9 pass: i18n flip import is one SQLite
transaction (was ~10ms/fsync per row → ~5.5s per flip; now ~2ms for
all 750 rows, ~90ms full flip). Verified on a full `DEMO_WALK_ALL`
walk. Committed with the pacing/debug batch plus this fix.

## Where things stand

Done after the copy-rewrite walk (committed):

- BEATS_A (8 scenes) and BEATS_B (9 scenes) rewritten: paragraphed
  copy, ~2x depth, one sales-pitch arc. Narration `\n` renders —
  TextArea is a GtkTextView (`faces/veneer/widget.c:532`).
- Welcome merged: `main()` now says "Welcome to the Facade Demonstrator"
  (stage A) / "Welcome to Stage 2 : Facade on facaded" (stage B).
  `beat_welcome` is gone; window counter runs `Scene N/8` (A-labels
  in the script stay stable).
- `script.md` synced: merged A1, new window/terminal copy A2–C3, new
  B4 step-through, "Copy shape" convention in the intro.
- Tour relaunches clean (surface in ~0.05s).

Done in the sizing/copy pass (committed):

- Every narration `\n\n` → `\n` (BEATS_A, BEATS_B, welcome): single
  line breaks only, no blank lines. The blank-line form overran the
  box; this is the demo fix — the box itself cannot be grown from
  the face (issue 1, deferred).
- `demonstrator.face` `height(480)`.
- A2 trimmed ("the title, this text" → "title, text"): it was the
  longest beat at 7 rendered rows and clipped its last line against
  the ~6.5-line box. Re-check it on the next walk.
- `script.md` synced: 38 `*(blank line)*` rows removed, A2 table
  updated, Copy shape note rewritten (single line breaks).

Done in the two-channel sweep (issue 2):

- Every `beat_*` `term()` swept: prose that restated the window
  narration deleted across A (who/squiz/veneer/css/one-css/to-facaded),
  B (facaded/countdown/visage/network), C (network/real/close), and
  the i18n-files pack dump. Kept `$` commands, paths, wire/REGISTER
  lines, pack dumps. `beat_one_css` is now silent (window carries it).
- `script.md` Terminal rows synced to the thinned output; Two channels
  rule now states the authoring habit: terminal first, window second,
  never copy a line across channels.

Done in the StageC pass (issue 8):

- `facade/doc/StageC.md` written: self-contained Stage C runbook —
  one-box peer + brochure commands, two-machine recipe
  (`tools/deploy.sh`), why the commands are shaped that way, proof via
  `facade-ctl sessions` A vs B, honest non-claims (same list as
  demo_peer.md), relaunch line. Location decided: `facade/doc/` so it
  sits in the brochure `--docs` tree beside demo_peer.md/vision.md.
- Close beat (C3) shrunk: terminal prints only the brochure
  invocation with `--landing …/StageC.md`; runbook carries the rest
  (run.sh, test_net.sh, sessions, deploy). Window copy follows
  ("one command: the Stage C runbook"). `script.md` C3 synced;
  `plan.md` beat 16 row updated.
- `apps/brochure`: custom `flag.Usage` — `--help`/`-h` print a
  hand-rolled usage (double-dash flags, defaults, example), exit 0.
  Was Go's bare default.

The arc to preserve on any further copy pass:
*the UI is a file → poke it (squiz) → swap the renderer (Face) →
restyle (CSS) → prove it (skin flick) → one CSS rules the desktop →
real session (facaded: windows outlive the call) → real app
(countdown: state lives in the process) → languages are files
(i18n) → three Faces (visage) → structure crosses the wire (network) →
**X11 ships pixels. Facade ships structure.***

Done in the i18n-restructure pass (this session, uncommitted):

- **i18n is Stage B only, broker DB only.** squiz i18n path deleted
  (`run.sh` no longer passes `-i`; `HOME_I18N` / `install_packs()`
  gone). Packs come from the corpus `{REPO}/i18n/` — the local
  `apps/demonstrator/i18n/` copies are deleted.
- **A8 "The End" bug fixed:** `on_next` was overwriting the beat it
  had just shown with "The End" / "Quit when ready", including over A8
  while `exit_pending` was armed. Now the beat is kept; "The End" only
  fires when walking off C3. User then rewrote A8 copy by hand —
  **do not revert it** (`demonstrator.py` + `script.md` are in sync).
- **A7b:** "Just saying." removed (copy + script).
- **DEMO_WALK_ALL fix:** `self.walk` now honours `DEMO_WALK_ALL=1`
  as well as `DEMO_WALK=1` (README was already right; code was not).
- **Countdown intro beats B1b/B1c/B1d** inserted before Countdown is
  started: `meet Countdown` (narrate only), `two blueprints` (narrate
  only, points at Toggle), `your turn` (this is where countdown
  actually starts). Copy is the user's — "it's Face" is intentional.
- **i18n moved before visage and retargeted at Countdown** (B2/B2b,
  was B4/B5). The narrator never flips: `CMD_SET_LANGUAGE` re-emits
  through REPLACE and the Face rebuilds the window, which eats the
  narration. On Countdown the rebuild is visible and explainable and
  the count survives (state is in the process). Copy narrates the
  redraw instead of being damaged by it.
- **Two writers, one resolver.** `countdown.face` / `countdown2.face`
  gained `language("fr"|"ru"|"en-DisneyVillain")` `Translate[]` blocks
  for the words the standard packs do not carry (`@toggle_view`,
  `@stop`, the titles). `@start`/`@reset` still resolve from the packs
  → broker DB. DB lookup wins over the Blueprint map, so adding those
  keys to packs later just overrides the Blueprint fallback.
- **`facade/doc/i18n.md`** gained a "Current behavior: a language
  change rebuilds the window" section: why (translated strings are
  structure, not values), what it costs, three shapes a fix might take,
  and the demo implication. **This is the committee's call, not ours —
  do not start fixing it in the demo repo.**

Human tour outcome (this pass): different languages did show on
Countdown's buttons, including the Blueprint-`Translate[]` fallback
words. Two problems came with it — see issues 9 and 10.

Done in the pacing/debug pass (this session, uncommitted):

- **Bug 5 debug tags stripped:** all `vd()` calls and `var_debug.h`
  includes removed from the 9 files (veneer, visage, replace.c,
  face_swap.c, face_cmd.c, face_tree.c, bind_sm.c, bind.c — plus the
  temporary `bind_log_ctor` log-capture constructor in bind.c) and
  `facade/src/var_debug.h` deleted. All five touched components
  rebuild warning-clean (the `_POSIX_C_SOURCE` redefines are
  pre-existing). Human-tour switch-back verify later closed same day
  via `test/demonstrator/bug5_switchback.py` (10/10) — issue 5.
- **Issue 10 pacing gate** — see issue 10 for the full write-up.
- **Scenes → Pages, one contiguous range:** the window/terminal
  counter now reads `Page {n}/19`, not `Scene {n}/{stage}`. Stage A
  shows pages 1–8, stage B continues 9–19 (never restarts), so a
  report like "Page 13" is unique across the whole tour. Driven by
  `PAGE_OFFSET` / `PAGE_TOTAL` in `demonstrator.py`; `script.md` A1
  note synced. Internal `self.scene` / wire var `scene` names are
  unchanged (only the label text).

## Issues from the walk (priority order)

### 1. Narration overflows the TextArea — deferred to spec

Resolved for the demo only; the root cause is a spec gap. Verified
this pass:

- `height` (and `expandable`) are **not allowed** on TextArea —
  `squiz -b … --lint` → `VALIDATE ERROR 14:17: property 'height'
  not allowed on widget 'TextArea'`. The generated schema comes from
  `spec/widgets.master` + `spec/properties.master`; TextArea has no
  size props.
- Growing the Window does **not** grow the box: TextArea packs
  without expand (`faces/veneer/widget.c` `pack_child` — the
  expandable-by-default list is ScrolledViewport/Markdown only), so
  extra window height lands as dead space below the buttons.
  Measured 360 vs 420: box unchanged, dead space grew by the delta.

Demo fix (applied): collapse paragraph breaks (`\n\n` → `\n`) so the
copy fits the existing ~6.5-line box, `height(480)` for room, A2
trimmed one row (see Where things stand).

Spec work later (not now): allow `height`/`expandable` on TextArea,
or make content panes absorb leftover box space. Until then the box
cannot be grown from the face — if copy overflows again, trim the
copy.

### 2. Spiel duplicated between window and terminal — resolved

Was: `beat_who`'s `term()` restated the BEATS_A[0] narration verbatim
("This window is the demonstrator app." — `beat_who` vs the beat
table). Violated the two-channel rule (script.md): the window
demonstrates, the terminal logs the underneath.

Cause: terminal lines were authored by restating the window copy.
This predates the copy pass (beat_who already echoed the old short
narration), and the pass's term()-doubling step then mirrored the new
narration prose into term() as well — two channels written from the
same head instead of the terminal logging only the underneath.

Resolution (applied): swept every `beat_*` term() — kept `$`
commands, paths, wire lines, pack dumps; deleted every prose sentence
that restated the window copy. `script.md` Terminal rows synced.
Authoring habit (now in script.md): terminal first (what does the
underneath show?), window second (the pitch), never copy a line
across channels.

### 3. Countdown Toggle 2→1 hides all windows — closed (works on retest)

Was: toggle 1→2 fine; 2→1 made everything disappear. Broker at that
instant showed `BLUEPRINT: surface 1 …` + `FACE_READY` + `REPLACE:
OK_SURFACE surface 1 reason=FACE_RESTARTED` — a REPLACE, not a clean
fan-in. App logged "reloading countdown.face" then no surface ready.

Closed without a code change: retest on the live tour (button path,
veneer seat) completed 1→2→1 cleanly. `facade-ctl` take/signal stress
(`test/countdown/toggle_stress.py`, 10 rounds) also passed — take
swaps in an external seat and does not hit the window-button path.
If it recurs, start from that stress harness and the old broker
snippet above (N→1 fan-in in `facaded_handle_register` /
`facade_bind_reload`).

### 4. Flint doesn't handle the TextArea well (deferred)

Observe first — `DEMO_CAPTURE` / surface capture with `run.sh --face
flint` — then tweak flint's widget mapping. User said not now.

### 5. Switch-Face back to veneer loses the current screen's text

**Architectural bug — product-side, external to the demonstrator.
Must be fixed (user: "def needs fixing"); the guide must not paper
over it.**

Full analysis, repro and log: [`bug_analysis.md`](bug_analysis.md).
Short version: a freshly attached face gets the *default* values, not
the current bound-var values. Two fixes have landed and are
harness-verified — face-side stash until widgets exist (H1) and
app-side snapshot re-publish on `on_surface_ready` (H3 class), plus
visage `push_options()` on ready (H3).

**Still open:** the human-tour verify of the exact repro has not been
explicitly exercised. Walk runs visage, but switching away and back is
human-driven. **Closed since:** the temporary `vd()` / `var_debug.h`
debug tags are stripped (all 9 files, header deleted — the temporary
`bind_log_ctor` in bind.c went with them).

### 6. i18n buttons don't translate — closed (bug-fix pass), then retargeted

Language flips never rewrote `[Next]` / `[Quit]`. The packs do have
`next`/`quit` keys. Suspects were Translate-block parsing and
`i18n_translate_tree` resolve order.

Closed in the i18n language-flip pass (`10e40e9`): name-first lookup
(`bp_pref_get` / `i18n_lookup` try HELLO `app_name` before hashed
identity), broker re-emit on `CMD_SET_LANGUAGE`, `store_pref_get`
return convention (1=found) fixed in both callers. `test/i18n` 190/190
including `test_lookup_app_name_scope`.

Packs now come from the repo corpus `i18n/` — the local
`apps/demonstrator/i18n/` copies are gone (staging is Stage B only:
`{FACADE_HOME}/apps/countdown/i18n/` → `CMD_IMPORT_I18N`). There is
no squiz i18n path.

**Then retargeted (this session).** The flip is applied to
**Countdown**, not the narrator, and lands at B2 (before visage).
Verified in the broker DB after a run: `user_prefs` row
`('countdown','language', …)`, 750 `i18n` rows under
`app_identity='countdown'`. `stop` / `toggle_view` / `countdown_single`
are absent from the packs and fall through to the Blueprint
`Translate[]` blocks — that split is the "two writers, one resolver"
demo point, and it worked on screen.

### 7. Language flip recenters the window (it is reloading) — half closed

Every i18n flip used to do `bind.reload()` = close all surfaces +
re-register → window position resets to centre, plus a surface gap.

**Closed half:** the demonstrator no longer calls `bind.reload()`.
`CMD_SET_LANGUAGE` re-emits live surfaces; same-face HOT_RELOAD sends
`SURFACE_GONE` so the face re-parses; veneer saves/restores window
x/y/size across rebuild.

**Not closed:** the flip is *still a full window rebuild* —
`HIDE_SURFACE` → `SURFACE_GONE` → new tree → `rebuild_tree` destroys
and recreates the GTK widgets. Geometry restore papers over the jump
but the window still moves and var-driven text still blinks out until
the cache replays. Root cause: translated strings are **structure**
(`i18n_translate_tree` runs before emit; `@key` is gone by the time
the Face sees the tree), so there is no var name to update in place.

**Written up as a known annoyance in `facade/doc/i18n.md`** — "Current
behavior: a language change rebuilds the window" — with three shapes a
fix might take. **This is for the future devs/committee to resolve (or
not). Do not start fixing it from the demo repo.**

Demo consequence (acted on this session): never flip the narrator
window. Flip an app window (Countdown) and narrate the redraw.

### 8. Tour never tells the human how to reach Stage C

Proposal (user): write a detailed **StageC.md** runbook and have
Brochure bring it up. The Close beat prints the brochure invocation
with `--landing` on StageC.md — the human runs it, the guide never
starts brochure (design rule #1).

Why a plain markdown file (user): the path to Stage C, with its
extensive justification and explication, lives in a file anyone can
read — the user can refer to it with or without Facade running, and
an AI agent can refer to it too: read it, security-critique the
setup, and set it up. Keep StageC.md self-contained: the commands,
why they are shaped that way, and the honest non-claims.

Open questions:

- Location: recommend `facade/doc/StageC.md` so it sits in the
  brochure tree beside `demo_peer.md` / `vision.md` (the existing
  brochure command already uses `--docs facade/doc`). Under
  `apps/demonstrator/` the doc tree would expose script/plan internals.
- Content: one-box peer broker + brochure commands, the real
  two-machine recipe (`tools/deploy.sh`), honest non-claims, proof via
  `facade-ctl sessions` on A vs B.
- Whether C3's terminal block shrinks to the brochure command and the
  runbook carries the rest.

### 9. i18n flip is very slow — resolved (one transaction)

Human report: "was very slow to load." Confirmed on the pacing-pass
walk: **every flip logged `CMD_IMPORT_I18N: OK (imported 750 entries)`**
and each pack file took ~1.85s to land — **~5.5s per flip**, almost
all of it import (the REPLACE rebuild is only ~40ms).

Cause: `store_i18n_add_scoped` is one auto-commit INSERT per row.
Under WAL + synchronous=FULL that is an fsync per row (~10ms × 750).
`i18n_import_app_sources` ran 750 of them on every click.

Fix (`facade/src/broker/i18n/i18n.c`): wrap the whole
`i18n_import_app_sources` body in `BEGIN IMMEDIATE` / `COMMIT`. One
commit for the run — and the import is now all-or-nothing instead of
leaving partial rows on a mid-import failure. No wire/protocol change;
single-file `CMD_IMPORT_I18N` is no longer worth the surface.

Measured:

| | per flip (750 rows) | full flip (import+set_language) |
|---|---|---|
| before | ~5.5–5.8s (first import ~16s) | ~5.8s |
| after | ~2ms (cold ~160ms) | **~90ms** |

Evidence: `_tmp/bench_import` (42ms warm), post-fix
`test/demonstrator/tmp/log/facaded.log` (all four packs land in the
same 2ms; `CMD_IMPORT_I18N` OK at +42ms, `CMD_SET_LANGUAGE` at
+87ms). Full `DEMO_WALK_ALL` walk after the fix: 4 imports, no
ack-timeouts, no eaten Next clicks, Page 1/19…19/19 on screen.

`test/i18n` and `test/facaded_store` pass (double-import + layer-4
override precedence still hold through the transaction).

~~Single-file import / stage-once-import-once~~ — unnecessary once
batched. ~~Gate Next on flip ACKs~~ — done (issue 10).

### 10. Demonstrator rushes ahead and gets out of sync — resolved (pacing gate)

Human report: "Demonstrator rushed ahead and got out of sync."

Two flavours, same root (nothing waits for a flip to finish):

- **Walk mode** holds `WALK_HOLD_DEFAULT_S = 0.6s` per beat
  (`WALK_HOLD_S["Skin flick"] = 10s`). A language flip takes far
  longer than 0.6s (issue 9), so the walk is already clicking into
  the next language while the previous window is still rebuilding.
- **Human mode** is self-inflicted the same way: clicking Next during
  a rebuild means the click lands on a window that is about to be
  torn down.

Resolution (applied, demo-side only): a flip pacing gate in
`demonstrator.py`.

- `apply_lang` arms `flip_begin()` after sending IMPORT +
  SET_LANGUAGE. Acks arrive as **`CMD_STATE_ACK` on `on_state`** —
  note `facade_bind_on_ack` is dead API (bind registers it, never
  fires it) — and tick the gate down; the last ack opens a settle
  window (`FLIP_SETTLE_S`, default 0.75s, `DEMO_FLIP_SETTLE_S`) for
  the face rebuild.
- `on_next` ignores clicks while the gate is closed ("language flip
  still landing — Next ignored"); the walk waits the gate out before
  hold/capture, so captures land on the settled window.
- 30s timeout (`DEMO_FLIP_TIMEOUT_S`) — a lost ack can never wedge
  the tour.
- Walk hold for the `i18n` beat raised to 3s (`WALK_HOLD_S["i18n"]`)
  — settled viewing time per language.

Verified: gate unit checks (`_tmp/flip_gate_test.py`, fake clock —
arm/ack/settle/timeout/re-arm) plus a full `DEMO_WALK_ALL=1` run:
exactly one import per language (old symptom: packs imported several
times over), i18n captures ≥11s apart, no ack timeouts, mid-flip
clicks correctly eaten. Slowness that remained was issue 9 (750-row
whole-directory import per flip), not pacing — since fixed (see
issue 9).

## Copy authoring — prose-shaped source (superseded, simplified)

The old direction — paragraph breaks from the source's own shape,
blank lines vs a `<p>` marker — is **superseded**: narrations now
use single line breaks only (no `\n\n`, no paragraphs anywhere).
The paragraph-shape question is moot; `script.md` no longer shows
`(blank line)` rows.

What remains, optional and not urgent: the copy still spells line
breaks as ordered `\n` escapes inside concatenated strings. Natural
Python heredocs would let the source read as the lines it renders —
triple-quoted strings, `inspect.cleandoc()` to drop the indentation
wart. Verify rendering in the TextArea early (indentation, exact
breaks); fall back to escapes if it doesn't hold. Rationale (user)
still stands: Python is the demonstrator language **by choice** —
work with its idioms, don't port it.

Applies to BEATS_A / BEATS_B narrations and the welcome strings in
`main()`. Terminal copy stays literal short lines. `script.md`
tables keep the rendered form.

## Constraints / how to run

- `script.md` is script of record — sync it whenever copy changes.
- Lint every `.face` edit: `squiz -b <file> --lint`.
- Kill by PID. Never `pkill -f 'facaded|demonstrator'` (self-matches
  and hangs). Never touch the system facaded `/home/clam/bin/facaded`
  (pid 2243289 at time of writing). Note there is a **second checkout**
  at `~/dev/Facade/facade` with its own facaded — never kill across
  trees.
- `run.sh` wipes `test/demonstrator/tmp` and `test/demonstrator/log`;
  tour log at `test/demonstrator/tour.out`; `DISPLAY=localhost:11.0`.
- Relaunch:
  `DISPLAY=localhost:11.0 nohup apps/demonstrator/run.sh > test/demonstrator/tour.out 2>&1 &`
- Walk mode: `DEMO_WALK=1` / `DEMO_WALK_ALL=1` → captures land in
  `tmp/tour_walk/`.
- Temps in repo-local `./_tmp/`; `test/NAME/tmp/` and `test/NAME/log/`
  for tests; `~/.facade/` home; `~/bin/` binaries.
- Narration = line breaks, NOT Markdown (user decision).
- `gtk-bluepencil.css` is intentional ChatGPT output — layout fixes
  fine, do not replace it.
- Design rule: the human drives everything; the guide starts
  processes and never drives UI.
- Don't open the tour with fancy CSS — dull → technicolor at A6.
- Bind callbacks must never call `bind.poll()`
  (`FACADE_BIND_ERR_REENTRANT` is fatal): record intent, main loop
  does I/O. `safe_var` queues when there is no surface.

## Older queue (not from this walk)

- dandy: 3 tabs / 1 occupied; load ~20s.
- visage crash on CMD_SWITCH_FACE → vener (needs repro + log).
- `LOG=1` Makefile switch, in-tree log paths.

## Next session, in order

1. ~~**Explicitly exercise the Bug 5 repro**~~ — **done 2026-12-23**:
   `test/demonstrator/bug5_switchback.py` drove Stage B narrator →
   flint → veneer; welcome narration re-applied on the TextArea after
   switch-back (10/10). See [`bug_analysis.md`](bug_analysis.md).
2. Optional copy polish: heredoc copy authoring (see copy-authoring
   note) if the `\n` escapes start to hurt; TextArea sizing (1) when
   spec work is wanted.
3. Flint TextArea (4) and the older queue when there is room.

Done and verified on this pass: issue 9 (import transaction), issue
10 (pacing gate), Page N/19 labels on a full walk (1/19…19/19).

Not ours to start: the language-flip rebuild itself (issue 7) is
written up in `facade/doc/i18n.md` for future devs/committee.

Watch on the next walk: A2's last line (trimmed a pass back — should
sit inside the box now), and whether `height(480)` with the fixed box
feels too empty below the buttons.
