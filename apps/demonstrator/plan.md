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
- Faces: **veneer (GTK3) · flint (FLTK) · dandy (browser)** — three
  toolkits, one blueprint. **visage** hot-swaps them live.
- **CSS is a selling point**: dedicated skins for veneer and dandy
  (both honor stylesheets); flint ignores CSS — that asymmetry IS the
  point (skin is face policy, structure is contract).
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
| 7 | Swap the renderer | hands-on | visage: pick countdown, Try veneer/flint/dandy — count continues. |
| 8 | Skin | hands-on | CSS flip: veneer+dandy recolor live (broker mtime hot-reload); flint refuses. |
| 9 | i18n language change | page + live | Flip language; labels change, code doesn't. |
| 10 | LLMs can write a Face | page | `face.h` + a widget switch; mock_face/flint/veneer/dandy draw the same tree. |
| 11 | acme & ctl | page | *If* you have an agent these are the safe handles (JSON lines, named vars/signals). `facade-ctl sessions` runs live, read-only. NOT driven here. |
| 12 | Your language + the wire is tiny | page | C/Perl/Go/Python bindings; `wire.h` message types; no DOM, no framebuffer tunnel. |
| 13 | Honest limits | page | One seat per surface; local UDS has no peer-cred; flint ignores CSS; acme is local bind. |

### Phase C — network

| # | Beat | Kind | What happens |
|---|------|------|--------------|
| 14 | Network, simulated | hands-on | Printed commands start broker B (or skip): app on A, window via B — real QUIC+PSK, one box. |
| 15 | Do it for real | page | `tools/deploy.sh user@host` + `demo_peer.md` — "you already did the hard part on this machine". |
| 16 | Close | page | Claim ladder + "your turn" commands to run the pieces themselves. |

## Two-host network demo — audience deployment (discussion)

Beats 14–16 promise "do it for real" on a second machine. Decided
framing: **we never orchestrate their box** — no ssh from our tools,
no remote control. Design rule #1 extends across the LAN: everything
on the second host is started by their hands (or their own agent).

Assumed audience tiers, in ascending order of effort required:

| Tier | Who | What they do |
|------|-----|--------------|
| 1. Copy files | fairly large chunk of devs who can find two machines close enough together (same arch + OS version) | copy a small payload to fixed locations on both hosts |
| 2. Clone + make | some others, if beguiled into it | full `git clone` + build on the second machine; no version assumptions at all |
| 3. Agent harness | anyone with an AI coding agent | point their agent at `ai-setup-network-demo.md`; the agent does tier 1 or 2 for them |

**Single-host variant (two users):** if they have (or create) a second
user on their box (`/home/otheruser/`), they can copy known-good
binaries into that user's `~/bin/` + `~/.facade/lib/`, run setup.sh,
and test the full peer path with two facaded instances under separate
`FACADE_HOME`s. Same QUIC handshake, same wire, same deny-by-default —
just no physical LAN hop. No arch/OS assumptions, no scp, no firewall
debugging. Counts as a valid network demo for "does the peer code work
end-to-end"; doesn't prove physical separation. Good tier-1 fallback
when a second machine isn't available.

"Close enough" = same architecture and OS version, so dynamically
linked binaries just work when copied. (Network-wise both hosts still
need to reach each other on the LAN — brokers talk broker↔broker over
QUIC, no discovery, no NAT traversal; see `demo_peer.md`.) The
demonstrator's job is only to beguile (beat 14 already proved the wire
on one machine: "you did the hard part here") and then hand over
easy-to-follow instructions: exact commands, expected output line,
visible success criterion — window appears on the other screen, count
still running. Tier 3 needs no paste-prompt: devs have AI harnesses,
so we ship `ai-setup-network-demo.md` in this directory and they point
their agent at it. One instruction text serves humans and agents alike.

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
- Script app on A means the app logic is text: copyable, diffable,
  live-editable on stage. The face side must ship a binary anyway (it's
  the renderer), so nothing is saved by scripting B.
- Certs + peer config are tiny files; `demo_peer.md` already carries
  the exact INI for both sides.

### Open questions

- Exact tier-1 payload list and fixed install locations — sandbox
  `FACADE_HOME` or real `~/.facade/`? (Sandbox keeps their machine
  clean; real home makes a later tier-2 install reusable.)
- A cheap "same OS version" smoke check for tier 1 (e.g., `ldd` on the
  copied binaries) so failure is instant and self-explanatory.
- Beat 15 currently names `tools/deploy.sh user@host` (ssh). That stays
  as *our* internal tool; audience-facing text must not require it —
  `ai-setup-network-demo.md` is the audience path.

## Files

| Path | Role |
|------|------|
| `run.sh` | Entry point: sandbox harness (was `tools/demo_tour.sh`) |
| `demonstrator.py` | The guide: narrator app (bind seat) + scene runner + process adapters (was `apps/tour/tour.py`) |
| `ai-setup-network-demo.md` | Audience path for the two-host beat: an AI agent reads this and sets up both hosts (no ssh from our side) |
| `demonstrator.face` | Narrator window (scene text + Next/Quit) |
| `demo_a.face`, `demo_b.face` | First-draft scaffolding (superseded by countdown; may feed the layout-trio extra) |
| `css/` | (to create) Skins for veneer (GTK CSS) + dandy (browser CSS) |
| `i18n/` | (to create) Language packs for the live flip |
| `toys/` | (to create) Purpose-built extras below, each self-contained |

`test/screenshot/` (capture gate) is a test, not demo code — stays in
`test/`. Screenshots are out of the demo.

## Current state

- **Script of record:** `script.md` — A1–A9 / B1–B6 / **C1–C3** voiced.
  This file is plan/history.
- **`demonstrator.py`** implements stages:
  - **A (squiz)** A1–A9. Skin flick recolors the *narrator* window
    (`squiz -s live.css`, seeded `gtk-bluepencil.css`). A8 flips `@next` via `~/.facade/i18n/tour.i18n`
    + SIGHUP (packs in `i18n/{en,fr,ru,arr}.i18n`). A8b is the invite.
  - **A9** starts sandbox facaded (`faces.db` + config under
    `test/demonstrator/tmp/`) and re-execs this file with `DEMO_STAGE=B`.
  - **B (facaded)** B1 countdown, B2 toggle (human), B3 visage, B4 i18n,
    B5 i18n files, B6 network door.
  - **C (network)** C1 hands-on: guide writes B sandbox + certs +
    `start_peer.sh` and **prints** the commands. Human starts broker B +
    `apps/brochure` (or skips). Guide never starts/stops/drives either.
    C2 deploy two-host. C3 close + your-turn.
- **countdown / visage / brochure stay in `apps/*`** — the guide starts
  countdown/visage; brochure is **human-started** (network beat). They
  are product, not demo toys.
- No live-edit beat. No screenshots.
- **Peer redial** (`facade/src/broker/peer.c`): A arms `[peers]` at A9
  and redials every 2s so B can start mid-tour. LAN IP detected;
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
8. **dandy scope** — dandy in visage's Try list (3-way swap) or dandy
   showcased only in the CSS beat (same stylesheet on GTK + browser)?
9. **i18n flip mechanism** — settings UI (groucho) vs CLI/import vs
   sandbox pack swap; which second language?
10. **Network beat flavor** — hands-on "you start broker B" (prints
    commands; earlier preference) vs fully scripted by the guide.
11. **squiz beat scope** — countdown only, or also hello (shortest
    `.face`) in the read-a-blueprint page?

## Open items (needed by the run-of-show regardless)

- Sandbox faces DB: veneer + flint + dandy + facade-ctl. dandy's browser
  assets must be copied into the sandbox (`tools/update.sh` does this
  for real installs — `run.sh` must replicate).
- visage admin list in the sandbox config (`CMD_SWITCH_FACE` path).
- CSS skins: 2 sheets that read well on both veneer (GtkCssProvider)
  and dandy (browser `<style>`). `faces/veneer/gtk-aqua.css` is
  material. flint unaffected by design.
- i18n: one second-language pack for countdown (keys are already
  `@`-style).
- Phase A→B transition mechanics: stop squiz, start facaded sandbox,
  restart countdown — "same file, now a session".
- Rehearsal timing per beat once the scenes exist (self-guided, so
  timing is soft; watch for beats that stall on one machine quirk).
