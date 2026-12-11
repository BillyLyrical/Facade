# Countdown App

Simple countdown timer for facade.

## Files
- `countdown.c` — policy only: timer, signals, exit-on-last-close, switch UI flag
- `countdown.face` / `countdown2.face` — 1-window / 2-window blueprints
- `Makefile` — builds countdown binary, install copies binary + blueprints

## How it works
- Counts down from 100 to 0, one per second
- Start begins/resumes, Stop pauses, Reset goes back to 100
- Toggle switches 1↔2 window via `facade_bind_reload()`
- Blueprint binds `count`, `status`, `log` vars to labels
- Buttons send `start`, `stop`, `reset`, `toggle` signals

## Bind plumbing (not app policy)
Surface list, `reloading` gate, and `on_surface_ready` live in libfacade-bind.
This app does **not** keep `g_surfaces[]`, `g_dead[]`, or `g_reloading`.

- `on_surface_ready` → clear `g_switching`, `push_display()`
- `on_surface_closed` with `remaining==0` → exit
- `on_face_crashed` while `g_switching` → ignore (mid-toggle)

## Build
```
make          # compile
make install  # copy to ~/bin/ and ~/.facade/apps/countdown/
```
