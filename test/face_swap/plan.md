# test/face_swap — veneer ↔ flintlock swap gate (+ dandy smoke)

Proves PLAN Phase 3's local line: swapping a live surface between two
renderer faces works end-to-end. This is the wire path visage's *Try*
button drives (`CMD_SWITCH_FACE` admin → broker REPLACE → new face
`FACE_READY`). The demo's visage beat leans on this being true.

## What one run shows

acme holds a session on veneer; then, via `CMD_SWITCH_FACE`:

1. veneer → **flintlock**   — session shows `flintlock`, `RUNNING`
2. flintlock → **veneer**   — back to `veneer`, `RUNNING`
3. veneer → **dandy**   — smoke: `dandy`, `RUNNING` (process alive — no HTTP port)
4. dandy → **veneer**   — home on the default face

After every step: same session id, acme still alive (the app never
restarts — swap is purely a face-side REPLACE).

## Layers (kept apart on purpose)

| Piece | Role | Knows nothing about |
|---|---|---|
| `switch_face.c` | wire send: HELLO admin → `CMD_SWITCH_FACE`, reports send status | test logic, expectations |
| `test_face_swap.sh` | sandbox + value asserts over `facade-ctl sessions` output | wire protocol |
| acme + `hello.face` | the app riding under the swap (static load, no state claims) | faces, swapping |

The effect (face actually swapped) is asserted from `sessions` values,
not from the driver's send status — send success only proves the wire.

## Pairing to keep in sync

- driver HELLOs as `switch-face` ↔ gate config `[prefs] admin = switch-face`
  (broker is fail-closed: unlisted admin names are demoted and the swap
  silently does nothing — if swaps time out, check this first).
- faces DB rows must name the same ids the swap targets (`veneer`,
  `flintlock`, `dandy`) or REPLACE can't find a path.

## Gotcha: switch only lands on RUNNING

`session_switch_face` ignores surfaces mid-REPLACING. The script always
waits for `RUNNING` before issuing the next switch.

## Run

```sh
make -C test/face_swap
~/bin/suck -T 90 ./test/face_swap/test_face_swap.sh
```

Needs a display (veneer/flintlock are GUI faces). Opens windows on your
desktop. Logs land in `test/face_swap/log/` — that directory is the
recorded run.

## Out of scope (deliberately)

- Swap over QUIC — separate PLAN line, not demo-blocking.
- No-blank-vars / countdown keeps counting — proven separately in
  `test/face_vars/` (T5, 65/65).
- The human clicking *Try* in visage — rehearsal eyes, not gate work.
