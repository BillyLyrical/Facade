# Facade: Framework Agnostic Client Application Display Engine

Facade is a declarative GUI over IPC protocol where **Apps declare** their interface and **Faces render** it.

Currently Facade is a demo proof of Concept, the Final Spec (what Widgets we use and Network protocols etc) need to be discussed by a community of devs.  Myplan is that Facade will version by YEAR.  This demo is verion v2025.

Read the documents in `facade/doc/` to understand.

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

Install deps, clone siblings, build, and run — **[INSTALL](INSTALL)** is the single source of truth.

Then walk through the first window (squiz + hello, flags explained): **[LETS_GET_STARTED.md](LETS_GET_STARTED.md)**.

## Documentation

| Doc | Contents |
|-----|----------|
| [INSTALL](INSTALL) | **install and build** (packages, siblings, setup/update, verify) |
| [LETS_GET_STARTED.md](LETS_GET_STARTED.md) | first window walkthrough, identity / blueprints / i18n |
| [facade/doc/ai_intro.md](facade/doc/ai_intro.md) | architecture, IPC flow, where to read what |
| [facade/doc/hot_reload.md](facade/doc/hot_reload.md) | hot reload and face swapping |
| [facade/doc/blueprint.md](facade/doc/blueprint.md) | blueprint format, widget catalog, i18n |
| [facade/src/broker/lifecycle/About.md](facade/src/broker/lifecycle/About.md) | lifecycle map (as-built) |
| [facade/doc/states.md](facade/doc/states.md) | surface SM + reasons |
| [tools/about.md](tools/about.md) | setup, update, logs, test scripts |

## Status

Pre-1.0, because Facade is a **Protocol** it really needs a **Community** to discuss and decide it's **Spec**.



## License

Apache License 2.0 — see [LICENSE](LICENSE) and [NOTICE](NOTICE).
