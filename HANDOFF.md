# Facade-1 Handoff — V4 Lifecycle Migration

**Date:** 2025-12-04  
**Scope:** Apply `V4-NEW_PLAN.md` (surface lifecycle & three-body shutdown) to **Facade-1**.  
**Plans:** `../V4-NEW_PLAN.md` (vision), `../Facade-1-Upgrade.md` (phased migration), this file (debug handoff).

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
| **Integration tests** | **Partial** | `test/lifecycle/` written; **blocked on facaded segfault** |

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

## Active bug (next work)

**facaded SIGSEGV** after `FACE_HELLO` during `resolve_and_send_surface`  
(`session/face_handlers.c` → `session/surface.c`).

Repro (from `test/lifecycle/`):

```bash
# facaded with config default face = mock_face
# app: HELLO + REGISTER("Window[ title(\"H\") Label[ text(\"x\") ] ]")
# → SPAWN mock_face → FACE_HELLO logged → segfault
```

GDB was interrupted mid-run (thread storm from nng). Next:

1. `gdb -ex run -ex bt --args facaded --config test/lifecycle/tmp/config --face test/lifecycle/mock_face`
2. Likely suspects in `resolve_and_send_surface`: `bp_resolve`, `facade_parse`, `i18n_create`, `msg_append` realloc, `msg_send`.
3. After fix: `make -C test/lifecycle test` (Scenarios 1–4).

### Integration tests ready once segfault is fixed

`test/lifecycle/test_lifecycle.c` + `mock_face.c`:

- **1a** user X → `SURFACE_CLOSED(USER_CLOSED)` → `reopen_surface` → `REOPEN_OK`
- **1b** same + `MOCK_PROMPT=force` → Force Close
- **2** `reload_blueprint` → REPLACING, no `SURFACE_CLOSED`
- **3** app disconnect without QUIT → face teardown
- **4** `SIGKILL` mock face → respawn → app survives

Run: `make -C test/lifecycle test`  
Logs: `test/lifecycle/log/`, facaded: `test/lifecycle/tmp/log/facaded.log`.

---

## Build notes (this machine)

- `config.mk` resolves sibling `../nng`, `../picoquic`, `../clay`, `../raylib`.
- facaded needs `LD_LIBRARY_PATH` including `nng/build` (no rpath on facaded yet).
- Known env gaps: waxeye needs wxWidgets; `compile_spec.pl` still targets pre-reorg paths (checked-in `opcodes.h` / `lookups.c` used as-is).
- Stale paths fixed: `facade/src/facaded/` → `broker/`, `config` → `admin/config`, `opcodes.h` include path.

---

## Do not break

- **Never delete `facade/spec/**`** (AGENTS.md).
- Face crash must **not** use `switch_face_type` (swap-only); use `replace_reason = FACE_RESTARTED`.
- `sm_run` order (state before handler) — teardown frees `ctx`.
- Stale face entry must be cleared **before** respawn (`face_handlers.c` comment).
- Silence = accept close (bind default).

---

## Suggested next steps (priority)

1. **Fix `resolve_and_send_surface` segfault** (unblocks all integration tests).
2. Run `make -C test/lifecycle test`; fix scenario failures.
3. Face-crash: confirm `OK_SURFACE` carries `REASON_FACE_RESTARTED` (add assert if bind exposes it).
4. Optional: rpath on `facaded` for `libnng.so.1`.
5. Optional: retarget `compile_spec.pl` to `broker/parse` + `widgets/spec`.
6. waxeye build when wxWidgets is present (`on_hide` source is already there).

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
