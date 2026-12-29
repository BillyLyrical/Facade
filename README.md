# Facade: Framework Agnostic Client Application Display Engine

Facade is a declarative GUI-over-IPC protocol where **Apps declare** their interface and **Faces render** it.

What if you could run the same app on a desktop, a phone, a terminal, a VR headset,
and a smartwatch, without writing a single line of UI code for any of them?

What if the user, not the developer, owned the look and feel of every interface?
What if accessibility, theming, and layout were ecosystem features, not app-by-app battles?

Facade is a declarative GUI protocol that makes this possible.

## HOW IT WORKS

A **Face** is a Facade Renderer, which means it is a wrapper around a GUI Framework,
**any** Gui Framework (currently GTK3, FLTK, HTML, Tk, newt TUI), and linked to libfacade-face.so

You write your app in any language (currently C, Perl, Go, Python) and describe
your interface with a simple Blueprint (.face). No JavaScript, no CSS, no layout math,
no pixel wrangling.

Your program (the **App**) initiates a session with the Facade daemon (**facaded**),
the users policies (the **Broker**) determine which GUI renderer (the **Face**)
and which GUI layout (the **Blueprint**) to use.
The Broker sets up the session and handoffs direct communication back to the App and the face.

The App and Face exchange simple data tokens directly, with zero overhead.
Silent motion (dragging, scrolling, resizing) never crosses the wire. Only final state changes are sent.

The App handles data. The Face handles pixels.

This separation means:
- Your app never thinks about rendering. Ever.
- The user chooses the Face. They own the aesthetic.
- i18n is a string table swap, not a code rewrite.
- Accessibility is built in at the protocol level, not patched on.
- Multi-user collaboration comes free, just connect another Facade.
- Hot-swap renderers at runtime, the app doesn't even notice.
- Blueprints are not turing complete and do not carry code
- You can run any facade blueprint and the worst it can be is BIG

## WHY FACADE?

GUI apps are tangled messes of logic and pixels.
GTK, Qt, Electron, SwiftUI, they all make you think about both.
Facade breaks the tangle. It's a **Protocol** not another widget toolkit.

The layout format is simpler than HTML.
The whole system fits in a few shared libraries with a C API.
No garbage collection. No DOM. No Turing-complete layout language.
Just clean, declarative, fast.

currently Facade is a working protocol with:
- A reference **Broker** (your UI control panel)
- A grammar parser that parses a **Blueprint** and includes i18n
- A network aware transport library
- Facades for GTK, FLTK, HTML, Tk and newt TUI
- A showcase that hot-swaps renderers mid-countdown

### The problem with GUI Frameworks, from an App Devs perspective

Your code base is deeply connected to the GUI Framework you choose,
so you need to choose a GUI Framework that is multi-platform
and will still be updated into the Future.

Using Facade allows your App to display on any and all Facade Faces...
desktop GUI, HTML, terminal TUI, Windows, Linux, BSD, Apple, Android, iOS,
and any new ones, into the far future.  The same way you can still display
HTML written in 1994 on any browser anywhere, forever.

### The problem with GUI Frameworks, from a GUI Devs perspective

Planning a GUI Framwork is fun, but building it is a Big Job,
and getting App Devs to choose your Framework is difficult.

Realistically. very few App Devs are going to bet their project
on your new, unproven and currently unpopular GUI.

With LLM help, creating a Facade Face is an afternoons work.
And then anyone using Facade can use your Face to display their Apps.

## WHAT'S NEXT

Because Facade is a Protocol...
with a collection of defined Widgets, that the Faces implement...
Facade will be versioned by YEAR.

Each YEAR will have an expanded set of Official Facade Widgets.
What actual widgets to include is a Community Negotiation.

This version of Facade is v2025 (beta-demo proof of concept),
i want to recruit gui devs to a committee to decide the spec for v2026.


Read the documents in `facade/doc/` to learn more.

```
app ──bind──▶ facaded ──face──▶ face (GTK3 / FLTK / WebKitGTK)
                  ↕
               DB (sqlite)
        (after handoff: app ◀──▶ face, direct)
```

## FEATURES

- **Apps don't draw.** The app publishes a widget tree; a *face* decides how it looks. Renderers are replaceable.
- **A broker owns lifecycle.** `facaded` resolves, validates, hands off, and survives face crashes — the app stays alive.
- **Hot reload.** Edit blueprint, stylesheet, or translations; the UI updates without restarting the app.
- **One protocol, many transports.** NNG over Unix domain sockets today; QUIC for remote faces.
- **AI Native**, `facade-acme` lets an LLM control the app logic, and `facade-ctl` lets an LLM inspect and run the Face.
- **i18n** and **a11y** are built in from conception.

## Components

| Piece | What it is |
|-------|------------|
| `facade/src/broker` | `facaded` — broker daemon, sessions, blueprint resolution, DB |
| `facade/src/squiz` | single-app broker for quick demos — no config, no DB |
| `facade/src/bind` | `libfacade-bind` — app-side library (C, with Go/Python/Perl bindings) |
| `faces/veneer` | GTK3 face |
| `faces/flintlock` | FLTK face |
| `faces/dandy` | WebKitGTK HTML face |
| `faces/trinket` | Tk face |
| `faces/pewter` | newt TUI face |
| `faces/facade-ctl` | headless JSON-lines seat/observer |
| `apps/` | hello, countdown, demonstrator (self-guided tour), brochure — example apps |
| `facade/spec/` | source of truth for widgets and properties |

## Quick start

Install deps, clone siblings, build, and run — **[INSTALL](INSTALL)** is the single source of truth.

Then walk through the first window (squiz + hello, flags explained): **[LETS_GET_STARTED.md](LETS_GET_STARTED.md)**.

Want the whole story on screen instead? The self-guided tour is
**[`apps/demonstrator/`](apps/demonstrator/)** — one command, real windows,
you click Next. It runs squiz → facaded → faces → i18n → two brokers over
QUIC. Script of record: [`apps/demonstrator/script.md`](apps/demonstrator/script.md).

```bash
apps/demonstrator/run.sh
```

## Documentation

| Doc | Contents |
|-----|----------|
| [INSTALL](INSTALL) | **install and build** (packages, siblings, setup/update, verify) |
| [LETS_GET_STARTED.md](LETS_GET_STARTED.md) | first window walkthrough, identity / blueprints / i18n |
| [apps/demonstrator/script.md](apps/demonstrator/script.md) | **self-guided tour** run-of-show (squiz → facaded → network) |
| [apps/demonstrator/StageC.md](apps/demonstrator/StageC.md) | **two-host remote demo** runbook (app on B, window on A) |
| [facade/doc/demo_peer.md](facade/doc/demo_peer.md) | peer / QUIC LAN one-pager (letters, ports, topology) |
| [facade/doc/ai_intro.md](facade/doc/ai_intro.md) | architecture, IPC flow, where to read what |
| [facade/doc/hot_reload.md](facade/doc/hot_reload.md) | hot reload and face swapping |
| [facade/doc/blueprint.md](facade/doc/blueprint.md) | blueprint format, widget catalog, i18n |
| [facade/src/broker/lifecycle/About.md](facade/src/broker/lifecycle/About.md) | lifecycle map (as-built) |
| [facade/doc/states.md](facade/doc/states.md) | surface SM + reasons |
| [tools/about.md](tools/about.md) | setup, update, logs, test scripts |

## Status

Pre-1.0 (2025-2), because Facade is a **Protocol** it needs a **Community** to discuss and decide it's **Spec**.

Facade v2025 is my initial development tree, and will be undergoing a lot of ABI breaking changes until we can decide upon a formal 2026 spec.  You'll need to rebuild from scratch (make clean) fairly often.


## CONTACT ME

You can begin a Github discussion, with me
or email me on my **temporary** spambait email address...

  <facadeannounce@lyrical . New Zealand>


## License

Apache License 2.0 — see [LICENSE](LICENSE) and [NOTICE](NOTICE).
