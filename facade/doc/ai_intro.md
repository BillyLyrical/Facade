# AI Intro to Facade

Concise reference for AI agents working on this codebase.

## What Facade Is

A UI framework: broker daemon (facaded) mediates between apps and faces (renderers).
Apps connect via BIND socket, faces via FACE socket. After handoff, app ↔ face
communicate directly over IPC (NNG PAIR1 polyamorous over UDS).

```
app → bind library → facaded → face library → face (GTK3/FLTK/WebSocket)
                        ↕
                       DB (sqlite)
```

## Read For What

| File | Tags |
|------|------|
| `tools/about.md` | Tools directory: setup, update, clean, logs, i18n, test, deploy scripts |
| `facade/doc/ipc_flow.md` | IPC protocol, wire format, message types, handoff sequence |
| `facade/doc/network.md` | Network/multi-host: topology (broker↔broker), transports (QUIC/SSH), auth scaffold, build plan |
| `facade/doc/demo_peer.md` | Peer demo one-pager: ports, PSK, A/B config, non-claims |
| `facade/doc/hot_reload.md` | Hot reload: var cache, OK_SURFACE reconnect, face swapping |
| `facade/doc/todo/browsing.md` | face:// URI scheme: remote services, caching, overrides |
| `facade/doc/todo/scale.md` | Scale: millions of sessions, protocol decisions, app engines |
| `facade/src/com/plan.md` | IPC transport layer: NNG, QUIC, server/client API, thread safety |
| `facade/doc/todo/next.md` | Dev plan: phased implementation order |
| `facade/src/broker/plan.md` | facaded architecture, session lifecycle, config |
| `facade/src/broker/blueprint/plan.md` | Blueprint resolution: identity computation, DB/filesystem pipeline |
| `facade/src/com/plan.md` | IPC transport layer: NNG, QUIC, server/client API |
| `facade/src/bind/plan.md` | Bind protocol, app→facaded messages |
| `facade/src/face/plan.md` | Face protocol, face→facaded messages, var bindings |
| `facade/doc/facade_ctl.md` | Attach API (take/observe/release), facade-ctl CLI |
| `facade/src/broker/i18n/plan.md` | i18n design: import, pluralization, interpolation, fallback |
| `facade/spec/plan.md` | Spec pipeline: how to add properties/widgets |
| `facade/doc/blueprint.md` | Blueprint format, widget catalog, property table, i18n syntax |
| `facade/doc/blueprint_versioning.md` | Blueprint resolution pipeline, identity scheme, storage layout |
| `facade/doc/parser.md` | Parser internals, AST, emitter |
| `facade/doc/macro.md` | Macro meta-widgets: expansion, registry, DB storage |
| `facade/doc/translation.md` | User guide: writing .i18n translation files |
| `facade/doc/ai_i18n.md` | AI guide: complete i18n key reference and format rules |
| `facade/doc/install.md` | Installation, configuration, directory layout |
| `facade/doc/config.md` | Config file format, sections, CLI flags |
| `facade/sdk/2025/include/facade/` | **Public C SDK** — year-versioned headers third-party code includes |
| `bindings/c/` | C SDK packaging: `.pc` files, `make install`, examples |
| `bindings/plan.md` | Bind API, wire format, how to add language bindings |
| `facade/src/bind/bind.h` | Bind API (source of truth for the SDK symlink) |
| `facade/src/face/face.h` | Face API (source of truth for the SDK symlink) |

## Architecture in 30 Seconds

1. **facaded** — broker. Config at `$FACADE_HOME/config`. DB at `$FACADE_HOME/db/`.
   Listens on BIND socket (apps) and FACE socket (faces). Spawns face processes.
2. **libfacade-bind.so** — app-side library. Connects to facaded, does HELLO→REGISTER,
   receives OK_SURFACE with face URI, connects directly to face.
3. **libfacade-face.so** — face-side library. Connects to facaded, receives
   NEW_SURFACE with widget tree, parses it, fires on_widget/on_prop/on_bind/on_done
   callbacks. Also hosts the attach API: `facade_face_query_sessions` /
   `facade_face_attach` / `facade_face_release` (opcodes 0x28–0x2A).
4. **Faces** — veneer (GTK3), flint (FLTK), dandy (browser). Render widgets,
   send signals back to apps, receive var updates.
5. **squiz** — cut-down facaded for single-app dev. Handles full bind protocol
   for one session. No DB, no config.

## Face Attach API (0x28–0x2A)

Control plane on the FACE socket — discover, take the seat, or observe,
without linking `libfacade-bind`. Full protocol: `facade/doc/facade_ctl.md`.

| Mode | Value | Meaning |
|------|-------|---------|
| `TAKE` | 1 | Replace writer; arm REPLACE; no spawn — caller `FACE_HELLO`s |
| `GIVEN` | 2 | Surface already waiting for this client; hello only |
| `OBSERVE` | 3 | Multi-viewer read-only: tree/lifecycle fan-out, never steals seat |

- **TAKE / GIVEN** become the seat: `attach` → `hello` → `wait_for_tree` →
  drive → `release` (REPLACE spawns previous face).
- **OBSERVE** does not hello/ready. Broker may snapshot `NEW_SURFACE` on
  attach; subsequent tree emits and HIDE/CLOSE fan out to the observer.
  `facade_face_ready` is a no-op while observing. Release detaches only.
  App-direct vars stay seat-only (no live var fan-out to observers yet).
- **`FACE_SESSIONS`** lists sessions + per-surface seat info; works without
  being seat. facade-ctl: `sessions`, `take`, `observe`, `release`, `tree`.
- **One seat per surface.** Observers are a parallel list (max 8). Second
  TAKE while seated → `busy`. Disconnect ≠ release (crash recovery).
- Test: `test/observe/test_observe.sh` (needs live facaded + hello).

## Wire Format

All messages: `[uint8 cmd][uint16 session][uint8 surface][payload...]`
(4-byte header — see `com/wire.h`).

**Surface identity (Topology A):** `surface` is **session-local** (that
session’s window index, u8). There is **no global surface id**. Face
code must key state by `(session, surface)` because one face hosts many
sessions. See `actual_command_flow.md` and `spec/plan.md`.

**After handoff, the 4-byte header is stripped.** Handlers receive payload
starting at byte 4. MSG_FACE_READY has empty payload (session+surface in
header).

## Two Channels Per Connection

- **Bind socket** (app↔facaded): HELLO→OK_HELLO, REGISTER→OK_SURFACE,
  SURFACE_CLOSED, CROSSAPP_*. For peer sessions the broker also accepts
  CMD_FACE_VAR / CMD_FACE_SIGNAL here and forwards them across QUIC.
- **App channel** (app↔face, after handoff): CMD_FACE_VAR (0x23),
  CMD_FACE_SIGNAL (0x22) flow directly — facaded is out of the path.
  Also CMD_CAPTURE_IMAGE from face to app.

Same opcodes on both channels; `bind_recv.c` dispatches them identically
regardless of source. The old MSG_FACE_VAR_SET / MSG_FACE_SIGNAL_SEND
split (decimal 33/34) was eliminated in the flat-command restructure.

## Public API Visibility

Both libs compile with `-fvisibility=hidden`. All public functions use
`FACADE_API` (`__attribute__((visibility("default")))`). If a function is
missing FACADE_API, it compiles but fails at runtime (undefined symbol).

**Never remove `-fvisibility=hidden` from the Makefiles.**
**Never remove FACADE_API from a public function declaration.**

## The C SDK

Third-party apps/faces build against an **installed SDK**, not the facade
tree. Headers live in a year-versioned symlink farm; pkg-config finds them.

```
facade/sdk/2025/include/facade/     # in-repo export tree (symlinks)
  facade-bind.h   # umbrella → bind.h
  facade-face.h   # umbrella → face.h
  bind.h  face.h  log.h  opcodes.h  reverse_opcodes.h  wire.h

~/.facade/include/facade/           # installed (cp -L — zero symlinks)
~/.facade/lib/pkgconfig/
  facade-bind.pc                    # Version: 2025
  facade-face.pc
```

`reverse_opcodes.h` is header-only `widget_name()` / `property_name()` —
formal widget/prop names for apps and tests (dandy, facade-ctl, blueprint
tests). Do not roll local name tables.

**Year policy:** 2025 is pre-demo alpha (not frozen). Freeze for 2026 after
uptake; start 2027 later. See `facade/sdk/plan.md`.

```bash
# Install (also run by tools/setup.sh and tools/update.sh)
make -C bindings/c install

# Build an app or face from anywhere
export PKG_CONFIG_PATH=$HOME/.facade/lib/pkgconfig
cc -o myapp myapp.c $(pkg-config --cflags --libs facade-bind)
cc -o myface myface.c $(pkg-config --cflags --libs facade-face)
```

In-tree consumers (tests, apps, faces) use `config.mk`'s
`FACADE_SDK_INC` instead — add `-I$(FACADE_SDK_INC)` **after** your own
`CFLAGS ?=` line (an early `CFLAGS +=` in config.mk would wipe `-fPIC`).

Always `#include <facade/…>` — never relative paths into `facade/src/`.
The umbrella headers use guards `FACADE_UMBRELLA_*_H` so they don't
collide with the real headers.

**Smoke test:** `tools/test.sh c` builds only via pkg-config (no tree
includes) and proves the installed SDK is self-contained.

## Build & Deploy

```bash
# Quick rebuild + restart (the daily driver)
tools/update.sh

# Or manual build order
cd facade/
make -C src/com          # libipc.a (static, linked into everything)
make -C src/bind         # libfacade-bind.so
make -C src/face         # libfacade-face.so
make -C src/broker       # facaded binary + libfacade-broker.so
make -C src/squiz        # squiz binary
make -C ../faces/veneer   # veneer (GTK3)
make -C ../faces/flint    # flint (FLTK)

# Install C SDK (headers + .pc) into $FACADE_HOME
make -C bindings/c install

# After face/broker rebuilds: refresh $FACADE_HOME/lib (update.sh does this)
# facaded rpath prefers ~/.facade/lib over facade/lib — stale .so wins.
cp facade/lib/libfacade-face.so* facade/lib/libfacade-broker.so* "$FACADE_HOME/lib/"
systemctl --user restart facaded

# Clean everything
tools/clean.sh
```

## Running Tests

```bash
# Run all test suites
tools/test.sh

# Or individually
tools/test.sh parse       # parser tests
tools/test.sh lifecycle   # demo gate (20/20 V4 scenarios)
tools/test.sh c           # installed-SDK pkg-config smoke test
tools/test.sh i18n        # i18n tests
tools/test.sh python      # python bindings
tools/test.sh go          # go bindings

# Multi-viewer OBSERVE (needs facaded + hello running)
test/observe/test_observe.sh

# Calculator with squiz (simplest demo)
cd facade/
LD_LIBRARY_PATH=facade/lib \
  ./facade/src/squiz/squiz \
    -f faces/veneer/veneer \
    -b ../apps/hello/hello.face \
    -l ../apps/hello/hello
```

## Common Gotchas

- **`FACADE_HOME`** defaults to `~/.facade`. Dev mode: `export FACADE_HOME=~/dev/Facade/tmp/.face`
- **`LD_LIBRARY_PATH`** must include `facade/lib` (nng is staged there by `make nng`)
- **SDK includes** — third-party code uses `#include <facade/…>` + pkg-config;
  in-tree uses `-I$(FACADE_SDK_INC)` after your own `CFLAGS ?=`
- **posix_spawn needs absolute paths** — squiz and facaded spawn faces via posix_spawn
- **Blueprint nesting is bracket-based** — `Window[ Box[ ... ] ]`, NOT indentation
- **`onclick()` not `signal()`** — old syntax is gone
- **Var bindings** — `Label[ text(Var[bind("myvar") default("0")]) ]` creates a binding
- **squiz needs `--` args** for logic binary — blueprint path must be absolute
- **facaded drops sessions without face** — if no FACE_HELLO arrives, session is killed
- **send_mode property on Entry** — `"change"` (every keystroke), `"enter"`, `"submit"`
- **Config `[face]` passthrough** — all key=value pairs become raw stylesheet text
- **App identity** — computed from `/proc/{pid}/exe` at HELLO time, format `name=hash[0:8]`. Anti-spoofing: facaded trusts the path, not the app's self-reported name
- **Blueprint resolution** — pipeline: inline text → DB pin → filesystem scan → error. Code in `blueprint/` module, not session.c
- **Stale `~/.facade/lib/*.so`** — facaded loads broker/face from `$FACADE_HOME/lib` first; after `make -C facade/src/{face,broker}` copy the `.so` there (or `tools/update.sh`) and restart, or OBSERVE/attach changes never load
- **OBSERVE ≠ seat** — no FACE_HELLO/READY; `facade_face_ready` no-ops while observing; set/signal still require TAKE
- **Face attach is FACE-only** — never teach bind "attach" (three-body rule)

## Key Processes in a Working Session

```
1. facaded starts, listens on facaded.sock + face.sock
2. App connects to facaded.sock, sends HELLO
   → facaded gets PID via SO_PEERCRED, computes identity (name=hash)
3. App sends REGISTER (blueprint name) → facaded spawns face
   → per-app face from logic_registrations, else default
4. Face connects to face.sock, sends FACE_HELLO (with app server URI)
5. facaded resolves blueprint: bp_resolve(identity, name) → DB/filesystem/inline
6. facaded parses, validates, i18n translates, emits widget tree
7. facaded sends NEW_SURFACE (tree + style) to face
8. facaded sends OK_SURFACE (face URI) to app
9. App connects directly to face's app server
10. App ↔ Face communicate directly — facaded is out of the path

Optional (facade-ctl / agent drive):
  FACE_SESSIONS → FACE_ATTACH(TAKE|OBSERVE) → [TAKE: FACE_HELLO + tree]
  → drive or read tree → FACE_RELEASE
  OBSERVE: tree fan-out only; release does not REPLACE
```

## Spec Pipeline (Adding Properties/Widgets)

1. Create `.spec` file in `facade/spec/properties.d/` or `facade/spec/Widgets.d/`
2. `perl facade/tools/make_master_spec.pl` → master + gperf files
3. `perl facade/tools/compile_spec.pl` → `facade/src/broker/parse/opcodes.h` + `lookups.c`
4. Update `validate.c` schema (`facade/src/broker/parse/validate.c`)
5. Implement in faces
6. Update `facade/doc/blueprint.md`

**Opcodes are sequential positive integers, never renumbered.**
