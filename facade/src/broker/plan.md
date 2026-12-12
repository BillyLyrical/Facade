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
broker/                      # this directory
├── broker.h                 # public API (facade_broker_*, ops, FACADE_API)
├── broker.c                 # thin wrappers over facaded_*
├── facaded.h/c               # mechanism types + poll loop (in the .so)
├── internal.h               # shared mechanism utilities
├── main.c                   # facaded host: config, ops wiring, pump
├── session/                 # mechanism: session & surface model
├── lifecycle/               # mechanism: surface SM, teardown, crash
├── parse/                   # mechanism: parser, emitter, macros
├── spawn.c                  # mechanism: face spawn via ops.spawn_face
├── admin/                   # policy: CMD_* via facade_broker_* + store
├── blueprint/               # policy: FS/DB resolution
├── i18n/                    # policy: translation data
└── store/                   # policy: SQLite

lib/                         # shipped SONAME artifacts (abi.md §3)
├── libfacade-bind.so.2025   # + dev symlink .so
├── libfacade-face.so.2025
└── libfacade-broker.so.2025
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
  *Stage 3 done:* policy refs (`bp_*`, `i18n_*`, `store_*`, `config_*`,
  `admin_handle`) are gone from the .so; admin/main use `facade_broker_*`
  only. `-fvisibility=hidden` + `--exclude-libs,libipc.a` + host-side
  `message_host.o`/`log_host.o`/`translate_host.o` keep `nm -D` to
  `facade_broker_*` alone.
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

### Stage 3 status — DONE

Mechanism is ops-only (no `bp_*`/`store_*`/`config_*`/`admin_handle` refs from
the .so). Admin + host support sit on `facade_broker_send` /
`client_is_admin` / `switch_face` / `reload_surface` / `close_surface` /
`declare_vars`; facaded main.c wires `facade_broker_ops_t` and pumps via
`facade_broker_start/poll/stop/free`. squiz is a policy shell on the lib
(664 lines, was 1128) — file paths in, `facade_broker_*` out; lint/CLI
unchanged (`test/squiz` 21/21). Preview uses `libfacade-bind` in-process so
REGISTER still runs the real mechanism. Visibility gate holds:
`nm -D --defined-only libfacade-broker.so.2025 | grep -v facade_broker_`
is empty (`-fvisibility=hidden` + `FACADE_API` + `--exclude-libs,libipc.a`;
host copies `message_host.o` / `log_host.o` / `translate_host.o`). Lifecycle
20/20. Build gotcha: `facaded.h` embeds `broker.h` — objects must depend on
both or an ops-field insert leaves stale offsets (same class as
`clean`/`lifecycle/*.o`).

### Stage 4 status — DONE

All three libs ship SONAME `.so.2025` + dev symlink (`libfacade-*.so →
libfacade-*.so.2025`) in `facade/lib/`. `nm -D` surface: bind exports
`facade_bind_*` only; face exports `facade_face_*` + documented
stylesheet/binding API; broker exports `facade_broker_*` only (embedded
`libipc.a` hidden via `--exclude-libs`). `update.sh` / `setup.sh` /
`deploy.sh` install `libfacade-*.so*` + `libnng.so*` from `facade/lib/`.

### Definition of done

- [x] `broker.h` written and frozen per abi.md §4
- [x] `libfacade-broker.so.2025` builds; facaded links it; behavior identical
- [x] `make -C test/lifecycle test` → 20/20 after every stage
- [x] squiz rebuilt on the lib; duplicated mechanism deleted *(stage 3)*
- [x] `nm -D` shows only `facade_broker_*` on the lib *(stage 3)*
- [x] SONAME `.so.2025` on bind, face, broker; `facade/lib` + tools install all three *(stage 4)*
- [x] This plan.md's Files section updated to match the final layout
