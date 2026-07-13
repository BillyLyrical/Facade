# AI Intro to Masque

Concise reference for AI agents working on this codebase.

## What Masque Is

A UI framework: broker daemon (masqued) mediates between apps and facades (renderers).
Apps connect via BIND socket, facades via FACE socket. After handoff, app ↔ facade
communicate directly over IPC (NNG PAIR1 polyamorous over UDS).

```
app → bind library → masqued → face library → facade (GTK3/Clay/Raylib)
                        ↕
                       DB (sqlite)
```

## Read For What

| File | Tags |
|------|------|
| `tools/about.md` | Tools directory: setup, update, clean, logs, i18n, test, deploy scripts |
| `masque/doc/ipc_flow.md` | IPC protocol, wire format, message types, handoff sequence |
| `masque/doc/quic.md` | QUIC transport: picoquic, transport abstraction, remote facades |
| `masque/doc/hot_reload.md` | Hot reload: var cache, MSG_RECONNECT, facade swapping |
| `masque/todo/ssh.md` | SSH transport: tunneling, auth, remote execution |
| `masque/todo/transports.md` | Transport architecture: requirements, candidates, decision framework |
| `masque/todo/proxy.md` | Remote facades: QUIC, relay, handoff, agent delegation |
| `masque/todo/browsing.md` | masque:// URI scheme: remote services, caching, overrides |
| `masque/todo/session_model.md` | Session/surface split: multi-window, service modes, scaling |
| `masque/todo/scale.md` | Scale: millions of sessions, protocol decisions, app engines |
| `masque/todo/threadsafe.md` | Thread safety: concurrent bind library design |
| `masque/todo/next.md` | Dev plan: phased implementation order |
| `masque/src/masqued/plan.md` | masqued architecture, session lifecycle, config |
| `masque/src/masqued/blueprint/plan.md` | Blueprint resolution: identity computation, DB/filesystem pipeline |
| `masque/src/com/plan.md` | IPC transport layer: NNG, QUIC, server/client API |
| `masque/src/masqued/bind/plan.md` | Bind protocol, app→masqued messages |
| `masque/src/masqued/face/plan.md` | Face protocol, facade→masqued messages, var bindings |
| `masque/src/masqued/i18n/plan.md` | i18n design: import, pluralization, interpolation, fallback |
| `masque/spec/plan.md` | Spec pipeline: how to add properties/widgets |
| `masque/doc/blueprint.md` | Blueprint format, widget catalog, property table, i18n syntax |
| `masque/doc/blueprint_versioning.md` | Blueprint resolution pipeline, identity scheme, storage layout |
| `masque/doc/parser.md` | Parser internals, AST, emitter |
| `masque/doc/macro.md` | Macro meta-widgets: expansion, registry, DB storage |
| `masque/doc/translation.md` | User guide: writing .i18n translation files |
| `masque/doc/ai_i18n.md` | AI guide: complete i18n key reference and format rules |
| `masque/doc/install.md` | Installation, configuration, directory layout |
| `masque/doc/config.md` | Config file format, sections, CLI flags |
| `bindings/c/masque/masque-bind.h` | App-facing C API (public) |
| `bindings/c/masque/masque-face.h` | Facade-facing C API (public) |
| `masque/src/bind/bind.h` | Bind internals (internal, not for apps) |
| `masque/src/face/face.h` | Face internals (internal, not for facades) |

## Architecture in 30 Seconds

1. **masqued** — broker. Config at `$MASQUE_HOME/config`. DB at `$MASQUE_HOME/db/`.
   Listens on BIND socket (apps) and FACE socket (facades). Spawns facade processes.
2. **libmasque-bind.so** — app-side library. Connects to masqued, does HELLO→REGISTER,
   receives OK_SURFACE with facade URI, connects directly to facade.
3. **libmasque-face.so** — facade-side library. Connects to masqued, receives
   NEW_SURFACE with widget tree, parses it, fires on_widget/on_prop/on_bind/on_done
   callbacks.
4. **Facades** — veneer (GTK3), rapture (Clay/Raylib), waxeye. Render widgets,
   send signals back to apps, receive var updates.
5. **squiz** — cut-down masqued for single-app dev. Handles full bind protocol
   for one session. No DB, no config.

## Wire Format

All messages: `[uint8 msg_type][uint16 surface_id][payload...]`

**After handoff, the 3-byte header is stripped.** Handlers receive payload starting
at byte 3. MSG_FACE_READY has empty payload (surface_id only in header).

## Two Channels Per Connection

- **Masqued channel** (masqued↔face): NEW_SURFACE, CLOSE_SURFACE, FACE_HELLO,
  FACE_READY, MSG_FACE_VAR_SET (33), MSG_FACE_SIGNAL_SEND (34)
- **App channel** (app↔face, after handoff): MSG_FACE_VAR (23), MSG_FACE_SIGNAL (22)

**CRITICAL: Apps use opcodes 22/23 on the app channel, NOT 33/34.**
Using 33/34 sends to the masqued channel which the face doesn't dispatch.

## Public API Visibility

Both libs compile with `-fvisibility=hidden`. All public functions use
`MASQUE_API` (`__attribute__((visibility("default")))`). If a function is
missing MASQUE_API, it compiles but fails at runtime (undefined symbol).

**Never remove `-fvisibility=hidden` from the Makefiles.**
**Never remove MASQUE_API from a public function declaration.**

## Build & Deploy

```bash
# Quick rebuild + restart (the daily driver)
tools/update.sh

# Or manual build order
cd masque/
make -C src/com          # libipc.a (static, linked into everything)
make -C src/bind         # libmasque-bind.so
make -C src/face         # libmasque-face.so
make -C src/masqued      # masqued binary
make -C src/squiz        # squiz binary
make -C ../facades/veneer   # veneer (GTK3)
make -C ../facades/rapture  # rapture (Raylib)

# Clean everything
tools/clean.sh
```

## Running Tests

```bash
# Run all test suites
tools/test.sh

# Or individually
tools/test.sh parse       # parser tests
tools/test.sh i18n        # i18n tests
tools/test.sh python      # python bindings
tools/test.sh go          # go bindings

# Calculator with squiz (simplest demo)
cd masque/
LD_LIBRARY_PATH=masque/lib:masque/lib \
  ./masque/src/squiz/squiz \
    -f facades/rapture/rapture \
    -b tests/calculator/calculator.masque \
    -l tests/calculator/calculator \
    -t 10000 -- tests/calculator/calculator.masque
```

## Common Gotchas

- **`MASQUE_HOME`** defaults to `~/.masque`. Dev mode: `export MASQUE_HOME=~/dev/Masque/tmp/.masque`
- **`LD_LIBRARY_PATH`** must include `masque/lib` and `~/dev/nng/build`
- **posix_spawn needs absolute paths** — squiz and masqued spawn facades via posix_spawn
- **Blueprint nesting is bracket-based** — `Window[ Box[ ... ] ]`, NOT indentation
- **`onclick()` not `signal()`** — old syntax is gone
- **Var bindings** — `Label[ text(Var[bind("myvar") default("0")]) ]` creates a binding
- **squiz needs `--` args** for logic binary — blueprint path must be absolute
- **masqued drops sessions without facade** — if no FACE_HELLO arrives, session is killed
- **send_mode property on Entry** — `"change"` (every keystroke), `"enter"`, `"submit"`
- **Config `[facade]` passthrough** — all key=value pairs become raw stylesheet text
- **App identity** — computed from `/proc/{pid}/exe` at HELLO time, format `name=hash[0:8]`. Anti-spoofing: masqued trusts the path, not the app's self-reported name
- **Blueprint resolution** — pipeline: inline text → DB pin → filesystem scan → error. Code in `blueprint/` module, not session.c

## Key Processes in a Working Session

```
1. masqued starts, listens on broker.sock + face.sock
2. App connects to broker.sock, sends HELLO
   → masqued gets PID via SO_PEERCRED, computes identity (name=hash)
3. App sends REGISTER (blueprint name) → masqued spawns facade
   → per-app facade from logic_registrations, else default
4. Facade connects to face.sock, sends FACE_HELLO (with app server URI)
5. masqued resolves blueprint: bp_resolve(identity, name) → DB/filesystem/inline
6. masqued parses, validates, i18n translates, emits widget tree
7. masqued sends NEW_SURFACE (tree + style) to facade
8. masqued sends OK_SURFACE (facade URI) to app
9. App connects directly to facade's app server
10. App ↔ Facade communicate directly — masqued is out of the path
```

## Spec Pipeline (Adding Properties/Widgets)

1. Create `.spec` file in `spec/properties.d/` or `spec/Widgets.d/`
2. `perl tools/make_master_spec.pl` → master + gperf files
3. `perl tools/compile_spec.pl` → `src/masqued/parse/opcodes.h` + `lookups.c`
4. Update `validate.c` schema
5. Implement in facades
6. Update `doc/blueprint.md`

**Opcodes are sequential positive integers, never renumbered.**
