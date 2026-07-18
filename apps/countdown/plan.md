# Countdown App

Simple countdown timer for facade.

## Files
- `countdown.c` — main logic, connects to facaded, handles start/stop/reset signals
- `countdown.blueprint` — UI: count label, start/stop/reset buttons, status label
- `Makefile` — builds countdown binary, install copies binary + blueprint

## How it works
- Counts down from 10 to 0, one per second
- Start begins/resumes, Stop pauses, Reset goes back to 10
- Blueprint binds `count` and `status` vars to labels
- Buttons send `start`, `stop`, `reset` signals to the logic

## Build
```
make          # compile
make install  # copy to ~/bin/ and ~/.facade/apps/countdown=XXXXX/blueprints/
```
