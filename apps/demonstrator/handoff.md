# Demonstrator — handoff

Written after the copy-rewrite walk. Script of record is `script.md`;
code is `demonstrator.py`. When they disagree, the script wins — keep
them in sync.

Updated after the sizing/copy pass: window `height(480)`, all
narration paragraph breaks collapsed to single line breaks, A2
trimmed. TextArea sizing itself is deferred — see issue 1.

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
(countdown: state lives in the process) → three Faces (visage) →
languages are files (i18n) → structure crosses the wire (network) →
**X11 ships pixels. Facade ships structure.***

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

After CMD_SWITCH_FACE (visage) back to veneer the narration is empty
on the current screen; it returns on the next one. Same root as the
missing dandy dropdowns: a freshly attached face gets the *default*
values, not the current bound-var values.

Fix: replay bound vars on attach / face-switch (broker-side on
FACE_READY, or a guide repaint on the attach event). Would also fix
the visage ComboBox options — `visage main.c:186` only pushes options
"when the list actually changes", so a reattached face never sees
them and dandy draws an empty `<select>`.

### 6. i18n buttons don't translate

Language flips never rewrite `[Next]` / `[Quit]`. The packs
(`apps/demonstrator/i18n/{en,fr,ru,en-DisneyVillain}.i18n`) do have `next`/`quit`
keys. Suspects:

- Translate-block parsing — `facade/src/broker/i18n/plan.md:6`:
  `@key("value")` syntax doesn't parse today. The face has a
  `Translate[ @next("Next") @quit("Quit") ]` block.
- `i18n_translate_tree` resolve order (`facade/src/broker/i18n/i18n.c`
  ~:433).

### 7. Language flip recenters the window (it is reloading)

Every i18n flip does `bind.reload()` = close all surfaces + re-register
→ window position resets to centre, plus a surface gap (sends in the
gap → "connection failed"). Closely coupled with #6: apply translation
with targeted updates (or broker-side at paint) and stop using a full
reload for language changes.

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
  (pid 2102449 at time of writing).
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

1. ~~StageC.md + Close-beat command (issue 8)~~ — done (see Where
   things stand). Walk the tour once to eyeball C1–C3 and the new
   Close terminal line.
2. Then the product bugs: var replay on attach (5), i18n buttons (6) +
   no-reload flips (7).
3. Optional: heredoc copy authoring (see copy-authoring note) if the
   `\n` escapes start to hurt; TextArea sizing (1) when spec work is
   wanted.
4. Flint TextArea (4) and the older queue when there is room.

Watch on the next walk: A2's last line (trimmed this pass — should
sit inside the box now), and whether `height(480)` with the fixed
box feels too empty below the buttons.
