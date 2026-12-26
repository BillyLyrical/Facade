# facade-ctl — face-seat session inspector / driver

## Purpose

CLI that inspects and drives Facade sessions **as a face** (option B
attach API). Not an app, not bind admin, not facade-acme.

```
app ──tree──► facade-ctl (face) ◄── JSON-lines ── LLM / test / script
     ▲              │
     └── vars/signals ──┘
```

## Files

| File | Role |
|------|------|
| `facade-ctl.c` | Single-file CLI: connect, attach, tree cache, commands |
| `Makefile` | Builds + `install` → `~/bin/facade-ctl` |
| `plan.md` | This file |
| `ai-ctl-advice.md` | LLM/agent usage advice (companion to facade-acme’s advice) |

## Wire / library

- Links **only** `libfacade-face` (no `libfacade-bind`)
- FACE socket default: `unix://$FACADE_HOME/sock/face.sock`
- Attach: `FACE_SESSIONS` 0x28, `FACE_ATTACH` 0x29, `FACE_RELEASE` 0x2A
- Face type on TAKE: `facade-ctl` (override `--face-type`)

## Commands (stdio JSON-lines)

| cmd | Meaning |
|-----|---------|
| `sessions` | FACE_SESSIONS dump |
| `take` `{session, surface?}` | TAKE + FACE_HELLO + wait tree + FACE_READY |
| `observe` `{session, surface?}` | OBSERVE multi-viewer: tree fan-out, no seat |
| `release` | FACE_RELEASE (seat REPLACE or observer detach) |
| `tree` | DFS widget list from on_widget/on_prop/on_bind |
| `vars` / `var` `{name}` | Cached var values |
| `set` `{var, value}` | `facade_face_send_var_*` (seat only) |
| `signal` `{name, payload?}` | Same path as widget onclick (seat only) |
| `screenshot` | unsupported (headless) |
| `wait` `{until, silence_ms, timeout_ms, tail}` | Blocking sink: `why=match\|silence\|deadline` + `event` + `tail[]`. `until`: `{var,eq}` `{signal}` `{surface}` `{next}` `{event_after}` |
| `state` | connected / seated / observing / session / nodes |
| `quit` | clean exit |

One-shot: `facade-ctl sessions`

## Take → drive → release

1. Reconnect bound to target session
2. `facade_face_attach(TAKE, …, "facade-ctl")`
3. `facade_face_hello` stem `facade-ctl` → `$FACADE_HOME/sock/facade-ctl-<sid>-<nonce>.sock`
4. `facade_face_wait_for_tree` → `on_done` sends `FACE_READY`
5. Pump for app reconnect to listen URI
6. `set` / `signal` / `tree`
7. `FACE_RELEASE` → disconnect (broker spawns prev face)

## Observe → tree → release (multi-viewer)

1. Connect (no FACE_HELLO)
2. `facade_face_attach(OBSERVE, …)` — broker adds this handle to the
   surface observer list and may snapshot `NEW_SURFACE`
3. `facade_face_wait_for_tree` — `facade_face_ready` is a no-op while observing
4. `tree` (read-only); `set`/`signal` still refuse (not seated)
5. `FACE_RELEASE` — observer detach only; drive seat unchanged

## Rules (do not regress three-body)

- Arm only via REPLACE; no parallel close/ready protocol
- Disconnect ≠ release; crash respawns current `face_type`
- Refuse set/signal when not seated
- No `--admin` on the default path; no bind link

## Build

```bash
make -C faces/facade-ctl
make -C faces/facade-ctl install   # → ~/bin/facade-ctl
```

Needs `libjansson` (same as facade-acme).
