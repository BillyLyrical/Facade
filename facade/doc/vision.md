# Facade Vision

> User Freedom. System Integrity. Creative Control.
>
> "The worst a GUI can be is BIG."

This isn't just a joke — it's a covenant. In Facade, GUI descriptors are pure,
declarative, and code-free data. They can be slow, ugly, or overly complex —
but they can never be malicious, crash your app, or steal your data. This is
the foundation of everything we build.

## The Three Laws

The gate every new widget, property, and feature must pass. Governance
adjudicates disputes against these (see Ecosystem & Governance).

### A. Is it Non-Turing Complete?

If the devs tries to sneak an `on_update` loop containing scripting logic into
a widget property to calculate a patient's body mass index, you reject it
instantly. *The widget must remain a dumb data mirror. Calculations belong in
the backend.*

### B. Can a Dumb Renderer Draw It Natively?

If the devs propose a widget that requires a complex 3D physics engine built
into the UI toolkit itself, you push it back. *Can a standard toolkit like GTK,
Qt, or a basic graphic canvas render this using standard UI primitives? If no,
rewrite the spec.*

### C. Does it Explode the Network Pipe?

If a dev proposes a widget property that requires broadcasting 4K video frame
pixel arrays over the wire every single millisecond, you flag it. *Facade pipes
are for lean token payloads, streams, and states, not raw multimedia
brute-forcing.*

## Core Principles

- **The user is sovereign.** Your interface is yours to shape, share, and own —
  forever. Edit your GUI in any text editor; version it with Git like your
  code; fork, remix, redistribute freely. Switch renderers without touching the
  app. Crash a renderer? Your work stays safe.

- **Declarative — say what, not how.** Zero business logic in Facade. Strictly
  non-Turing complete: blueprints are inert data — no code, no expressions, no
  side effects. The worst a malicious blueprint can do is be big and ugly. This
  is a security property, not just simplicity: the attack surface of the
  presentation layer is empty by construction.

- **Text > binary.** If it can be a UTF-8 text file, it must be. Users must be
  able to `diff`, `grep`, and `vim` their GUI. Blueprints are `.face` files;
  translations are `.i18n` files; config is INI.

- **Semantic > visual.** Define what a button *is* (`primary-action`), not how
  it looks (`#0000FF`). Renderers interpret intent in their own medium.

- **Fail safe, not fail silent.** A bad GUI file stops the renderer — never
  corrupts app state. A malicious renderer dies alone — never takes the app
  with it.

- **Discrete events only (silent motion).** Continuous interactions — drag
  deltas, scroll offsets, divider repositioning, high-frequency clock ticks —
  are processed locally by the renderer and never cross the wire. The pipe
  carries state changes and completed actions, nothing else. When nobody is
  touching the screen and the backend is idling, the pipe is silent.

- **Debuggability is a right.** If you can't inspect or replay a GUI session,
  we've failed. Logging, capture, and tooling are built in, not add-ons.

- **Unowned space, loud boundaries.** Facade reserves certain spaces and
  declares them unowned: widget/property opcodes under 1,000,000 are reserved
  for future Facade expansion; above that line, and wire commands 0xE0–0xFE,
  developers may play freely — but Facade guarantees no stable portability or
  uniqueness. Groups coordinate their own private values internally. Standard
  Facade components error on unexpected private opcode/command encounters
  rather than guessing, so cross-group collisions are loud, never silent.

- **Faces never see unsupported widget opcodes.** The broker handles fallbacks
  for widgets/properties a face can't render — a face should never receive an
  opcode it doesn't understand from the public catalog. The exception: private
  opcodes (>1,000,000) — if a face receives one it can't handle, it complains
  loudly. (Policy detail lives in `todo/capability_checking.md`.)

- **i18n is the string table.** The translation system doubles as apps' string
  management — devs shouldn't reinvent the wheel for localizable text, key by
  key, forever.

## Architectural Commitments

1. **Layered contract stack.** Every layer has exactly one contract and steps
   aside above it: IPC is a pipe (12 ops), the wire protocol is a 4-byte header
   plus flat commands, blueprints are inert data files, the widget catalog is a
   closed spec pipeline, bindings are two headers, the user home is a directory
   tree. The recurring principle — "X is the contract; everything above it is
   user code" — is the thesis of the whole system.

2. **Interpretation is local.** Faces own presentation: styles, accessibility,
   device adaptation, validation, optimistic updates. The server owns only what
   requires authority: state mutation, identity, policy. Translation (i18n) is
   settled as broker-side — there is no sensible interface for it at the face,
   and none is planned.

3. **The broker is a matchmaker, not a relay.** Setup-time authority — app
   identity via SO_PEERCRED, blueprint resolution, face selection, admin gate —
   then out of the data path. After handoff, app and face talk directly. The
   topology is many-to-many: multiple face processes run simultaneously; each
   face hosts many sessions (apps); each session has many surfaces (windows)
   that come and go — created, destroyed, swapped.

4. **State is push-only and cache-replayed.** Vars flow app→face, signals flow
   face→app; no request/response for state. The bind library's var cache makes
   crash recovery, hot swap, and device migration the same mechanism:
   OK_SURFACE plus replay. This is the system's most load-bearing serendipity.

5. **Simplicity as enforced constraint.** Fixed 4-byte header, flat opcodes with
   jump-table dispatch, scalar-only vars, a closed widget catalog, an LL(1)
   grammar, a single-threaded broker event loop, pure-C libraries, everything
   under `$FACADE_HOME`. The bytestream format has no alignment padding. The
   spec pipeline is the single source of truth: if it's not in the spec, header,
   or tree, it doesn't exist.

6. **Replaceability everywhere.** Faces are plugins; the broker is a reference
   implementation (the protocol is the contract); systemd is optional; admin
   apps are replaceable — groucho is just an app. Language-agnostic by
   construction: the wire format is identical whether the backend is Perl, C,
   Go, Python, or Vala — each language group writes a thin wrapper implementing
   the standard packet structures.

## The Facade Promise

### To Users
> *"Your interface is yours to shape, share, and own — forever."*

- Edit your GUI in any text editor; version it with Git like your code
- Fork, remix, and redistribute it freely
- Switch renderers without touching the app
- Crash a renderer? Your work stays safe

### To Developers
> *"Ship once. Render everywhere. Never debug UI crashes again."*

- Write one `.face` blueprint for all platforms
- Delegate styling to renderers and users
- Isolate UI logic from your core app — Facade is the detached layout plane,
  your app is the headless execution engine
- Zero UI crash reports in your issue tracker

### To Renderers
> *"Innovate freely. Compete on quality, not distribution."*

- Build for GTK, Web, Terminal, VR, Voice, or beyond
- Interpret styles your way — Facade defines semantics, not pixels
- Let users create themes — your renderer, their rules
- Crash safely — facaded will restart you

## What We Reject

### The Monolithic App
> *"Your email client shouldn't bundle its UI like a walled garden."*

In Facade, logic and layout are separate processes. Break the UI — not the app.

### The Opaque Theme
> *"If you need a special tool to edit your UI, it's not yours."*

Facade GUIs are UTF-8 text files — editable with `vim`, `grep`, or Notepad.

### The Forced Update
> *"Your custom layout shouldn't vanish with an app update."*

User GUIs live under `$FACADE_HOME` (`~/.facade/`) — untouched by package
managers and app updates.

### The Remote Code Execution
> *"No JavaScript in your labels. No macros. No surprises."*

GUI descriptors are validated, pure, and safe — always.

## Ecosystem & Governance

### Composability
- GUIs as Lego blocks: mix email, calendar, and music controls in one window
- Renderers as plugins: GTK today, Web tomorrow, Terminal on your server
- Themes as shared culture: `cyberpunk` means something to everyone

### Security Through Isolation
- Process isolation: a renderer crash cannot corrupt the app; the app only
  ever sees typed var/signal data, never GUI code
- Faces are disciplined by design, not just by OS sandboxing: a face connects
  to libfacade-face and little else (dandy being the exception — it talks
  HTTPS). Faces generally don't read random files or make random network
  connections; their world is the widget stream they're given
- facaded as broker: validates sessions, enforces policy from config

### User Agency
- Your machine, your rules: choose renderers, themes, layouts
- Your identity, portable: copy `$FACADE_HOME`, own your UI everywhere
- Your community, empowered: share GUIs like open source

### The Open-Source Trust Model
The ecosystem rejects forced architectural lock-in. Compliance is achieved by
offering reference libraries (bind, face, IPC) and a reference parser that
developers voluntarily implement because they want to prevent Tower-of-Babel
fragmentation. Governance operates as a Benevolent Dictator for Life (BDFL).

### The Keeper of the Spec
The core architect's formal title: **Current Keeper of the Spec** — holding
permanent veto power over all official extensions. Deep technical disputes are
adjudicated against the Three Laws above.

(The Chairman role of the Facade Central Committee is vacant — the Keeper is
too busy to hold it, and no other trusted party has stepped forward. Expansion
Pack negotiation via WIGs proceeds without a standing chairman for now.)

Because Facade is never Turing complete, new widgets must be defined in the
spec and hardcoded — a deliberate feature, not a limitation. A mature Facade
catalog may reach into the thousands of widgets; that is seen as a good thing.

New widgets ship as **yearly Expansion Packs**, negotiated by the Facade
Central Committee, so capabilities are explained and understood together and
vendors can prioritise their efforts. To scale into specialized industries
without bloating the core spec or overwhelming the Keeper:

- Development is distributed into decentralized **Widget Interest Groups
  (WIGs)** — domain experts forming working circles around explicit industries
  (Audio, Games, Smartphone, Rich Text, Industrial Control, Medical, Finance)
- WIG panels negotiate their own specialized property sets, then submit formal
  specifications and example code to the Keeper of the Spec for structural
  review and inclusion in the global registry

## The World With Facade *(aspirational)*

- On your laptop: a GTK app with your custom `wood-velvet` theme
- On your phone: the same app, rendered in Web with `material-dark`
- On your server: terminal UI for SSH, same layout, text-only
- In your classroom: students learn UI by editing `.face` files — no frameworks
- In your workshop: voice-controlled tools with a Facade Voice renderer

Roadmap spirit: v1 prove the model (secure, typed, GTK/terminal) → v2 enable
sharing (GUI repos, themes) → v3 go everywhere (WebAssembly, mobile, voice,
AR). But always: *Simple. Safe. User-owned.*

This isn't a toolkit. It's a movement to return creative control to the user.