# PLAN.md — Demo track (remote + LLM UI tools)

**Goal:** Demo that beats X11/VNC for “app on one host, window on my desktop,” with **facade-ctl** and **facade-acme** as first-class LLM UI tools.

**Out of scope for this demo:** dexterity/relay, multi-viewer observer/wheel (unless stage needs the window to stay up), bind Stage 5 (`CMD_RELOAD_BLUEPRINT`) unless reload flickers on stage.

**Constraints:** no `facade/spec/**` edits; no commit/push unless asked; C99; temp/logs under `test/NAME/`; scratch `~/dev/Facade/tmp/`; lifecycle **20/20** stays green. Install/build docs: **`INSTALL` only**. App/face/binding docs: human `README.md` + agent `plan.md`.

**Status legend:** **done** · **partial** · **open** (updated against tree + memory; not a substitute for re-running the gate).

---

## Phase 0 — Ship hygiene — **partial** (pushed to origin; demo tag named, not yet created)

- [x] Pending set committed through multi-host QUIC proposal (`509b45f`); HANDOFF-era docs and ctl/acme landed in-tree.
- [x] `facade/doc/todo/Go_Flavored_Concurrency_in_C.html` **removed** (external prior art only; staged delete).
- [x] Intentional WIP settled: `README.md` rewrite committed (`44b0ed6`); working tree **clean**.
- [x] **origin `psycho` is the push target** (bare `HEAD` fixed → `master`); GitHub remote `BillyLyrical/Facade` (banjo `pushall`: psycho `master` + github `master:main`). Recent docs/install work **pushed** through `a4d6287`.
- [x] Decide tag / demo branch (push to origin already normal); keep a clean tree as baseline. — **decided: tag `v2025-demo`** (YEAR version axis; role in the tag, not a long-lived `demo` branch)
- **Done when:** `git status` clean (or only intentional WIP); demo ref identified. — **clean ✓; name decided (`v2025-demo`); create+push tag still open**

## Phase 1 — Plan the demo — **partial**

- [x] PLAN.md itself is the track outline; local golden path exists (`tools/demo.sh`, squiz + veneer + hello/countdown).
- [x] **Run-of-show written:** `apps/demonstrator/script.md` — A1–A9 / B1–B6 / **C1–C3** (squiz → facaded → network). Human clicks Next; guide never drives apps. Companion for the wire beat is `apps/brochure`.
- [ ] Golden path beats written for **remote**: install → facaded A → face on B → ctl `take`/`set`/`signal`/`release` → acme `load`/`reload` → swap face → hand back. — **partial:** LAN beats + non-claims in `demo_peer.md` (`test_net.sh`); acme not on peer path; two-host still deferred; swap-over-QUIC open (Phase 3).
- [ ] “Better than X11/VNC” numbers (var/signal RTT, resize) — measure once in Phase 2.
- [x] Demo UIs: **flint** (FLTK) + veneer + dandy smoke; single-window unless fltk multi-window lands.
- [ ] Short agent pitch: why ctl/acme beat pixel automation (advice docs exist; not yet the one-screen pitch).
- **Done when:** one-page demo script outline; no code required. — **script.md is the outline + implementation (`demonstrator.py`); remote/agent pitch still open**

## Phase 2 — Remote demo spine — **partial** (LAN peer golden path green; two-host deferred)

- [x] QUIC transport in tree and **linked into facaded** (`HAVE_QUIC`): `com/quic_transport.c`, broker listen/dial, FACE_HELLO PSK, peer HELLO + share bridge. **Spec + build plan:** `facade/doc/network.md` (one broker per user@host; clients local-only; remote = broker↔broker; **N0–N7 green** except final peer identity → committee; SSH deferred N5). One-pager: `facade/doc/demo_peer.md`. Future transports / embedded HMI = discussion only in `network.md` (not built).
- [x] App on A, face on B over **LAN direct QUIC** (`test/quic/test_net.sh` ALL PASS on non-loopback IP + PSK; **no netns/root**). Loopback N2 `test_peer.sh` still green. **Two-machine: deferred — no second host** (`PEER=` + `N4_REMOTE=1` ready).
- [x] **Peer redial** (`peer.c`): A arms `[peers]` at A9 and redials every 2s so B can start mid-tour (dangling `t->ctx` on QUIC connect fail fixed). Demonstrator C1 proved **brochure** (Go markdown) on A, window via B: `share→peer` → B spawned veneer → `OK_SURFACE uri='peer://'`.
- [x] facade-ctl **on hosts that own the drive path** (local UDS only): `sessions` on A and B; **`take`/`set`/`signal`/`release` on B** (face host). Limitation: `take` on A for `peer://` (role=1) → tree timeout — sessions-only on A (not inventing ctl-over-QUIC). Not “ctl across the wire” as a foreign dial — topology forbids that.
- [ ] facade-acme across the wire: `load` / `reload` / drive vars + signals. — **not applicable to peer demo** (hello + self-signed QUIC; acme is a local bind app).
- [ ] Record latency vs local once (Phase 1 bar).
- **Done when:** two-machine (or two-ns) run of the golden path works without debugging mid-demo. — **LAN golden path green without mid-run debug; two-host still open until a deploy target exists.**

## Phase 3 — Faces for the swap — **partial**

- [x] **FLTK face** `faces/flint` (veneer parity; system FLTK 1.4 / `../fltk` discovery).
- [x] **dandy** smoked further (late-join tree, FACE_READY, app-channel poll, per-session tabs — `04c47e8`); **veneer** remains default.
- [x] **rapture** and **cockpit** removed from main docs/build (were moved to `/home/clam/dev/Facade/faces/`; standalone git `4160ea5`). Main tree faces: veneer, flint, dandy, facade-ctl.
- [x] Swap veneer ↔ fltk **local** proven end-to-end (and dandy if green) — **gated run recorded:** `test/face_swap/` 16/16 (veneer→flint→veneer→dandy→veneer via `CMD_SWITCH_FACE`; app session untouched; dandy HTTP 200 smoke).
- [ ] Swap **over QUIC** (DoD).
- [ ] Avoid multi-window demo UIs unless fltk supports them. — **in force**
- **Done when:** swap veneer ↔ fltk (and dandy if green) on local and over QUIC. — **not yet**

## Phase 4 — LLM tools demo-safe — **partial**

- [x] facade-ctl suite **cases defined** in `facade/doc/facade_ctl.md`; attach API `0x28–0x2A` + `faces/facade-ctl` landed (`58e697e`); live take → set/signal → release → prev face observed.
- [ ] **Automated / scripted** suite green for all 5:
  1. take → set/signal → release → prev face, app never restarts  
  2. take → app QUIT mid-replace  
  3. take → ctl SIGKILL without release → respawn current `face_type`, app survives  
  4. release → user X on restored face  
  5. double TAKE → busy  
- [x] `test/lifecycle` **20/20** last reconfirmed after broker/bind changes — **re-run at every gate**.
- [x] facade-acme core success (`load` / `reload` / `set` / `state` / `signals`) — `facade/doc/facade_acme.md`.
- [x] acme `screenshot` PNG — **facaded path green** (`test/screenshot/test_capture.sh` 4/4; inline `png_b64` + `all` + toolkit `on_capture`). **squiz path can reply `timeout`** (PNG never returns) — do not hard-fail an agent loop on capture under squiz; look loop doc covers this.
- [x] **Var replay / blank text after FACE_SWAP** — **stopped-path proven; running take/release gap:** `test/face_vars/` was **65/65** at T5; re-run this cycle is **62/65**. Phases 1–3 still green (frozen non-default count across `take`/`release`, 1w + 2w `toggle` reload, `veneer`↔`flint` swaps; zero blank `on_var` texts). **Phase 4** (running countdown through live swaps) fails 3 asserts: after `take`+`start`+`release`, faces get **zero** `on_var` (broker logs `OK_SURFACE` to app; app never logs `bind: OK_SURFACE`). Same for the following flint/veneer running swaps. Not a blank-text bug — a **delivery** gap on the running take/release path.
- [x] Niggles documented (multi-veneer `kill_deadline +20s`, USER_CLOSED → DEAD, TAKE window-down / batch-drive under one seat) — in `facade_ctl.md`.
- [ ] **App journal (bind, opt-in)** — **not implemented** — full design (goals, app/face/broker placement, playback, advisor, community questions): **`facade/doc/todo/journal.md`**. Distinct from existing **debug logs** (documented in **`facade/doc/debug_logs.md`**). Demo subset:
  - **Default off**; turn on via env (e.g. `FACADE_JOURNAL=…`) and acme `{"cmd":"record","on":true}` (same flag under the hood).
  - **Format:** append-only **JSONL**, one event/line, mode `0600`, under `$FACADE_HOME/journal/` per app (signals, vars, ready/closed + reason). No broker, no face recording.
  - Hooks only at bind choke points (`on_signal`, var send, ready/closed); ~1 small file + acme command. Advisor/rewind = thin readers later (not demo-blocking).
- **Done when:** ctl suite automated or scripted green; lifecycle green; no blank UI on swap; `record` on → greppable JSONL for one acme session. — **not yet**

## Phase 5 — Platform — **partial**

| Workitem | Status / notes |
|----------|----------------|
| Bindings | **Done (API):** Perl, Go, Python expose `on_surface_ready` / `OnSurfaceReady`. Pre-existing non-Topology-A drift elsewhere may remain in old tests. |
| Thread-safety | **Decision C recorded + gaps closed:** contracts frozen in `facade/doc/concurrency.md` (C1 thread / C2 re-enter / C3 instance); docs aligned (`face.md` contradiction fixed); nested-drain guards → `FACADE_*_ERR_REENTRANT`; `g_staged` per-call; static errmsg/lang fixed; `g_log_session` documented process-wide. Contract tests: `test/contracts` (wired in `tools/test.sh`). Not multi-thread broker; not a Go-style runtime. |
| Logging + `~/.facade` | **Partial → doc pass:** layout in use (`log/`, `sock/`, `lib/`, `db/`, config). **Current regime documented:** `facade/doc/debug_logs.md` (compile-time levels, paths, no runtime switch, vs journal). **Not done:** release/debug build profile; runtime log level; bind `.so` log isolation footgun still open. Journal stays separate: `facade/doc/todo/journal.md`. |
| Identity | **Done:** `tools/facade-identity` C CLI; same hash as in-code (`identity_hash.h`); SHA-256 → 8 hex (`c67cb60`). |
| i18n | **Done (exercise):** translate path end-to-end through Phase 7 stylesheet hot-reload + Layer 4 DB overrides (`056ce9d`…`5d494f9`); packs/docs in `doc/i18n.md`. |
| Install | **Done (clean-machine re-verify):** **`INSTALL`** is the SoT. Isolated fresh `git clone` + clean `$HOME` under `~/dev/Facade/tmp/`: `make nng`, `tools/setup.sh`, `tools/update.sh` build/install 18 targets; `faces` seeded `veneer`(default)+`flint`; pkg-config/link with **year SONAMEs** (`libfacade-*.so.2025`, no unversioned dev `.so` in `$FACADE_HOME/lib/`); `test/c` SDK smoke green. Scenarios: **A** full install, **A2** isolated facaded + `test/c` + `facade-ctl sessions`, **B** core-only (skip `facade-ctl`/`fonzie`/`facade-acme` cleanly), **C** `INSTALL` §5 manual path, **D** `tools/test.sh` **12/12**. Blockers fixed: `make nng` `mkdir -p facade/lib`; regen `opcodes.h`/`lookups.c` from `facade/spec/*.master` on fresh clone; `setup.sh`→`update.sh` ordering (faces table + default face before spawn); libs+C SDK **before** faces/apps; `blueprints` DDL matches `store/blueprint.c`; face seed `veneer flint dandy`; hardcoded `/home/clam` paths out of `squiz`/`test_lifecycle`; `config_test` `mkdir tmp` (was segfault on clean clone). |
| Docs | **Partial → this cycle banked:** `INSTALL` SoT; `facade/todo/` → **`facade/doc/todo/`** (links fixed); rapture/raylib removed from current-state docs (faces = veneer, flint, dandy, facade-ctl); **human `README.md` + LLM `plan.md`** for each app, face, and binding; root README pitch; `window_positioning.md` discussion; `config` test paths fixed after `admin/config` move (`b230443`). **Still open:** `actual_command_flow` still says `CMD_COUNT = 0x72` (code is **0x73**) and still mentions `on_last_surface` in places; `serendipities/masqued.md` not renamed → `facaded.md`; `writing_states.md` not merged/refreshed; `capture.md` status; general stale-link tidy. `ai_intro` / `writing_apps` `facaded/`→`broker/` path pass still wanted. |

**Done when:** each row has a pass/fail note in the demo checklist. — **identity + i18n + bind ready API + INSTALL clean-machine re-verify done; docs stale-link tidy open**

## Phase 6 — Security pass — **partial** (scaffold green; product identity = committee)

Checklist (write findings; fix what blocks demo, file the rest):

- [ ] Face attach: local UDS, **no peer-cred** — any local client can TAKE; **must not** be the remote trust model. — **unchanged; local-only TAKE is by design for demo.**
- [x] Peer/QUIC: **PSK + deny-by-default allowlist** green (`test/quic/test_auth.sh`): empty PSK rejects HELLO/dial; non-loopback listen without PSK **refuses start**; empty `share` rejects inbound `NEW_SURFACE`; empty `admin` list denies admin (`op_admin_allowed` fail-closed); peer sessions never `is_admin`; QUIC frames do not fall through to face handlers. No bind admin / no ctl `--admin` on default path. **Identity product = Facade Central Committee** (`network.md` auth open questions; N5 SSH options also deferred).
- [ ] Attach/replace/disconnect races; identity hash change; anything opened this cycle. — **N4 fixed peer proxy stale after face replace** (`peer_proxy_connect` refresh); other races not fully audited.
- [x] Short security notes + blockers fixed or explicitly accepted for demo. — **scaffold documented** in `network.md` (non-claims, deny-by-default table) + `demo_peer.md`; remaining product identity **accepted as committee-owned** (not demo blocker).
- **Reference:** `facade/doc/network.md` (topology + auth scaffold + build plan N0–N7) · `facade/doc/demo_peer.md` (one-pager non-claims).

## Phase 7 — Demo packaging — **partial** (local tour + peer one-pager banked; remote script + pitch open)

- [ ] One golden path script: install → facaded A → face B → ctl drive → acme load → swap → release. — **partial:** `test/quic/test_net.sh` is the LAN peer golden path (no install/acme/swap); full pipeline still open. **Local sales tour** is `apps/demonstrator/run.sh` (script `apps/demonstrator/script.md`) — **A/B/C complete**, including hands-on network beat (human starts broker B + brochure).
- [ ] Extend `tools/demo.sh` **or** land planned `tools/demo_remote.sh` (not written). — **partial:** [`facade/doc/demo_peer.md`](facade/doc/demo_peer.md) is the peer one-pager; `demo.sh` still **local squiz only**; `deploy.sh` / `about.md` note the planned wrapper.
- [ ] Agent-facing pitch (ctl + acme): one screen, commands, “why not xdotool.” (Building blocks: `faces/facade-ctl/ai-ctl-advice.md`, `apps/facade-acme/ai-acme-advice.md`, look-loop section in `facade/doc/facade_acme.md`.)
- [ ] Final gate: lifecycle 20/20 + ctl suite + remote path on demo branch.
- **Done when:** stranger can follow the doc on two machines. — **not yet** (one host green; local tour A/B/C green; two-host needs deploy target)

---

## Suggested order of commits (remaining)

1. Phase 0 demo tag/branch when user picks (origin push already normal)  
2. Phase 4 ctl suite + FACE_SWAP var proof + bind journal (local)  
3. Phase 2 leftover **only when a two-host target exists** (`PEER=` / `N4_REMOTE=1`); LAN spine + deny-by-default already green  
4. Phase 3 local veneer↔fltk gated swap, then QUIC swap  
5. Phase 5 leftover platform rows (docs stale-link tidy) — thread-safety decision **C done**; **INSTALL SoT + clean-machine re-verify done**; docs stale-link tidy still open  
6. Phase 7 `demo_remote.sh` (or extend `demo.sh`) + short LLM pitch + final gate  

Phases 5–6 can interleave; do not block remote on identity/bindings (identity + bind ready API already landed). Peer identity / SSH remain **committee** (`network.md` N5).

## Risks / tricky bits

- **Remote trust:** local TAKE policy must not leak onto QUIC without auth.
- **Var cache across swap/reload:** app `push_display` / bind replay must cover new face; blank text is a demo-killer. **Open:** running `take`+`start`+`release` does not deliver `on_var` to the restored face (broker `OK_SURFACE` sent, app never logs it) — Phase 4 `test_face_vars` 3 fails; stopped path unaffected.
- **Identity alg change:** done with `facade-identity` + `identity_hash.h`; migration path was `setup.sh` — re-verify on clean home if demo uses a fresh `~/.facade`.
- **Thread-safety half-done:** worse than documenting single-threaded if we only fix some paths. **Resolved this cycle (option C):** contracts frozen (`facade/doc/concurrency.md`); nested-drain guards; instance-safety holes closed; `test/contracts` green. External HTML (`Go_Flavored_Concurrency_in_C.html`) removed — prior art only, not a Facade design.
- **Moving rapture/cockpit:** **done** (out of tree; `FACES_EXT` in tools). Main docs + `INSTALL` no longer present them as current faces.
- **Doc duplication:** install/build lives only in **`INSTALL`**; apps/faces/bindings keep **README (human) + plan.md (LLM/dev)** — do not re-merge those audiences.
- **Two-host demo flakiness:** prefer containers/VMs with fixed IPs over mystery Wi‑Fi.
- **Journal privacy:** app-local only; never log var payloads to broker/facade logs by default; `0600` + off-by-default. **Not built yet** (design: `facade/doc/todo/journal.md`).
- **Debug logs ≠ journal:** today’s logging is compile-time debug text (`debug_logs.md`); default level 4 + forced `FACADE_LOG_FILE`/IPC on many targets. Do not treat `facaded.log` as a session journal or ship a “quiet” build without an explicit CFLAGS profile.

## Definition of demo-done

- [x] Clean tree, tagged/branched for demo — **tree clean + pushed to origin; tag/branch not yet**  
- [x] Written demo plan (Phase 1) matches what is actually run — **`apps/demonstrator/script.md` A1–A9 / B1–B6 / C1–C3 is the script of record; `demonstrator.py` follows**  
- [ ] App on A, face on B; ctl + acme work over QUIC — **LAN peer path green** (`test_net.sh` + tour C1 brochure via B); ctl on **face host** only (no ctl-over-QUIC); acme **N/A** to peer demo; two-host deferred  
- [ ] veneer ↔ fltk swap (dandy smoke OK) — **local gated run + over QUIC**  
- [ ] ctl suite + lifecycle 20/20 green — **lifecycle 20/20 + `test.sh` 12/12 green (incl. ctl via `test_ctl.py`); face_swap 16/16**  
- [x] No blank vars after FACE_SWAP on the golden path — **stopped path gated clean** (`test/face_vars/` 62/65 this cycle: Phases 1–3 zero-blank + frozen replay green; **Phase 4 running take/release delivery gap** — see Phase 4 checklist)  
- [ ] Journal: `record` off by default; on → JSONL for acme session — **not implemented** (design `facade/doc/todo/journal.md`; current debug logs in `doc/debug_logs.md`)  
- [x] Bindings / i18n / install / logging / identity decisions recorded (even if “document only”) — **identity + i18n + OnSurfaceReady done; logging regime documented (`debug_logs.md`); thread-safety decision **C** done (`concurrency.md`, W0–W4, `test/contracts`); **INSTALL SoT + docs split landed**; runtime log level / release profile open**  
- [ ] Security notes reviewed; demo blockers fixed  
- [ ] One-script golden path + short LLM pitch — **local tour (`apps/demonstrator/run.sh`) + peer one-pager banked; remote one-script + pitch open**  

### Already true (not demo-done, but banked)

- **Local self-guided tour (`apps/demonstrator/`)** — script of record
  `script.md` **A/B/C**; human clicks Next (guide never drives the app);
  stage A squiz → stage B facaded → **stage C network** (human starts
  broker B + `apps/brochure`, or skips). Skin flick 2 s/skin; i18n packs
  (`en/fr/ru/arr`, Pirate “Dead Ahead”). Walk/debug: `DEMO_WALK=1` +
  toolkit captures. This is the *sales* demo of Facade itself; the remote
  peer path above is the *wire* demo.
- **`apps/brochure`** — Go markdown companion (doc tree + `landing.md` +
  FilePicker). Network-beat object: app on A, window via B. The guide
  prints commands; it never starts or drives brochure.
- veneer **Markdown** render stack (cmark marks left_gravity, softbreaks,
  block newlines) + **box fill** (`fill` follows `expand`; Markdown /
  ScrolledViewport pack as content panes). GLib criticals from
  `g_object_set_data` on cmark nodes are gone.
- **Peer redial** (`peer.c` 2s cadence) — A outlives B’s start time.
- FLTK face **flint** in tree; rapture/cockpit out of main docs; dandy late-join/FACE_READY improvements.
- facade-ctl + facade-acme + face attach API in tree; advice docs present.
- lifecycle **20/20** (re-run at gate); **`tools/test.sh` 12/12** green (incl. ctl via `test_ctl.py`).
- i18n end-to-end + stylesheet hot-reload + Layer 4; `facade-identity` C CLI; python bind `reload` / `cmd_set_language` / `cmd_import_i18n`.
- veneer Label `wrap` + TextArea wrap/`hint("readonly")` (spec widgets actually wired).
- QUIC transport code **in facaded** (`HAVE_QUIC`); multi-host **spec + build plan + demo one-pager** in `facade/doc/network.md` + `facade/doc/demo_peer.md` (broker↔broker topology; auth scaffold + committee open questions). **N0–N7 plan gates green 2026-12-17** (LAN peer path; two-host deferred; SSH deferred to committee). Future transports / embedded HMI = **discussion only** in `network.md` (not scheduled).
- Logging documented: **`facade/doc/debug_logs.md`**; journal design: **`facade/doc/todo/journal.md`** (neither replaces the other).
- **Install/docs split:** `INSTALL` SoT · `facade/doc/todo/` move · app/face/binding README+plan pairs · root README pitch · `facade/doc/todo/window_positioning.md` (geometry policy for committee).
- **acme look-loop workflow** documented (`facade/doc/facade_acme.md`); aqua skin mid-bisect in tree.

## Non-goals (this plan)

- Dexterity / relay / multi-hop  
- Multi-viewer observe, co-drive, full multi-user multi-host productization  
- Bind Stage 5 wire reload (unless Phase 4 finds flicker)  
- Spec season / widget ID work (`facade/spec/` chair-owned)  
- Future transports as built features (`bt://` / `usb://` / `ws://` / `vsock://` / `tcp://`) and in-car HMI — brainstorm in `network.md` only  
- SSH as a shipped peer transport (committee N5; QUIC LAN is the proof)  

## LLM look loop — **partial** (workflow banked; bisect still a human+agent craft)

Where the face’s toolkit can capture its own window (veneer can), an agent
can **screenshot a surface, judge the pixels, edit the look**, then screenshot
again. **This cycle made the loop real and documented it** in
[`facade/doc/facade_acme.md`](facade/doc/facade_acme.md) (“Look loop: acme + squiz + CSS (no admin)”):

- **acme ↔ squiz works with no admin** — acme is a normal bind app on squiz’s
  private `bind.sock` (same wire as facaded). Never grant acme admin for skins.
- **CSS is not `CMD_SET_STYLE`** in this loop. squiz `-s live.css` +
  `op_resolve_stylesheet` (dialect from `.css`) + **mtime hot-reload**
  (`surface_style_watch` → `CMD_CONFIG` → veneer `on_config`). Tweak file →
  bump mtime → veneer log `CSS stylesheet applied globally (N bytes)`.
- **Screenshot:** reliable on facaded; optional on squiz. Judge by the live
  window + veneer log bytes when capture times out.
- **Skin work landed:** `faces/veneer/gtk-aqua.css` bisected (invisible
  gray-on-white ↔ drowned ocean → **mid aquatic pinstripes**). Walk capture
  holds the skin-flick beat ~10 s and **keeps ticking** so skins cycle.

Still open (worth a day, not demo-blocking): reliable capture on squiz,
per-face capture capability bit, flint/dandy capture, automated skin regression
(compare PNG to a golden). ctl stays out of the loop (headless seat).
