# apps/demonstrator — the self-guided Facade tour

One command; real windows on the dev's desktop; a narrator window that
walks them through every selling point, one Next click at a time.

**Design rule #1: the human drives everything.** The demonstrator starts
processes and narrates — it never drives an app's UI. No synthetic
clicks, no seat-taking: we don't know if a stranger has an agent, how
it would be set up, and they would never grant it access. Everything
on screen is either us showing structure or their own hands proving it.

(Directory is lowercase to match `apps/*` convention.)

## Design rules (decided)

- Star app: **countdown** — drive it (Start/Stop/Reset), toggle 1↔2
  windows while it counts (`facade_bind_reload`).
- Faces: **veneer (GTK3) · flintlock (FLTK)** — two toolkits, one
  blueprint. **visage** hot-swaps them live. dandy is out of the demo
  (slow; browser prefs unreliable).
- **CSS is a selling point**: dedicated skins for veneer
  (flintlock ignores CSS — that asymmetry IS the point: skin is face
  policy, structure is contract).
- i18n: live language-change beat — labels flip, code doesn't.
- **squiz opens** (no daemon/DB/config), **facaded takes over** for
  session features (visage + registry, i18n packs, CSS push, network).
  The ladder file → preview → session → network is the demo.
- Everything for the demo lives in THIS directory: guide, blueprints,
  toys, CSS, i18n packs, scripts. Sandbox home under
  `test/demonstrator/`. No install: repo binaries, real DISPLAY.
- Pages carry the pitch; wire show (JSON lines) prints to the terminal.

## Run-of-show (current plan)

### Phase A — squiz: no daemon

| # | Beat | Kind | What happens |
|---|------|------|--------------|
| 1 | Intro | page | X11/VNC ship pixels; Facade ships structure. Claim ladder in one line. |
| 2 | Read a blueprint | page | Print `countdown.face` in the terminal; walk tree / `Var` / `onclick` / `@keys`. |
| 3 | Drive the countdown | hands-on | Start/Stop/Reset are theirs. |
| 4 | Toggle windows | hands-on | 1↔2 windows, count never stops. |
| 5 | Strings are data | page | The `Translate[@key]` block they just read = i18n preview. |

### Phase B — facaded: the session

| # | Beat | Kind | What happens |
|---|------|------|--------------|
| 6 | Transition | page | squiz is Notepad for blueprints; facaded is the OS they live in. |
| 7 | Swap the renderer | hands-on | visage: pick countdown, Try veneer/flintlock — count continues. |
| 8 | Skin | hands-on | CSS flip: veneer recolors live (broker mtime hot-reload); flintlock refuses. |
| 9 | i18n language change | page + live | Flip language; labels change, code doesn't. |
| 10 | LLMs can write a Face | page | `face.h` + a widget switch; mock_face/flintlock/veneer draw the same tree. |
| 11 | acme & ctl | page | *If* you have an agent these are the safe handles (JSON lines, named vars/signals). `facade-ctl sessions` runs live, read-only. NOT driven here. |
| 12 | Your language + the wire is tiny | page | C/Perl/Go/Python bindings; `wire.h` message types; no DOM, no framebuffer tunnel. |
| 13 | Honest limits | page | One seat per surface; local UDS has no peer-cred; flintlock ignores CSS; acme is local bind. |

### Phase C — network

| # | Beat | Kind | What happens |
|---|------|------|--------------|
| 14 | Network, simulated | hands-on | Printed commands start broker A (face listener, or skip): app on B, window via A — real QUIC+PSK, one box. |
| 15 | You choose how to test it | page | Confidence line + Tier 1 (copy payload: new account or same-arch machine — **user copies**), Tier 2 clone, Tier 3 agent. Guide only prints paths. |
| 16 | Close | page | Claim ladder + one terminal command: brochure `--landing apps/demonstrator/StageC.md` — Tier 1/2/3 recipes, proof, non-claims. |

## Two-host network demo — audience deployment (discussion)

Beats 14–16 hand the audience a **choice of how to test**, not a single
scripted path. Framing (user): **"We are so confident that network
Facade works that we will let you decide how to test it."**

Design rule #1 extends across the LAN: **the demonstrator never
copies, never ssh's, never starts their second host or second
account.** Everything on the far side is done by their hands (or their
own agent). The guide only prints paths into `StageC.md` / the ai-setup
doc.

Assumed audience tiers, in ascending order of effort required:

| Tier | Who | What they do |
|------|-----|--------------|
| **1. Copy payload** (primary) | devs with two same-arch/OS targets — **new account on this box**, or a second machine | copy a small payload to fixed locations (they choose scp/USB/`cp`); `setup.sh`; peer INI |
| 2. Clone + make | others, if beguiled into it | full `git clone` + build on the second machine; no version assumptions at all |
| 3. Agent harness | anyone with an AI coding agent | point their agent at `ai-setup-network-demo.md`; the agent does tier 1 or 2 for them |

**Single-host variant (two users)** is the Tier 1 default when no second
machine exists: copy known-good binaries into `/home/otheruser/`, run
`setup.sh`, two `FACADE_HOME`s, same QUIC handshake — no physical LAN
hop. Counts as "does the peer code work end-to-end"; does not prove
physical separation.

"Close enough" = same architecture and OS version, so dynamically
linked binaries just work when copied (`ldd` smoke check in StageC).
Network-wise both sides still need to reach each other — brokers talk
broker↔broker over QUIC, no discovery, no NAT traversal; see
`demo_peer.md`. The demonstrator's job is only to beguile (beat 14
already proved the wire on one machine) and then hand over
easy-to-follow instructions: exact commands, expected output line,
visible success criterion — window appears on the other screen. Tier 3
needs no paste-prompt: ship `ai-setup-network-demo.md` and they point
their agent at it.

### What each host actually needs (payload analysis)

QUIC terminates at the broker, so **facaded is non-negotiable on both
hosts**; the halves differ:

| Host | Payload |
|------|---------|
| A — app side | facaded + `libfacade-bind.so` + app. Or script app: python3 + `_facade_bind.so` + one `.py` file (the demonstrator itself is exactly this shape) |
| B — face side | facaded + `libfacade-face.so` + face binary; GUI toolkit comes from the OS |

Copy-path notes:

- Under same arch + same OS version, dynamically linked binaries just
  work. The one sharp edge: `_facade_bind.so` is pinned to a CPython
  minor version — tier 1 assumes their python matches; tier 2 doesn't
  care.
- Script app on B means the app logic is text: copyable, diffable,
  live-editable on stage. The face side (A) must ship a binary anyway (it's
  the renderer), so nothing is saved by scripting A.
- Certs + peer config are tiny files; `demo_peer.md` already carries
  the exact INI for both sides.
- Concrete Tier 1 file list lives in `apps/demonstrator/StageC.md` →
  "Tier 1: copy payload" (audience runs the `cp`/`install` themselves).

### Open questions

- **pewter as the Stage C face (possibility, not confirmed).** A TUI
  face would make the remote half work on headless SSH hosts — no
  GUI toolkit on B, no X11 forwarding, window is a terminal pane.
  That fits the Tier 1/2 audience (often a bare server or second
  account) better than veneer/flintlock. **Live vars now land** after
  `FACE_READY` (pewter watches the app socket; the old broker-only
  fd left `on_var` dead). Brochure paints `docs`/`title`/`body`.
  Host B’s payload shrinks to facaded + `libfacade-face.so` + pewter
  (no GTK/FLTK).
- Fixed Tier-1 install locations: sandbox `FACADE_HOME` or real
  `~/.facade/`? (Sandbox keeps their machine clean; real home makes a
  later tier-2 install reusable.) StageC currently assumes `~/bin` +
  `~/.facade` on the far side.
- `tools/deploy.sh` stays **internal** (optional footnote only) —
  audience-facing text must not require ssh.

## Files

| Path | Role |
|------|------|
| `run.sh` | Entry point: sandbox harness (was `tools/demo_tour.sh`) |
| `demonstrator.py` | The guide: narrator app (bind seat) + scene runner + process adapters (was `apps/tour/tour.py`) |
| `ai-setup-network-demo.md` | Audience path for the two-host beat: an AI agent reads this and sets up both hosts (no ssh from our side) |
| `demonstrator.face` | Narrator window (scene text + Next/Quit) |
| `demo_a.face`, `demo_b.face` | First-draft scaffolding (superseded by countdown; may feed the layout-trio extra) |
| `css/` | (to create) Skins for veneer (GTK CSS) |
| `i18n/` | (removed) Packs now come from the repo corpus [`i18n/`](../../i18n/) |
| `toys/` | (to create) Purpose-built extras below, each self-contained |

`test/screenshot/` (capture gate) is a test, not demo code — stays in
`test/`. Screenshots are out of the demo.

## Current state

- **Script of record:** `script.md` — A1–A9 / B1–B6 / **C1–C3** voiced.
  This file is plan/history.
- **`demonstrator.py`** implements stages:
  - **A (squiz)** A1–A9. Skin flick recolors the *narrator* window
    (`squiz -s live.css`, seeded `gtk-bluepencil.css`). No squiz i18n
    path — `@next` is resolved from the face `Translate` block until
    Stage B flips language through the broker DB. A8 is the facaded
    transition, not an i18n beat.
  - **Open timeout** — Phase A open is squiz-only. Guide logs
    `[open]` stages (hello → register → wait-surface) and fails after
    `DEMO_OPEN_TIMEOUT_S` (default 15s) with elapsed time instead of
    hanging. facaded is not involved until A9.
  - **reload is a surface gap** — `bind.reload()` closes every surface
    then re-registers. Sends in that window raise
    `RuntimeError: connection failed` and used to kill the tour on the
    first i18n Next. Fix: `wait_surface` + `safe_var` + `repaint`
    after every reload. One bad click must not end the tour
    (`on_next` catches).
  - **visage needs the bind URI** — default is
    `$FACADE_HOME/sock/facaded.sock`; sandbox facaded listens on
    `bind.sock`. `Visage.ensure` passes `--facaded-socket`.
  - **A9** starts sandbox facaded (`faces.db` + config under
    `test/demonstrator/tmp/`) and re-execs this file with `DEMO_STAGE=B`.
  - **B (facaded)** B1 countdown, B2 toggle (human), B3 visage, B4 i18n,
    B5 i18n files, B6 network door.
  - **C (network)** C1 hands-on: guide writes B sandbox + certs +
    `start_peer.sh` and **prints** the commands. Human starts broker A +
    `apps/brochure` on B (or skips). Guide never starts/stops/drives either.
    C2 deploy two-host. C3 close + your-turn.
- **countdown / visage / brochure stay in `apps/*`** — the guide starts
  countdown/visage; brochure is **human-started** (network beat). They
  are product, not demo toys.
- No live-edit beat. No screenshots.
- **Peer redial** (`facade/src/broker/peer.c`): app host (B) arms `[peers]`
  at A9 and redials every 2s so face host A can start mid-tour. LAN IP detected;
  honest skip if loopback-only.

## Decided (this slice)

| # | Decision |
|---|----------|
| Phase A narrator | **Dual squiz** — narrator and countdown are each their own one-shot squiz (private `mkdtemp` UDS). No facaded anywhere in Phase A. |
| First slice | **Phase A vertical** — beats 1–5 + close, clickable end-to-end. |
| Read-a-blueprint | **countdown only** (undecided #11). |
| Design rule #1 | Structural: the guide owns its own bind seat and the countdown *process* only. No path to countdown's seat/wire. |

## Undecided extras (pick before/during build)

1. **Drag me / click me** (silent-motion proof) — drag the window for
   5s (terminal stays silent — zero bytes), click one button (one line
   appears). "Silent motion never crosses the wire" proved by their own
   hands. Needs a tiny app that echoes every signal/var it receives.
2. **Kill the renderer** — guide runs `pkill -f veneer` mid-count; the
   window dies and comes back, count still running. Proves the face
   respawn machinery FACE_SWAP is built on. One shell command.
3. **Layout trio** — phone/desktop/kiosk: one app, three blueprints,
   same vars, cycle them. "Responsive without CSS breakpoints — you
   ship declarations and choose per form-factor."
4. **Edit-the-blueprint loop** — guide edits a label in a `.face`
   (`sed` in the terminal), reload, UI updates. The live beat for the
   "LLMs create UIs" page: an agent's workflow is edit text → reload →
   look.
5. **Click→paint latency** — a button that displays its own
   click→var→paint time. Numbers over adjectives; label exactly what
   is measured (app-side round trip, not photons).
6. **Polyglot counters** — ~20-line apps in C/Perl/Go/Python loading
   the SAME blueprint. "The UI is a file; the logic is anything that
   speaks the wire."
7. **Real hex dump** — one actual VAR message's bytes in the terminal:
   "this is the entire cost of changing a label."
8. ~~**dandy scope**~~ — dropped: dandy is out of the demo (slow;
   browser prefs unreliable). Keep veneer/flintlock only.
9. **i18n flip mechanism** — settings UI (groucho) vs CLI/import vs
   sandbox pack swap; which second language?
10. **Network beat flavor** — hands-on "you start broker A" (prints
    commands; earlier preference) vs fully scripted by the guide.
11. **squiz beat scope** — countdown only, or also hello (shortest
    `.face`) in the read-a-blueprint page?

## Open items (needed by the run-of-show regardless)

- Sandbox faces DB: veneer + flintlock + facade-ctl (no dandy — out of
  the demo).
- visage admin list in the sandbox config (`CMD_SWITCH_FACE` path).
- CSS skins: veneer sheet that reads well (GtkCssProvider).
  `faces/veneer/styles/gtk-aqua.css` is material. flintlock unaffected
  by design.
- i18n: one second-language pack for countdown (keys are already
  `@`-style).
- Phase A→B transition mechanics: stop squiz, start facaded sandbox,
  reconnect guide. Countdown starts at **B1c** (page 11) against the
  session — not during the handoff.
- Rehearsal timing per beat once the scenes exist (self-guided, so
  timing is soft; watch for beats that stall on one machine quirk).

## Tricky bits (why the code looks like it does)

- **Never `bind.poll()` from a signal callback.** `on_next` runs *inside*
  `bind.poll()` (the dispatcher). A nested poll raises
  `FACADE_BIND_ERR_REENTRANT` ("nested poll/drain from callback") and
  used to kill the tour at the i18n beat. Rule: callbacks record intent,
  the main loop performs I/O. `safe_var` records every send into
  `_last_vars` and queues `(name, val)` when no surface is up;
  `apply_lang` / `on_surface_ready` set `_pending_repaint`; `say()`
  defers its DEMO_CAPTURE grab. The main loop drains all three right
  after `poll()` returns. Order matters — repaint first (re-sends
  `_last_vars`, so a reload **or** external FACE_SWAP restores
  narration), then the queue (overrides with newer values like
  "Cool."), then capture.

- **`bind.reload()` is a surface gap.** It closes every surface then
  re-registers. Any send in the gap raises "connection failed". Every
  i18n flip does a reload, so this is the normal path — hence the queue,
  not error handling.

- **visage needs `$FACADE_HOME/apps/visage/visage.face` on disk.** It
  reads the file before REGISTER. `run.sh` wipes `$FACADE_HOME` per run,
  so `write_facaded_sandbox()` must seed it (plus pass
  `--facaded-socket`, since visage defaults to `sock/facaded.sock` and
  the sandbox listens on `bind.sock`).

- **Countdown two-window layout.** `push_display` sends `count` to every
  surface, so both windows used to show the same 72px number. The main
  window in `countdown2.face` now shows a "Controls" panel instead; the
  log window owns the count. `default("100")` means a stale widget would
  still paint "100" — the widget has to leave the blueprint, not just
  stop receiving the var.
- **A9 is narrate-then-act.** `beat_to_facaded` only prints and arms
  `ctx.exit_pending`; `do_rebirth` runs on the *next* click. Same click
  used to start facaded, spawn stage B and kill the window, so the last
  screen could never be read. Walk mode's end check also holds while
  `exit_pending` is armed so `DEMO_WALK_ALL` still reaches B.
- **Guide deaths are pinned.** `install_crash_log()` dup2's fd 2 onto
  `$FACADE_HOME/log/guide-crash.log`, enables `faulthandler`, and installs
  an `excepthook` that writes the traceback to that file *and* stdout.
  squiz spawns the guide with inherited fds, and the guide had been dying
  with nothing in tour.out.
