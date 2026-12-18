# test/window_surfaces — topology gate: one window = one surface

Proves the settled model (`actual_command_flow.md` Topology A):

1. `countdown2.face` `App[Window … Window …]` fans out to **two surfaces**
   (REGISTER log + app `live=2`).
2. FACE `CMD_CLOSE` on one surface → `SURFACE_CLOSED remaining=1`, sibling
   stays, app alive (the [X] path).
3. Last surface close → `remaining=0`, app exits.

## Files

| Path | Role |
|------|------|
| `test_window_surfaces.sh` | Gate script |
| `face_close.c` / `face_close` | One-shot FACE-side `CMD_CLOSE` driver (not admin close) |

Temp/logs under `tmp/` + `log/` (AGENTS.md). Usage:

    ~/bin/suck -T 60 ./test/window_surfaces/test_window_surfaces.sh
