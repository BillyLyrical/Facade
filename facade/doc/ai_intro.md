# AI Intro to Facade

Concise reference for AI agents working on this codebase.

## What Facade Is

A UI framework: broker daemon (facaded) mediates between apps and faces (renderers).
Apps connect via BIND socket, faces via FACE socket. After handoff, app ↔ face
communicate directly over IPC (NNG PAIR1 polyamorous over UDS).

```
app → bind library → facaded → face library → face (GTK3/Clay/Raylib)
                        ↕
                       DB (sqlite)
```

## Read For What

| File | Tags |
|------|------|
| `tools/about.md` | Tools directory: setup, update, clean, logs, i18n, test, deploy scripts |
| `facade/doc/ipc_flow.md` | IPC protocol, wire format, message types, handoff sequence |
| `facade/doc/quic.md` | QUIC transport: picoquic, transport abstraction, remote faces |
| `facade/doc/hot_reload.md` | Hot reload: var cache, MSG_RECONNECT, face swapping |
| `facade/todo/ssh.md` | SSH transport: tunneling, auth, remote execution |
| `facade/todo/transports.md` | Transport architecture: requirements, candidates, decision framework |
| `facade/todo/proxy.md` | Remote faces: QUIC, relay, handoff, agent delegation |
| `facade/todo/browsing.md` | face:// URI scheme: remote services, caching, overrides |
| `facade/todo/session_model.md` | Session/surface split: multi-window, service modes, scaling |
| `facade/todo/scale.md` | Scale: millions of sessions, protocol decisions, app engines |
| `facade/todo/threadsafe.md` | Thread safety: concurrent bind library design |
| `facade/todo/next.md` | Dev plan: phased implementation order |
| `facade/src/broker/plan.md` | facaded architecture, session lifecycle, config |
| `facade/src/broker/blueprint/plan.md` | Blueprint resolution: identity computation, DB/filesystem pipeline |
| `facade/src/com/plan.md` | IPC transport layer: NNG, QUIC, server/client API |
| `facade/src/bind/plan.md` | Bind protocol, app→facaded messages |
| `facade/src/face/plan.md` | Face protocol, face→facaded messages, var bindings |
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
   callbacks.
4. **Faces** — veneer (GTK3), rapture (Clay/Raylib), dandy (browser). Render widgets,
   send signals back to apps, receive var updates.
5. **squiz** — cut-down facaded for single-app dev. Handles full bind protocol
   for one session. No DB, no config.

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

- **Facaded channel** (facaded↔face): NEW_SURFACE, CLOSE_SURFACE, FACE_HELLO,
  FACE_READY, MSG_FACE_VAR_SET (33), MSG_FACE_SIGNAL_SEND (34)
- **App channel** (app↔face, after handoff): MSG_FACE_VAR (23), MSG_FACE_SIGNAL (22)

**CRITICAL: Apps use opcodes 22/23 on the app channel, NOT 33/34.**
Using 33/34 sends to the facaded channel which the face doesn't dispatch.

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
  bind.h  face.h  log.h  opcodes.h  wire.h

~/.facade/include/facade/           # installed (cp -L — zero symlinks)
~/.facade/lib/pkgconfig/
  facade-bind.pc                    # Version: 2025
  facade-face.pc
```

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
make -C src/broker       # facaded binary
make -C src/squiz        # squiz binary
make -C ../faces/veneer   # veneer (GTK3)
make -C ../faces/rapture  # rapture (Raylib)

# Install C SDK (headers + .pc) into $FACADE_HOME
make -C bindings/c install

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

# Calculator with squiz (simplest demo)
cd facade/
LD_LIBRARY_PATH=facade/lib:facade/lib \
  ./facade/src/squiz/squiz \
    -f faces/rapture/rapture \
    -b tests/calculator/calculator.face \
    -l tests/calculator/calculator \
    -t 10000 -- tests/calculator/calculator.face
```

## Common Gotchas

- **`FACADE_HOME`** defaults to `~/.facade`. Dev mode: `export FACADE_HOME=~/dev/Facade/tmp/.face`
- **`LD_LIBRARY_PATH`** must include `facade/lib` and `~/dev/nng/build`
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
```

## Spec Pipeline (Adding Properties/Widgets)

1. Create `.spec` file in `spec/properties.d/` or `spec/Widgets.d/`
2. `perl tools/make_master_spec.pl` → master + gperf files
3. `perl tools/compile_spec.pl` → `src/facaded/parse/opcodes.h` + `lookups.c`
4. Update `validate.c` schema
5. Implement in faces
6. Update `doc/blueprint.md`

**Opcodes are sequential positive integers, never renumbered.**
