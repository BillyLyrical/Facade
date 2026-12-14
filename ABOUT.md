# Facade

Facade is a UI framework in C99. Apps declare interface as blueprint trees; a broker daemon (`facaded`) resolves, validates, and emits those trees to viewer processes (faces). After handoff the app talks to the face directly. Bindings ship for C, Go, Perl, and Python. Faces currently include GTK3 (veneer), Clay/Raylib (rapture), and a WebSocket viewer (dandy).

The tree is on the V4 lifecycle: one teardown funnel, reason codes on every close, hide-first then destroy, REPLACING cutover for reload and face swap, and crash recovery that keeps the app alive. `test/lifecycle` covers those paths and is green. Specs under `facade/spec/` are the source of truth for widgets and properties.


## Facade's Principles

- the user is Sovereign
- strictly non-Turing complete declarative gui
- send discrete events only


## FACADES CORE PHILOSOPHY & SYSTEM LAWS

### 1. Architectural Vision

Facade is a zero-logic, low-overhead, platform-agnostic user interface layout protocol. It splits application development into a completely detached, headless execution engine (The App) and a purely visual painting plane (The Face).

### 2. The Non-Turing Complete Mandate

User interface layouts defined in `.face` files are entirely declarative, text-tokenized data blueprints. The layout infrastructure calculates nothing; it only mirrors external state. Inline scripting languages, logic evaluations, and runtime calculation loops are strictly forbidden within layout files.

### 3. The Localized Bandwidth Rule

The communication bridge must remain silent during local, high-frequency graphical events. Calculations for fluid interface manipulations — including mouse-drag deltas, window scrolling offsets, visual divider repositioning, and high-frequency clock ticks — must be processed entirely within local graphics memory by the View Renderer's native thread loop. Telemetry updates are only transmitted over the network pipe when an explicit state threshold is crossed or an input action is completed.


## THE TECHNICAL OVERVIEW

The Facade architecture is defined by three distinct libraries. This separation of concerns ensures that logic remains agnostic of display, and that the communication layer remains flexible to the demands of the host environment.


### 1. The App 

Applications use language bindings (C, Perl, Go, python...) to bind to `libfacade-bind.so`

libfacade-bind connects to Facades Broker and Faces, maintains application runtime states, and sends and recieves variables and events with the GUI frontend (The Face).

* Sovereignty: The App holds no responsibility for layout calculations or visual geometry.

* Responsibility: The App operates solely to mutate bound application states and respond to discrete, asynchronous event signals.

### 2. The Broker

The Broker uses `libfacade-broker.so` to assign Apps with Faces and generally implement the users policies,

The Broker manages `facaded` the Facade Daemon, which listens on default private socket `~/facade/sock/facaded.sock`

 It serves as the primary system brain, managing user preferences and coordinating the lifecycle of the GUI.  Language Localisation is handled here. It handles initial connection handshakes, selects the appropriate `.face` definition file, and queries local SQLite database matrices to apply user-specific themes, language localisations, and style overrides.

The default Broker is `groucho`, it connects to the users private sqlite db `~/.facade/db/facade.db`and features a local control dashboard for managing global preferences, language  localisations, and App->Face Mapping Tables. This mapping allows users to explicitly route specific layout profiles to designated Surface clients (e.g., routing an engineering dashboard to an OpenGL client, while sending a data-entry layout to a GTK client).

* Bypass Mode: For maximum performance, `facaded` established a direct IPC path between the App and the Face, allowing for bare-metal token blitting after the initial handshake.

* Remote Networking: When operating across separate physical machines, instances of `facaded` coordinate secure handshakes, data compression, and encrypted tunnels transparently.

### 3. The Face

Various GUI toolkits create Facade renderers by binding to libfacade-face.so

The Face can be consider a framework agnostic, dumb display client. It performs zero business logic and zero localisation lookups, acting exclusively as a visual interpreter for the compiled byte stream.

* Execution: Upon receiving a pre-processed, pre-localised, and pre-themed binary token stream from `facaded`, it instantiates the corresponding native UI elements.

* Versatility: The ecosystem supports a wide range of Surface renderers, from standard WIMP (Windows, Icons, Menus, Pointers) GUIs, smartphone displays, and terminal interfaces, to 3D VR contexts. Each Surface is a distinct implementation that transforms the generic token stream into the specific graphics primitives of its host environment.

---

This framework allows the Logic Backend to remain lightweight while providing the flexibility to render interfaces on virtually any display technology without requiring modifications to the core business logic.
