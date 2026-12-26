# Next — Dev Plan

> Updated 2026-12 (post wire-rethink, post demo)
> Previous phases 1–4 (session/surface split, multi-surface, thread safety)
> are shipped. Remote/scaling phases removed to parked-future section below.

## Open question — debug logging in released binaries

*Captured 2026-12-20. Not decided; worth settling before a dist/release path.*

**Question.** Should debug logging be a dev switch, compiled out of released
binaries?

**Current state.** `facade/src/log.h` already has the machinery:
`FACADE_LOG_LEVEL` 0–5 (default 4=debug) is compile-time, and the chatty
channels (`FACADE_LOG_IPC`, `FACADE_LOG_OPS`) are compiled out by default.
So "compiled out" is available — the open question is what a *release*
should ship.

**Recommendation.** Not fully compiled out — just turned down. Ship release
at `FACADE_LOG_LEVEL=3` (error/warn/info), not level 0. Spawn, HELLO,
TAKE/RELEASE, reload are the `debug_logs.md` story ("what is this process
doing right now"); a broker you cannot diagnose in the field is worse than
a few extra bytes. Debug/trace can stay compiled-in but off at ship, or go
away in a truly size-constrained build.

**Tradeoff.** A little deniability about internals in a hostile log file
vs. never being able to debug a customer's box without shipping a special
binary. Keep the former.

**If we pick this up:** add `-DFACADE_LOG_LEVEL=3` to the release/dist path
(`tools/update.sh`, `tools/deploy.sh`) — and decide whether operators get a
runtime override (env var) so they can flip it without a rebuild.

## Open question — Blueprint editing (lint → editors → LSP)

*Captured 2026-12-20. Not decided. Audience question at the bottom.*

**Question.** How should Blueprint (`.face`) authoring get diagnostics and
editor support — a CLI every editor can already eat, or an LSP?

**Current state.** `squiz --lint` runs the blueprint linter in-process and
prints `PARSE ERROR|VALIDATE ERROR|WARN line:col: msg`, exiting non-zero if
anything remains. The linter is the existing L0/L1/L3–L6 set
(`facade/src/broker/parse/lint.c`); L2 (many children) was removed —
dense GUIs are a style choice. `squiz --stats` reports density
(widgets/props/windows/depth + busiest container) without gating.

| Rule | What it catches |
|------|-----------------|
| L0 | `=` signs in source (JSON/key=value thinking) |
| L1 | Deep nesting (depth > 8) |
| L3 | Interactive widget without tooltip |
| L4 | Image without alt_text |
| L5 | `@key` reference with no matching `Translate[]` |
| L6 | `Translate[]` keys never referenced |

**Three tracks, cheapest first.**

1. **Syntax files** (Vim/Emacs/VS Code) for `.face` — highlighting for
   widgets, properties, `@key`, `Translate[]`. Near-zero maintenance,
   pays for itself the first time someone opens a blueprint.
2. **CLI contract + `facade-lint` wrapper** — stable one-line
   `path:line:col: message` output. Neovim (efm/nvim-lint), Emacs
   (errorformat), VS Code (task + problem matcher) all consume this
   today. Also the parser front-end any LSP needs anyway; makes
   CI/pre-commit work before anyone writes a plugin.
3. **LSP** — live squiggles while typing, completion of widget/property
   names from the spec catalog, go-to-def / find-references on
   `@key` ↔ `Translate[]` (L5/L6 is exactly that problem).

**Recommendation.** Ship (1) and (2) first. An LSP is the right endgame
for a DSL people edit daily, but only after the CLI output contract is
stable — otherwise the server and the CI tool disagree.

**Tradeoff.** CLI gets every editor half-decent on save in a day; LSP is
real authoring UX at the cost of owning a long-lived process and a
protocol. Syntax files are free.

**Open question.** Who is this for — a team that lives in `.face` files,
or occasional edits? That decides whether the LSP is worth building at all.

**If we pick this up:**
- Freeze a `facade-lint` diagnostic contract (one message per line,
  `line:col`, severity prefix) and note it in `doc/squiz.md`.
- Syntax files live under `tools/editors/` (or `bindings/editors/`);
  one source of truth for widget/property names = the spec catalog.
- LSP only after a named consumer; reuse the existing parse/validate/lint
  entry points — no second grammar.

## Open question — signal handler table (BIND_MAX_SIGNALS)

*Captured 2026-12-27. Not decided; cap raised 64→512 as a stopgap.*

**Question.** What is the long-term design for named signal handlers in
`facade_bind` — keep a fixed array, or replace it with something that
cannot silently drop registrations?

**Current state.** `bind_internal.h` has `signals[BIND_MAX_SIGNALS]`
(was 64, now 512). Registration past the cap returns `FACADE_BIND_ERR_NOMEM`
and now `log_warn`s; before that it failed silently. Lookup is a linear
`strcmp` over the table. groucho registers ~86 names, facade-acme ~80 —
both overflowed 64 and lost whole UI sections (Network/Log tabs, i18n
buttons) with no error at the call site (return values are ignored).

**Stopgap (shipped).** Cap → 512 + `log_warn` on overflow. Enough for
every app in-tree today; does not fix the class of bug.

**Candidates for the real fix.**
1. **Catch-all** — `facade_bind_on_signal_all(fn)` mirroring `on_var_all`.
   One handler for the common case; named entries only where an app wants
   a different callback. Removes the capacity cliff for apps like groucho
   that funnel everything through one `on_signal`.
2. **Dynamic list** — heap-grown `signals[]`. No artificial cap; loses the
   static-size simplicity of `facade_bind`.
3. **Keep fixed array, raise + check returns** — cheapest; still a cliff,
   still requires every call site to care about `NOMEM`.

**Recommendation.** (1) catch-all first — matches how every large app
already writes one `on_signal` switch. Keep named slots for the rare
multi-callback case. Cap can then drop back to something small.

**Tradeoff.** Catch-all means unknown/typo'd signal names are handled
(or ignored) instead of `log_warn`'d as unregistered — slightly less
lint-like. Named-only tables make every blueprint signal explicit but
scale poorly past ~64 buttons.

**If we pick this up:** design in `facade/src/bind/plan.md`, implement
`facade_bind_on_signal_all`, migrate groucho/acme as the reference apps,
then decide whether the fixed named table stays or goes.

## Shipped (do not re-plan)

- Session/surface data model split (`facade_surface_t`, `surfaces[]`, `surface_find`)
- Multiple surfaces per session (multi-window, REGISTER repeatable)
- Thread-safe bind library (send_lock / recv_lock, concurrency.md contracts)
- QUIC transport + PSK auth (broker peers, deny-by-default)
- Hot reload (var cache, face swap, MSG_RECONNECT path)
- Crash recovery (FACE_DISCONNECT → auto-restart, kill_deadline)
- Surface lifecycle SM (`lifecycle/surface_sm.c`, three-body close protocol)
- Stylesheet hot reload (mtime watch → CMD_CONFIG push)
- Switch Face (CMD_SWITCH_FACE, per-surface face_swap)
- Groucho "Switch Face" button
- Golden wire-trace test (Stage 5 of wire rethink)
- All 13 test suites green

## What's next — local work, post-demo

These are things a named consumer needs or obvious gaps that block daily use.
No remote/scaling work here — that's parked-future below.

### i18n / Translate design (open questions)

Still unresolved from the original plan:

- **Inline vs DB priority:** Blueprint `Translate[@key("value")]` defines local
  strings. DB `i18n` table holds cross-language translations. Current fix:
  TransMap first, DB fallback. Is this right? What if a DB entry shadows a
  blueprint @key?
- **Should Translate blocks exist?** They're really "inline string constants" —
  not translation in the i18n sense. A `[strings]` section or
  `define(@name, "value")` might be clearer.
- **When does the translate pass run?** Currently between validate and emit.
  Should it run before validate (so @key refs don't fail validation)? Or after
  emit (translate the wire)?
- **App-scoped vs global:** DB translations are scoped by app identity.
  Blueprint translations are inherently local. Should `i18n_lookup()` ever
  consult blueprint TransMaps across apps?
- **Local .i18n files:** Apps ship `en.i18n` files imported to DB via
  `i18n.sh`. Fonzie's keys match its Translate block keys — duplication?
  Should apps read `.i18n` files directly instead of requiring DB import?
- **Cleanup:** After Translate block is resolved, WIDGET_TRANSLATE nodes should
  be stripped from the tree before emit. Currently the emitter skips them but
  they still occupy memory in the props array.

## Traffic throttle policy (groucho-configurable)

facaded should rate-limit var updates and message sizes per-app.
Policy table in DB: max_var_updates/sec, max_payload_bytes, burst_limit.
Groucho admin UI to configure per-app. Prevents any single app from
flooding the IPC pipe (especially over ssh -X where X11 compounds it).
Fonzie's 128/type cap is the first instance of this pattern.


### Groucho / admin gaps

- [x] Groucho App Config tab: per-app font — language/fallback **rejected** (language is per-user pack chain; see `lang_plan.md`)
- [ ] Groucho cleanup: uninstall button, orphan detection
- [ ] Multi-client test (two apps sharing one FACE)
- [ ] Disconnect/cleanup tests

### Font assignment (see `fonts.md`)

- [ ] NULL-PK normalization in `store_font_set`
- [ ] CMD_SET_FONT scope fields (face/theme/app in wire payload)
- [ ] Wire `store_font_get` into stylesheet build (resolution read path)
- [ ] libfacade_font: scan, fallback, load/cache, preview
- [ ] fonzie Fonts tab

### Capabilities registration (see `capabilities.md`)

- [ ] Wire format for year + bitmap at face registration time
- [ ] Broker stores to existing DB BLOB columns
- [ ] Spec pipeline: propagate "introduced in" year to widget/prop metadata

## Parked future — remote / scaling / Committee

These phases from the original plan have no named consumer today. They are
remote-multi-machine work that waits for a real deployment need or Committee
decision. Listed here so the ideas aren't lost, not as a build order.

| Phase | Goal | Blocked by |
|-------|------|-----------|
| Static services | Broker serves blueprints directly, no app process | Named consumer |
| Light services | One app process, many users/surfaces | Thread safety (done) + named consumer |
| URI parser + service registry | `face://user@host:port/service` works | Named consumer |
| Cached blueprints + overrides | Fast reconnects, user style control | URI parser |
| Access control | Per-service allow/deny, groucho panel | URI parser |
| Connection migration | QUIC survives WiFi→4G (picoquic handles it) | Testing infrastructure |
| SSH transport | `ssh://` tunnels through firewalls/bastions | Named consumer |
| Relay + fallbacks | Firewall traversal, WebSocket for UDP-blocked | Dexterity (parked) |
| Production security | mTLS, cert management, audit logging | Named consumer |

### Future transport candidates

- [ ] WebSocket (`ws://`, `wss://`) — NNG has it, browser faces
- [ ] VSOCK (`vsock://`) — VM ↔ host, no network stack

See `../doc/network.md` for the full decision framework.

## Possibility worth exploring — secure remote HMI layer (SCADA-shaped)

*Captured 2026-12-20 from a committee discussion. Not a commitment and not
a build order — a shape that keeps coming back. Do not treat as a SCADA
product claim.*

**Question.** Could Facade be the *only* link across an air-gap-ish
boundary, so outside operators get control & monitoring access without a
VPN/RDP foothold into the OT network?

**Assumptions we used to answer it.**
- The committee designs and ships a real security & auth system
  (per-operator, per-surface, per-signal; capability tokens; peer
  identity beyond PSK).
- Internal industrial monitoring stays inside its private network.
- The main danger is the remote-access path itself: operators outside
  needing access, and therefore letting bad guys in.

**Why the shape fits.**
- One narrow HMI wire crosses the boundary (broker↔broker peer:
  `quic://` + PSK, or QUIC inside `ssh -L`), not a general-purpose shell.
  `[peers] share` is the allowlist of what appears outside.
- Outbound-only dial from the OT side — the industrial net never accepts
  inbound connections.
- Faces run *outside* as dumb renderers; apps/logic stay inside. A
  compromised operator laptop gets "these screens, these inputs", not a
  foothold on the HMI station.
- Named surfaces (`title`, FACE_SESSIONS) make "which picture was this
  operator on" auditable.

**Non-negotiable.** Treat the face as hostile input. Wire arrival is not
permission — every inbound signal / var write is validated and authorized
*inside* the app. Authz is the control gate; presentation is not.

**What it is not.** Not a SCADA replacement: no scan engine, tag database,
alarm/shelve/ack, historian, hot-standby, deterministic update rates, or
safety interlocks. Those stay inside the private net behind a
BIND-speaking gateway app that maps selected points to vars/signals at UI
rates.

**Tradeoff.** UI-rate data and a single chokepoint — excellent for remote
control & monitoring access, not for telemetry at scan rates, not a
substitute for fail-safe logic. Fail-safe on peer-loss lives inside the
apps, never in the face.

**If we ever pick this up, the real work is:**
- Fill `face_action_allowed` (B1/B2) — one committee-owned policy, not
  scattered checks. See the A/B taxonomy notes.
- Capability tokens across the peer (see `capabilities.md`).
- Peer identity beyond PSK — this is the "great auth" piece.
- A reference gateway app: SCADA points → Facade vars/signals, with
  inbound command validation and audit.
- A written fail-safe contract for peer-loss.
