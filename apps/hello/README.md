# hello

Minimal Facade app: one window, a label, **Greet** / **Quit**.

Use this as the “how do I start?” example. For the full app lifecycle guide, see [`../plan.md`](../plan.md).

## Build / run

```sh
make -C apps/hello
make -C apps/hello install   # ~/bin/hello + face into ~/.facade/apps/hello/

# facaded must be running
hello
# or with an explicit blueprint:
hello --blueprint /abs/path/to/something.face
```

Logs: `$FACADE_HOME/log/hello.log`

## What you’ll see

A small window: label bound to `message`, **Greet** updates it, **Quit** tears down.

## Signals / vars

| Direction | Name | Role |
|-----------|------|------|
| face → app | `greet` | update message |
| face → app | `quit` | clean shutdown |
| app → face | `message` | label text |

Design notes for agents: [`plan.md`](plan.md)
