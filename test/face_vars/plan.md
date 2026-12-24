# test/face_vars — no-blank-vars countdown golden-path gate (T5)

Proves PLAN Phase 4's no-blank-vars / var-replay requirement on the real
golden path: `apps/countdown/countdown` running across `facade-ctl`
`take`/`signal`/`release`, `CMD_SWITCH_FACE` (`veneer` ↔ `flintlock`), and
multi-window blueprint `toggle` reload (`countdown.face` ↔ `countdown2.face`).

## What one run proves

1. **Stopped phase (frozen non-default values — the demo-killer case):**
   `countdown` starts stopped at `100` (`"Ready"`). Through `facade-ctl` it
   ticks down and pauses at a non-default count `N < 100` (`"Paused"`).
   With the timer frozen (no ticks repainting over missing vars):
   - **take → start → stop → release:** respawned `veneer` renders `N` and
     `"Paused"` (the historical *"empty Title after release"* case).
   - **veneer → flintlock → veneer:** both faces receive the frozen `N` and
     `"Paused"`.
2. **Multi-window blueprint reload (`toggle`, still stopped at `N`):**
   - **1-window → 2-window (`countdown2.face`):** registers as one
     multi-window surface; receives frozen `N`, `status="Paused"`, and
     `log="Switched to two-window"`.
   - **2-window veneer → flintlock → veneer:** both faces receive all three
     frozen vars across the two-window surface.
   - **2-window → 1-window (`countdown.face`):** the restored single veneer
     surface still holds frozen `N` and `"Paused"`.
3. **Running phase (live countdown across swaps):**
   - `start` → `release` → `veneer` shows `"Counting..."` and ticking values.
   - `veneer → flintlock` while ticking: `flintlock` receives at least 3 strictly
     decreasing non-blank integer counts and `"Counting..."`.
   - `flintlock → veneer` while ticking: `veneer` resumes seamlessly (`<=`
     flintlock's last value) with strictly decreasing non-blank counts.

Throughout all phases: same session id, same `countdown` pid (never
restarts), and zero blank `on_var` texts on either face.

## Layers

| Piece | Role |
|---|---|
| `test_face_vars.sh` | `DISPLAY` + binary checks; entrypoint for `suck` |
| `test_face_vars.py` | sandbox (`tmp/`), `facade-ctl` driver, `switch_face` driver, value assertions |
| `test/face_swap/switch_face` | shared one-shot `CMD_SWITCH_FACE` admin driver |
| `apps/countdown` | real app under test (staged blueprints in `tmp/apps/countdown/`) |
| `faces/veneer`, `faces/flintlock` | real GUI faces (`on_var` debug parity logs actual widget updates) |

## Evidence sources (pre-logging-migration)

- **`facade-ctl` (`take` / `vars` / `observe` + `tree`):** interactive
  wire-level vars and exact `(surface, node_id) → bind_var` map without
  disturbing live faces (`observe` is read-only).
- **Face `on_var` debug lines:** both `veneer` and `flintlock` emit
  `on_var: surface=%u node=%u label text='%s'` for text/label widget
  updates. The gate records byte offsets into `~/dev/tmp/{veneer,flintlock}-<sid>.log`
  before each transition and archives each slice under `test/face_vars/log/`.
  When the logging migration moves face logs to `stderr`, only the reader
  helper in `test_face_vars.py` changes.

## Run

```sh
~/bin/suck -T 120 ./test/face_vars/test_face_vars.sh
```

Needs a display (`DISPLAY=localhost:11.0`). Opens countdown windows on your
desktop. Logs land in `test/face_vars/log/`.

Also in this dir: `test_bind_defaults` (`make -C test/face_vars test`) —
unit test for Var-default value space (default seeds cache, live wins,
`facade_bind_get_var` origin). See `facade/doc/todo/defaults.md`.

## Gotchas

- `switch_face` HELLOs as `switch-face`; config must carry
  `[prefs] admin = switch-face` (broker is fail-closed on unlisted admins).
- `CMD_SWITCH_FACE` only replaces `RUNNING` surfaces — always wait for all
  expected surfaces (`1` or `2`) to settle `RUNNING` before the next switch.
- `toggle` (`facade_bind_reload`) closes the old surface(s) and registers
  the new blueprint, so any seated `facade-ctl` loses its surface and
  should exit with `quit` rather than `release`.
- Never `pkill -f` in this harness — clean up only our own child PIDs so
  the user's live `facaded` is never touched.
