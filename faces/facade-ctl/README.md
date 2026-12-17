# facade-ctl

Headless **face-seat** inspector/driver: JSON-lines on stdin/stdout for
scripts and LLMs. Not an app; links only `libfacade-face`.

## Build / run

```sh
make -C faces/facade-ctl
make -C faces/facade-ctl install   # → ~/bin/facade-ctl

facade-ctl sessions                # one-shot
# interactive: take / observe / tree / set / signal / release …
```

## Typical flow

1. `take` a session/surface (or `observe` read-only)
2. `tree` / `vars` / `set` / `signal`
3. `release`

Agent usage companion: [`ai-ctl-advice.md`](ai-ctl-advice.md)
Design notes for agents: [`plan.md`](plan.md)

**Rules:** refuse `set`/`signal` when not seated; disconnect ≠ release;
no bind/admin on the default path.
