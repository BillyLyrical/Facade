# Facade: Declarative UIs over IPC

Facade is a UI framework in C99 where **apps declare** their interface and **faces render** it — decoupled over IPC. Swap a GTK3 window for a Raylib canvas or a WebSocket viewer without touching app code. Blueprint, stylesheet, and i18n hot-reload while the app keeps running.

```
app ──bind──▶ facaded ──face──▶ face (GTK3 / Clay / Raylib / WebSocket)
                  ↕
               DB (sqlite)
        (after handoff: app ◀──▶ face, direct)
```

## Why

- **Apps don't draw.** The app publishes a widget tree; a *face* decides how it looks. Renderers are replaceable.
- **A broker owns lifecycle.** `facaded` resolves, validates, hands off, and survives face crashes — the app stays alive.
- **Hot reload.** Edit blueprint, stylesheet, or translations; the UI updates without restarting the app.
- **One protocol, many transports.** NNG over Unix domain sockets today; QUIC for remote faces next.

## Components

| Piece | What it is |
|-------|------------|
| `facade/src/broker` | `facaded` — broker daemon, sessions, blueprint resolution, DB |
| `facade/src/squiz` | single-app broker for quick demos — no config, no DB |
| `facade/src/bind` | `libfacade-bind` — app-side library (C, with Go/Python/Perl bindings) |
| `faces/veneer` | GTK3 face |
| `faces/rapture` | Clay/Raylib face |
| `faces/dandy` | WebSocket/browser face |
| `apps/` | hello, countdown, groucho, polyglot — example apps |
| `facade/spec/` | source of truth for widgets and properties |

## Quick start

Debian/Ubuntu, from the repo root:

```bash
sudo apt install build-essential pkg-config cmake \
  libsqlite3-dev libssl-dev libgtk-3-dev libcmark-dev
# optional: libjansson-dev (apps/facade-acme), libmagickwand-dev (fonzie)

make nng                    # build the vendored NNG sibling (../nng)
tools/setup.sh              # first time: ~/.facade, config, DB, systemd unit
tools/update.sh             # build everything, install, restart facaded
```

Then run **hello** under **squiz** (full walkthrough with flags explained):
**[LETS_GET_STARTED.md](LETS_GET_STARTED.md)**

```bash
export LD_LIBRARY_PATH="$PWD/facade/lib:../nng/build:$LD_LIBRARY_PATH"

./facade/src/squiz/squiz \
  -f "$PWD/faces/veneer/veneer" \
  -b "$PWD/apps/hello/hello.face" \
  -l "$PWD/apps/hello/hello" \
  -- --blueprint "$PWD/apps/hello/hello.face"
```

A **Hello Facade** window appears; **Greet** updates the label, **Quit** tears down.

## Documentation

| Doc | Contents |
|-----|----------|
| [LETS_GET_STARTED.md](LETS_GET_STARTED.md) | install → build → first window |
| [facade/doc/ai_intro.md](facade/doc/ai_intro.md) | architecture, IPC flow, where to read what |
| [facade/doc/hot_reload.md](facade/doc/hot_reload.md) | hot reload and face swapping |
| [facade/doc/blueprint.md](facade/doc/blueprint.md) | blueprint format, widget catalog, i18n |
| [facade/src/broker/lifecycle/About.md](facade/src/broker/lifecycle/About.md) | lifecycle map (as-built) |
| [facade/doc/states.md](facade/doc/states.md) | surface SM + reasons |
| [tools/about.md](tools/about.md) | setup, update, logs, test scripts |

## Status

Pre-1.0, moving fast. The V4 lifecycle (hide-first teardown, reason codes, `REPLACING` cutover, crash recovery) is in and covered by `make -C test/lifecycle test`. APIs and the wire protocol may still change.

## License

Apache License 2.0 — see [LICENSE](LICENSE) and [NOTICE](NOTICE).
