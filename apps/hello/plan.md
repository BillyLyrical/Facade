# hello — Minimal Facade App

## What is this?

The smallest useful Facade app: one window, a label, Greet / Quit.
Reference for “how do I start?” — see also `apps/plan.md`.

## Files

```
apps/hello/
  plan.md
  main.c       # connect → hello → register → poll → disconnect
  hello.face   # Window + Label bound to "message" + two buttons
  Makefile
```

## Flow

1. `facade_bind_connect` → `facade_bind_hello("hello", 0)`
2. Register blueprint text from `$FACADE_HOME/apps/hello/hello.face`
   (or `--blueprint /path/to/file.face`)
3. On surface ready, push `message` var
4. `greet` signal → update message, push var
5. `quit` or last `SURFACE_CLOSED(remaining=0)` → exit loop, disconnect

## Build / run

```sh
make -C apps/hello
make -C apps/hello install   # ~/bin/hello + ~/.facade/apps/hello/hello.face

# facaded must be running (tools/update.sh or systemctl --user start facaded)
hello
# or
hello --blueprint /abs/path/to/something.face
```

Logs: `$FACADE_HOME/log/hello.log`

## Signals / vars

| Direction | Name | Role |
|-----------|------|------|
| face → app | `greet` | bump counter, update label |
| face → app | `quit` | clean shutdown |
| app → face | `message` | label text |
