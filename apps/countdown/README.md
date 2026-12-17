# countdown

Countdown timer demo: 100 → 0, start/stop/reset, optional two-window toggle.

## Build / run

```sh
make -C apps/countdown
make -C apps/countdown install   # ~/bin/countdown + blueprints

countdown    # facaded must be running
```

## Controls

| Button | Signal | Effect |
|--------|--------|--------|
| Start | `start` | begin/resume |
| Stop | `stop` | pause |
| Reset | `reset` | back to 100 |
| Toggle | `toggle` | switch 1↔2 windows via `facade_bind_reload()` |

Vars pushed to the UI: `count`, `status`, `log`.

Two blueprints: `countdown.face` (one window), `countdown2.face` (two windows).

Design notes for agents: [`plan.md`](plan.md)
