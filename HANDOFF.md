# Facade Handoff — V4 Lifecycle Migration

**Date:** 2025-12-04  
**Scope:** Surface lifecycle & three-body shutdown (V4).  
**Maps:** `facade/src/broker/lifecycle/About.md` (as-built), `facade/doc/states.md` (SM + reasons), this file (status & keep-list).

---

## What is done (Phases 0–8)

| Phase | Status | Where |
|---|---|---|
| 0 Ground truth | Done | `facade/src/broker/lifecycle/About.md` |
| 1 Unified teardown funnel | Done | `lifecycle/teardown.c` |
| 2 SM handlers own effects | Done | `lifecycle/surface_sm.c` |
| 3 Reason codes + wire | Done | `com/wire.h`, `CMD_SURFACE_CLOSED` 0x37 |
| 4 Hide-first + reopen prompt | Done | `CMD_REOPEN_*`, veneer prompt |
| 5 REPLACING cutover | Done | `lifecycle/replace.c` |
| 6 Crash reasons + config | Done | `lifecycle/crash.c`, `[broker]` grace keys |
| 7 Bindings + API cleanup | Done | C/go/perl/python; `on_last_surface` removed |
| 8 Docs sync | Done | `states.md`, `ipc_flow.md`, `writing_*.md`, `hot_reload.md` |
| **Integration tests** | **Done** | `test/lifecycle/` — **20/20 pass** (`make -C test/lifecycle test`) |

### Architecture (as built)

```
facade/src/broker/
  lifecycle/
    surface_sm.c   # table + entry actions (source of truth)
    teardown.c     # die / CLOSING entry effects
    replace.c      # reload / face-swap cutover
    crash.c        # FACE_RESTARTED recovery
    About.md       # as-built map
  session/         # alloc, HELLO, REGISTER (event selection only)
```

`sm_run` commits `previous`/`current` **before** the handler (free-safe).  
`sm_set_state` only in `surface_free` (DEAD slot sentinel).

### Wire (lifecycle)

| Cmd | Role |
|---|---|
| `CMD_CLOSE` | face↔facaded, `u8 reason` |
| `CMD_SURFACE_CLOSED` 0x37 | facaded→app: reason, remaining, Because text |
| `CMD_REOPEN_REQUEST` 0x38 | app→facaded |
| `CMD_PROMPT_REOPEN` 0x39 | facaded→face |
| `CMD_REOPEN_RESULT` 0x3A | face→facaded |
| `CMD_HIDE_SURFACE` 0x3B | facaded→face (reload/swap) |
| `CMD_SURFACE_GONE` 0x34 | destroy order + reason |
| `CMD_OK_SURFACE` | + `u8 reason` |
| `CMD_LAST_SURFACE` 0x33 | deprecated alias |

**Decision:** no rebuild on reopen (`REOPEN_OK` keeps the same tree).

---

## Integration tests (now green)

`test/lifecycle/test_lifecycle.c` + `mock_face.c` — **20/20 pass**:

- **1a** user X → `SURFACE_CLOSED(USER_CLOSED)` → `reopen_surface` → `REOPEN_OK`
- **1b** same + `MOCK_PROMPT=force` → Force Close
- **2** `reload_blueprint` → REPLACING, no `SURFACE_CLOSED`
- **3** app disconnect without QUIT → face teardown (killed after `face_kill_ms`)
- **4** `SIGKILL` mock face → respawn → app survives

Run: `make -C test/lifecycle test`  
Logs: `test/lifecycle/log/`, facaded: `test/lifecycle/tmp/log/facaded.log`.  
Use `~/bin/suck -T 45` — the test logs to a file, so a silence timeout false-fires.

### Bugs fixed to get green (keep these)

| Bug | Fix |
|---|---|
| `on_done` fired twice (parse + dispatch) | Only `dispatch_surface` fires it, after style |
| mock_face never saw test `setenv` (spawned by facaded) | `tmp/mock.env` KEY=VAL; mock_face reloads it in `on_done` (FACE_REUSE) |
| `CMD_RELOAD_BLUEPRINT` admin-only | App-or-admin (V4 plan); other writes stay admin |
| `WAITING_FACE`/`WAITING_READY`/`INIT` rejected `APP_QUIT` | `on_die` added — app disconnect during spawn no longer leaks |
| `kill_deadline` only checked when `poll` had events | Timers run on poll timeout too |
| SIGKILL'd faces stayed zombies | `SIGCHLD=SIG_IGN` + `waitpid` after kill |

---

## Build notes (this machine)

- `config.mk` resolves sibling `../nng`, `../picoquic`, `../clay`, `../raylib`.
- facaded needs `LD_LIBRARY_PATH` including `nng/build` (no rpath on facaded yet).
- Known env gaps: waxeye needs wxWidgets; `compile_spec.pl` still targets pre-reorg paths (checked-in `opcodes.h` / `lookups.c` used as-is).
- Stale paths fixed: `facade/src/facaded/` → `broker/`, `config` → `admin/config`, `opcodes.h` include path.
- Temp files: `/home/clam/tmp/` (not `/tmp/`).

---

## Do not break

- **Never delete `facade/spec/**`** (AGENTS.md).
- Face crash must **not** use `switch_face_type` (swap-only); use `replace_reason = FACE_RESTARTED`.
- `sm_run` order (state before handler) — teardown frees `ctx`.
- Stale face entry must be cleared **before** respawn (`face_handlers.c` comment).
- Silence = accept close (bind default).
- `on_done` once per `NEW_SURFACE` (after style) — do not re-add the `face_tree.c` fire.
- Timers in `facaded_poll` must run even when `poll` times out.

---

## Suggested next steps (priority)

1. Face-crash: confirm `OK_SURFACE` carries `REASON_FACE_RESTARTED` (add assert if bind exposes it).
2. Optional: rpath on `facaded` for `libnng.so.1`.
3. Optional: run `perl tools/make_master_spec.pl && perl tools/compile_spec.pl` after spec edits (home: `facade/spec/`).
4. waxeye build when wxWidgets is present (`on_hide` source is already there).
5. Reason-code accuracy: `APP_DISCONNECT` currently dies as `REASON_APP_QUIT` (event→cause mapping loses the distinction).

---

## File map (quick)

| Path | Role |
|---|---|
| `facade/src/com/wire.h` | opcodes, `REASON_*`, `reason_name()` |
| `facade/src/broker/lifecycle/*` | close / replace / crash / SM |
| `facade/src/bind/bind.h` | `on_surface_closed`, `reopen_surface` |
| `facade/src/face/face.h` | `on_hide`, `on_prompt_reopen`, close helpers |
| `test/lifecycle/` | Scenarios 1–4 harness |
| `facade/doc/states.md` | SM + reason map |
| `facade/doc/ipc_flow.md` | wire tables |
