# facaded — Broker Daemon

## Overview

facaded is the reference broker. Two UDS sockets (BIND + FACE), manages
sessions and surfaces, spawns FACE processes, parses blueprints, routes
messages. Admin apps (groucho) connect via BIND to manage the DB.

Long term this directory produces **two artifacts**: `libfacade-broker.so`
(the mechanism, per [`facade/doc/abi.md`](../../doc/abi.md)) and `facaded`
(the reference broker daemon — mechanism + services/policy). The extraction
plan is at the bottom of this file.

## Architecture

```
  App A ──BIND────────▶ facaded ──FACE──▶ veneer (renders App A)
  App B ──BIND────────▶         ──FACE──▶ veneer (renders App B)
  Admin ──BIND────────▶         ──FACE──▶ veneer (renders Admin)
```

After setup, facaded steps aside — apps talk directly to faces.
One FACE can serve multiple apps (multiple surfaces).

## Session / Surface Model

```
Session (auth boundary)
├── App connection (one socket)
├── Identity, admin flag
├── Surface 1 → face A (window)
├── Surface 2 → face B (window)
└── Surface N
```

Sessions live as long as the app is connected. Surfaces come and go.
App opens a window → surface created. User closes it → surface dies.

## Files

```
facaded/
├── facaded.h          # Types: surface, session, face, API
├── facaded.c          # Main loop, event dispatch, shutdown cleanup
├── main.c             # Entry point, config, signal handling
├── internal.h         # Shared utilities
├── session/           # Session & surface lifecycle
├── admin/             # CMD_* handlers, STATE_* queries
├── spawn.h/c          # FACE process spawning
├── blueprint/         # Blueprint resolution
├── i18n/              # Translation engine
├── parse/             # Blueprint parser + macro expansion
├── store/             # SQLite store
```

## IPC Flow

```
1. App → HELLO → facaded creates session
2. App → REGISTER(bp) → facaded creates surface
3. facaded spawns/reuses FACE
4. FACE → FACE_HELLO → facaded resolves blueprint → sends NEW_SURFACE
5. FACE → FACE_READY → facaded sends OK_SURFACE to app
6. App connects directly to FACE → handshake → done
7. App ↔ FACE communicate directly (facaded steps aside)
```

## Session Lifecycle

```
SURFACE_INIT → SURFACE_WAITING_FACE → SURFACE_WAITING_READY
  → SURFACE_RUNNING → SURFACE_DEAD
```

## Shutdown

`facaded_free()` sends SIGTERM to all face processes before cleanup.
Previously faces were orphaned.

## Key Design Decisions

1. **Session/surface split** — one session, many surfaces. Surfaces live and die independently.
2. **FACE sharing** — one FACE process per type, ref_count tracks usage.
3. **Blueprint pipeline** — resolve → parse → expand_macros → validate → i18n → emit → send.
4. **Admin gate** — config allowlist, not DB. Prevents privilege escalation.
5. **Crash recovery** — FACE crash → auto-respawn → var cache replay.
6. **Hot reload** — CMD_RELOAD_BLUEPRINT re-parses and re-sends trees.
7. **Shutdown cleanup** — SIGTERM all faces on exit.
8. **Flat command dispatch** — jump tables indexed by cmd byte (CMD_COUNT=114). O(1), no nested switch.

---

## Plan: extract `libfacade-broker.so.2025`

**Goal.** Split mechanism from policy so third parties can write brokers
against a standard core (spec says the broker is a *role*; reusing the lib
is encouraged, not required). Contract: [`facade/doc/abi.md`](../../doc/abi.md).

**Consumers in order:** (1) `facaded`, (2) `squiz` — squiz currently
re-implements ~1,100 lines of this mechanism (emit, surface lifecycle,
OK_HELLO/REGISTER/FACE_READY) and becomes the proof of the API before any
third party links it.

### The cut

| Into `libfacade-broker.so.2025` (mechanism) | Stays in `facaded` (services / policy) |
|---|---|
| `session/` — session & surface model, face handlers, face swap, crossapp | `main.c` — CLI, config load, signal handling |
| `lifecycle/` — surface SM, teardown funnel, REPLACING cutover, crash recovery | `store/` — SQLite (identity, blueprints, faces, fonts, i18n) |
| `parse/` — scanner, parser, validate, emitter, macros, translate, lookups | `blueprint/` — filesystem/DB resolution + cache policy |
| bind + face protocol dispatch (command decode, HELLO/REGISTER/OK flow) | `i18n/`, `font/` — host language/font services |
| var cache + replay after face restart | `spawn.c` — which binary to spawn, env, grace timings |
| | `admin/` — command *policy* (config allowlist); wire decode is lib |
| | facaded's poll loop wiring, systemd integration, DB open |

Rule of thumb: **if the spec defines its observable behavior, it's
mechanism; if the host chooses it, it's policy.** `parse/` is unambiguously
mechanism — every broker parses blueprints and emits wire trees.

### Stages (each ends green: `make -C test/lifecycle test` → 20/20)

1. **Header first.** `facade/src/broker/broker.h` — `facade_broker_t`
   opaque handle, callback registrations with `cb_size`, `FACADE_API`,
   contract comments per abi.md §4 (instance-based, single-threaded pump,
   pointer lifetimes). Freeze it *before* moving code; the header is the
   product, the moves are implementation.
2. **Carve the lib.** Makefile gains a `libfacade-broker.so.2025` target
   from session/lifecycle/parse/protocol objects; `facaded` links it and
   keeps only policy objects. `-fvisibility=hidden` stays; nothing exports
   except `facade_broker_*` + `FACADE_API` (gate: `nm -d` surface review).
   facaded behavior must be unchanged — same sockets, same logs, same
   lifecycle suite.
3. **squiz on the lib (consumer #1).** squiz becomes a policy shell:
   blueprint path + face path + logic path in, mechanism out. Delete the
   duplicated emit/SM/handshake code. squiz's flags and behavior unchanged.
4. **Ship it.** SONAME `.so.2025` on **all three** libs (bind, face,
   broker) — the pre-beta baseline from abi.md §3. Install path:
   `facade/lib/` (staged like nng), `update.sh`/`setup.sh` copy
   `libfacade-broker.so*` alongside the others. `nm -D` review per lib.
5. **Later (spec season or after):** HELLO `spec_year`, Go/Python/Perl
   wrappers if a binding ever needs to *host* a broker (not needed for
   third-party C brokers).

### Risks / open questions

- **facaded.c is the hard file** — main loop + dispatch straddles the cut.
  Expected resolution: dispatch tables and message decode go to the lib;
  the poll loop and what-it-does-after-decode stay in facaded. If a
  handler turns out to be 90% mechanism, move it and leave a policy hook.
  *Stage 2 note: dispatch + loop moved into the .so wholesale (same
  code, new home). The policy calls inside it still reach host symbols.*
- **IPC stack embeds in the .so, like bind/face** (stage 2 outcome):
  `libfacade-broker.so.2025` contains `libipc.a` and needs `libnng.so.1`
  as a dynamic dep — the same shape as `libfacade-bind` / `libfacade-face`.
  **QUIC is not linked at this stage** (picoquic statics are not PIC).
  Re-enable path: host links `../com/quic_transport.o` + picoquic libs and
  calls `transport_register()` at startup (see main.c's HAVE_QUIC block) —
  `com/transport.c` no longer hard-references quic ops, which is what
  made the .so embedding possible.
- **Transitional symbol interposition** (stage 2, deleted in stage 3):
  the .so still references `bp_*`, `i18n_*`, `store_*`, `config_*`,
  `admin_handle` — only a host that supplies those (facaded) can link it
  usefully; standalone hosts need `-Wl,--allow-shlib-undefined` and must
  never hit those paths. Stage 3 replaces them with `facade_broker_ops_t`.
  Until then: **no `-fvisibility=hidden`** (facaded policy objects call
  back into mechanism symbols); the `nm -D` gate completes at stage 3.
- **QUIC conditional** (Makefile `HAVE_QUIC`) — host-side, see above.
- **Signal handlers live in `facaded_start`** (SIGINT/SIGTERM/SIGCHLD) —
  process policy leaking into the lib; stage 3 should move them to main.
- **QUIC listener startup reads `m->config`** inside `facaded_start` —
  policy in mechanism; when QUIC re-enables, move that block to main.c
  (the `transport_register` seam is the hook).
- **Do not expand scope** — no API polish, no new features during
  extraction. Moves and seams only.

### Stage 2 status — DONE

`libfacade-broker.so.2025` builds (SONAME set, dev symlink in `facade/lib/`);
facaded links it; `make -C test/lifecycle test` → 20/20; `facade_broker_*`
smoke-tested (create/start/poll/stop/free, `spec_year=2025`). Tools install
the .so (`update.sh`, `setup.sh` glob, `deploy.sh`).

### Definition of done

- [x] `broker.h` written and frozen per abi.md §4
- [x] `libfacade-broker.so.2025` builds; facaded links it; behavior identical
- [x] `make -C test/lifecycle test` → 20/20 after every stage
- [ ] squiz rebuilt on the lib; duplicated mechanism deleted *(stage 3)*
- [ ] `nm -D` shows only `facade_broker_*` on the lib *(stage 3 — blocked on ops hooks)*
- [ ] SONAME `.so.2025` on bind, face, broker; `facade/lib` + tools install all three *(stage 4)*
- [ ] This plan.md's Files section updated to match the final layout
