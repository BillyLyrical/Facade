# Remote Facade — Proxy via QUIC

> Status: Proposal — under discussion
> Date: 2026-07-12

## Vision

The user's GUI follows them. Work machine → smartphone on commute → home TV.
App runs in New York, GUI renders in Bombay. A music FX rack controls
synthesisers across multiple locations, passing audio streams like patching
a EuroRack. The user never thinks about where things run.

## The Proxy

masqued is already the broker. The proxy is its remote-aware mode — the
management layer for all cross-machine communication:

| Responsibility | What it does |
|----------------|--------------|
| **Routing** | Which app talks to which facade, across which transport |
| **Policy** | User decides "this app uses this facade on this device" |
| **Auth** | Who's allowed to connect, from where, with what credentials |
| **State transfer** | Var cache replay on reconnect, seamless device migration |
| **Security** | Encryption (QUIC/TLS 1.3), access control, audit logging |
| **Discovery** | Remote facades announce themselves, masqued tracks availability |

The proxy doesn't add intelligence to the wire — it adds intelligence to
the broker. The wire protocol is transport-agnostic. NNG handles QUIC.
The facade is just a renderer. The app is just logic. masqued decides
who talks to whom.

## Architecture Today

```
App (machine A) ←→ UDS ←→ masqued ←→ UDS ←→ Facade (machine A)
```

Everything is local. UDS sockets. Same machine. Same user.

## Architecture with QUIC

```
App (New York)  ←→ QUIC ←→ masqued ←→ QUIC ←→ Facade (Bombay)
```

masqued accepts connections on multiple transports simultaneously:

```
masqued listens:
  unix:///home/user/.masque/sock/masqued.sock   (local apps)
  quic://0.0.0.0:4433                            (remote facades)
```

Local facades still use UDS (fast, zero overhead). Remote facades use QUIC
(encrypted, loss-resilient, fast handshake). The wire protocol is identical
— same MSG_NEW_SURFACE, same MSG_FACE_VAR, same MSG_FACE_SIGNAL. NNG
handles the transport layer. We don't change a thing.

## How It Works

### 1. masqued listens on QUIC

masqued adds a QUIC listener alongside the UDS socket. Config:

```ini
[transport]
listen = unix:///home/user/.masque/sock/masqued.sock
quic_listen = quic://0.0.0.0:4433
```

NNG handles both. The rest of masqued doesn't care — it receives messages
from either transport identically.

### 2. Remote facade connects

A facade on another machine connects via QUIC:

```bash
rapture --connect quic://user@newyork.example.com:4433
```

masqued accepts the connection, treats it like any other FACE_HELLO.
The facade receives MSG_NEW_SURFACE with the blueprint, renders the UI,
sends signals and vars back. The latency is higher than UDS, but QUIC
minimizes it (1-RTT handshake, 0-RTT resumption).

### 3. Remote app connects

An app can also connect remotely:

```bash
myapp --connect quic://user@bombay.example.com:4433
```

masqued accepts the APP_HELLO, registers the blueprint, spawns or reuses
a facade. The app sends signals and vars, receives var updates. The UI
renders wherever the facade is.

### 4. Hot reload across machines

This is where it gets powerful. The user switches from work phone to home TV:

1. User opens groucho on home TV's facade
2. Clicks "switch to this device"
3. groucho sends CMD_SWITCH_FACADE with the TV's facade identity
4. masqued sends MSG_RECONNECT to the app with the TV's QUIC URI
5. App's bind lib swaps face connection (transparent, from hot_reload.md)
6. Var cache replays to new facade
7. UI appears on home TV. App never noticed.

The hot reload mechanism already handles this. QUIC is just another
transport. MSG_RECONNECT carries a URI — `quic://` works the same as
`unix://`.

### 5. Seamless device migration

Automatic version: the facade on each device periodically announces
itself to masqued. When the user's phone detects they've arrived home
(geofence, WiFi SSID, manual trigger), it tells masqued to hand off
to the home TV's facade. MSG_RECONNECT fires. UI migrates. State preserved.

### 6. Session handoff — transfer control to another person or agent

Hot reload isn't just facade swapping. It's session transfer. The app
keeps running, the user changes.

```
Before:  Alice controls session → veneer on Alice's phone
Handoff: MSG_RECONNECT with Bob's facade URI
After:   Bob controls session → veneer on Bob's tablet
```

Alice's phone disconnects. Bob's tablet connects. The app never stops.
Bob sees the same state Alice had. Bob picks up where Alice left off.

The var cache replays to the new person's facade. Signal handlers stay
registered. Bob's signals route to the same app Alice was talking to.

**Use cases**:

| Scenario | What happens |
|----------|-------------|
| Shift handoff | Nurse finishes shift, hands monitoring dashboard to next nurse |
| Pair work | Developer goes home, hands debug session to night-shift colleague |
| Agent delegation | User hands a task to an AI agent, agent controls the UI |
| Customer support | User shares screen with support agent, agent clicks around |
| Presentation takeover | Presenter hands control to audience member |

**The agent story**: An AI agent connects as a facade, controls the app,
does work, then hands back to the user. The user sees the result on their
screen. The agent was a temporary facade — it rendered the UI, interacted
with the app, and disconnected. The app never knew it wasn't a human.

```
User → MSG_RECONNECT → AI Agent facade → works for 5 minutes
     → MSG_RECONNECT → User's facade → user sees results
```

### 7. Agent-to-agent handoff

Same mechanism, richer context. Agents need to know what was happening
and why they're taking over. Humans look at the screen and figure it out.
Agents need handoff notes.

**Var cache** gives state. **Handoff notes** give intent.

**Flow**:

```
Agent A (coding assistant)
  → working on bug fix
  → var cache: file_path="/src/main.c", line=42, status="debugging"
  → hits a wall: "need to check database schema"
  → writes handoff notes: "Bug in main.c:42, need to verify
     DB schema matches expected format"
  → disconnects
  → masqued sends MSG_RECONNECT to Agent B (database specialist)
  → Agent B receives var cache (state) + handoff notes (context)
  → Agent B picks up: checks schema, finds mismatch, fixes it
  → writes handoff notes: "Fixed schema in migration.sql"
  → Agent A reconnects, continues
```

**The chain** — multiple agents pass the baton, each adding notes:

```
A: "Found bug in main.c:42, suspect DB schema mismatch"
B: "Confirmed: migration.sql missing column 'priority'. Fixed."
C: "Verified fix, all tests pass. Ready for user review."
→ User sees: pre-filled review form, tests green, one click to approve
```

The user never saw the intermediate agents. They just see the result —
pre-filled, pre-validated, ready to confirm.

**Booking example**:

```
Agent browsing flights, filling form
  → hits CAPTCHA or needs payment confirmation
  → handoff notes: "Flights found, needs payment confirmation"
  → User's facade reconnects
  → User sees pre-filled booking form, confirms payment
```

**What handoff notes are**: Just a signal —
`masque_bind_send_signal_string(b, "handoff_notes", "text...")`.
The receiving agent reads them in its signal handler. No new protocol,
just a convention: before disconnecting, write what you were doing
and why you're handing off.

**What transfers automatically** (existing mechanisms):

| Piece | Mechanism |
|-------|-----------|
| App state | Var cache replay on MSG_RECONNECT |
| Widget tree | Blueprint cached by masqued, re-sent with NEW_SURFACE |
| Signal handlers | App-side, survive facade swap |
| Task context | Handoff notes signal (new convention) |
| Task history | Chain of previous handoff notes (optional) |

**What doesn't transfer** (doesn't need to):

| Piece | Why not |
|-------|---------|
| Agent memory | Each agent has its own context window |
| Agent model | Different agents may use different LLMs |
| Rendering state | Facades render independently |

The app is the constant. Agents are temporary facades that come and go.
The app keeps running, keeps its state, keeps its signal handlers.
Agents read state (var cache), do work, write state, hand off.

## Security

QUIC has TLS 1.3 mandatory encryption. All remote traffic is encrypted
by default. But encryption isn't authentication — we need to verify
that connecting facades and apps are authorized.

### Authentication options

| Method | Complexity | Security |
|--------|------------|----------|
| Pre-shared key | Low | Medium |
| SSH keys | Medium | High |
| mTLS (mutual TLS) | High | High |
| Token-based | Medium | Medium |

For v1: **pre-shared key** stored in `~/.masque/config`. Both sides
present the key during QUIC handshake. Simple, sufficient for personal use.

```ini
[transport]
quic_listen = quic://0.0.0.0:4433
quic_key = s3cret-k3y-h3re
```

For production: mTLS with per-device certificates. Each facade and app
has a keypair. masqued verifies certificates during handshake.

### Access control

masqued maintains an allowlist of authorized remote connections:

```ini
[remote]
allow = quic://alice@phone:*
allow = quic://bob@office:4433
deny = *
```

Or via groucho: a "Remote Access" panel listing authorized devices.

## Use Cases

### 1. Cross-device GUI

App runs on a server. User accesses the UI from any device:
- Work desktop (rapture, large screen)
- Phone during commute (veneer, small screen)
- Home TV (rapture, big screen, couch distance)

Each facade adapts the same blueprint to its screen. Hot reload
handles the transition. State preserved via var cache.

### 2. Remote development

Developer runs their app on a powerful build machine. Views the UI
on their laptop. Hot reload to test different facades. No local
install needed — just `--connect quic://buildmachine:4433`.

### 3. Hardware manufacturers — every device gets a UI

Synth makers, mixer manufacturers, audio interface designers, industrial
equipment builders — put a masqued app server in the hardware. One
blueprint, every screen. No iOS app, no Android app, no Windows driver
UI, no macOS-only software.

```
┌─────────────────────────────┐
│  Moog Subsequent 37         │
│  ┌───────────┐              │
│  │ masqued   │←── QUIC ───→ User's phone (veneer)
│  │ synth app │←── QUIC ───→ User's laptop (rapture)
│  │ blueprint │←── QUIC ───→ Studio touchscreen (waxeye)
│  └───────────┘              │
│  knobs, oscillators, etc.   │
└─────────────────────────────┘
```

The manufacturer ships hardware with masqued embedded. The synth's
controls are a masque app — oscillators, filters, LFOs, envelope
generators — all exposed as vars and signals. The blueprint describes
the control panel. Users connect from any device.

- **Manufacturer**: writes one blueprint, supports every platform.
  No more "iOS app coming soon" or "Windows driver beta". The hardware
  IS the app. The UI renders on whatever screen the user has.
- **User**: `masque://synth@moog-sub37.local:4433/panel`. Opens on
  phone, laptop, tablet, studio touchscreen. Same controls, same state,
  same experience. Walk from studio to couch, UI follows.
- **Multi-user**: multiple people connect to the same synth. One person
  tweaks filters, another plays keys. Shared screen, source_id on every
  signal.
- **Preset management**: presets are var states. Save a preset = snapshot
  all vars. Load a preset = replay vars. Share presets as var dumps.
  Browse presets from any connected device.
- **Firmware updates**: update the blueprint without replacing hardware.
  New controls appear instantly on all connected facades. Hardware gets
  better over time.

This is the killer app for hardware manufacturers. Every device becomes
network-addressable. Every screen becomes a control surface. Every user
becomes a power user.

### 4. Multi-machine music FX rack

A synthesiser control app runs on a rack computer. The UI renders
on a touchscreen in the studio. Effects process on a separate DSP
machine. Audio streams flow between them. The UI is just a masque
blueprint with sliders and meters — the app handles the audio routing.

```
Touchscreen (veneer) ←→ QUIC ←→ masqued ←→ QUIC ←→ DSP machine
                                    ↑
                                    QUIC
                                    ↓
                              Synth controller
```

masqued brokers signals between all three. The user patches a cable
in the UI, a signal routes through masqued to the DSP, audio flows.

### 5. Home automation

Smart home app runs on a hub. UI renders on wall panels, phones,
tablets. Temperature sensors, door locks, lights — all connected
through masqued. QUIC ensures reliable communication even over WiFi.

### 6. Shared screen — multiple users, one surface

Multiple remote users view and interact with the same surface. masqued
fans out the same widget tree to N facades. User inputs (signals) from
all facades route back to the single app instance.

```
User A (laptop, veneer)    ──→ QUIC ──→ ┌──────────┐
User B (phone, veneer)     ──→ QUIC ──→ │  masqued  │ ←→ App (logic)
User C (desktop, rapture)  ──→ QUIC ──→ └──────────┘
                                        ↑ fan-out: same
                                          widget tree to all
```

Each signal carries a `source_id` so the app knows who clicked what.
The app can:
- Treat all inputs equally (collaborative editing)
- Allow only one active input at a time (presentation mode)
- Restrict certain actions to the owner (admin controls)

Use cases:
- **Pair programming**: two developers, one codebase, shared UI
- **Classroom**: teacher's app, students see and interact on their devices
- **Presentations**: presenter controls, audience sees on their screens
- **Remote support**: helper sees user's screen, can click/interact

### 7. Third-party services

A bookings service runs masqued on a big server. Registers its app
with a blueprint. Users connect via `masque://` URIs. They see the
booking GUI on their screen. No browser, no HTML, no JavaScript. Just
a native-feeling UI rendered by their local facade.

```
Flight company                    User
┌─────────────────┐         ┌──────────────┐
│  masqued        │←─QUIC──→│  masqued     │
│  booking app    │         │  veneer      │
│  10M sessions   │         │  local       │
│  blueprint      │         │  facade      │
└─────────────────┘         └──────────────┘
```

- **Service pays** for the server. **User pays nothing** — they open
  a masque:// link. No app install, no browser, no account creation.
- **Advantage over web**: native rendering. No DOM, no CSS wrestling,
  no JavaScript frameworks. Blueprint describes UI, facade renders it.
  Faster, lighter, more consistent.
- **Advantage over native apps**: no app store. No platform-specific
  builds. No update cycles. Service updates blueprint, every user sees
  the change instantly.

### 8. What else this buys us

**Accessibility by default.** Every masque:// service renders natively
on the user's device. The local facade handles screen readers, high
contrast, font scaling. Web accessibility is a nightmare (ARIA, alt
text, linter plugins). Masque facades enforce accessibility at the
renderer level — the app can't opt out.

**Bandwidth efficiency.** Blueprints are tiny text. Var updates are
small deltas. A var update is 50 bytes. A web page refresh is 2MB.
Masque only sends what changes.

**Real-time by default.** Var updates push instantly via NNG. No
polling, no WebSocket hacks, no Server-Sent Events. It's the native
IPC model.

**Composability.** Apps embed masque:// URIs as links. A dashboard
app shows widgets from multiple remote services on one screen.
Micro-frontends without the web complexity.

**Edge computing.** Run the app on an edge server near the data,
render on the user's device near the user. Processing and UI in
different places, connected by masque.

**IoT.** Sensors and actuators as masque services. A temperature
sensor registers as an app, pushes var updates. A thermostat control
is a facade. masqued brokers between them. No cloud dependency.

**Legacy integration.** Wrap an old system in a masque app. Its GUI
becomes a masque:// URI. Old system runs unchanged, new UI renders
natively. Migration without replacement.

**No vendor lock-in.** No browser vendor, no app store, no platform.
Blueprints are plain text. Facades are open source. Anyone can build
a facade for any platform.

### 9. Distributed service mesh

Service apps provide capabilities. The proxy makes capabilities available
anywhere. Together they compose a distributed service mesh — services on
different machines, different networks, different continents, patched
together like a Eurorack synthesiser.

```
User's laptop                          The world
┌──────────┐                  ┌─────────────────────┐
│ masqued  │←── QUIC ──→│ Synth service (rack hardware)
│          │←── QUIC ──→│ Effects service (DSP machine)
│          │←── QUIC ──→│ Mixer service (console)
│          │←── QUIC ──→│ Recorder service (NAS)
│          │←── QUIC ──→│ File picker (desktop)
│          │←── QUIC ──→│ Notifications (phone)
└──────────┘                  └─────────────────────┘
```

The user patches signals between services in the UI. Synth → effects →
mixer → recorder. Each service runs wherever it makes sense — close to
the hardware, close to the data, close to the user. masqued routes
signals between them transparently.

A dashboard app embeds widgets from 10 remote services on one screen.
Each widget is a `masque://` surface. The dashboard arranges them. The
services run independently. Add a new service, the dashboard picks it up.

**The trifecta**:
- **Service mesh**: capabilities are composable
- **Proxy**: capabilities are anywhere
- **Hot reload**: capabilities follow the user (or transfer to another person/agent)

### 10. The mature vision — when the whole world uses Masque

**The browser dies.** `masque://` replaces `http://`. No more HTML, CSS,
JavaScript frameworks. No more "this website doesn't work on my phone."
Blueprints are universal. Facades adapt to any screen.

**The app store dies.** No more "iOS app coming soon." Services are
`masque://` URIs. Open a link, use the service. No install, no update,
no platform lock-in. Hardware manufacturers ship masqued — the device
IS the app.

**Your UI follows you.** Home → work → phone → car → glasses. Same
service, different screen. Hot reload migrates your view seamlessly.
You never think about devices.

**Agents are first-class facades.** They see what you see. They click
what you would click. Multi-agent teams hand off to each other with
context chains. Three agents do the work. You click one button.

**The concert hall.** 20 musicians, each with a masqued synth. Conductor
has a dashboard showing all 20. Sound engineer has EQ, effects, routing.
A rig crashes — masqued auto-restarts, replays state. Audience never
noticed.

**The hospital.** Patient monitors are masque services. Doctor connects
from home at 3am — `masque://dr.smith@hospital:4433/bed-42`. Sees vitals,
adjusts prescription. Change appears on nurse's dashboard instantly.

**The classroom.** Teacher shares a problem, 30 students work on their
tablets. Teacher sees all 30 screens on a wall. Clicks one — "show me
what you're thinking." That screen appears on the wall. The screen was
never "shared" — it was always a masque surface.

**The kitchen.** Oven is a service. Fridge is a service. Recipe app
queries the fridge, shows what you can make. You tap "preheat" — oven
service gets a signal. Timer counts down. Dinner happens.

**The identity layer.** Your `masque://` URI is your digital identity.
Not a username, not an email. Your masqued instance, your keys, your
data. No login forms. No passwords. No OAuth.

**The death of SaaS.** Open source blueprints replace proprietary UIs.
Your data stays on your machine. No cloud dependency. No vendor lock-in.

**The mesh.** Every phone, every device runs masqued. They discover
each other. They compose. Your phone's camera streams to your laptop
directly — no cloud upload, no cable. The network IS the computer.

## What Doesn't Change

- **Wire protocol**: identical over UDS and QUIC
- **App API**: `masque_bind_*` functions don't change
- **Facade API**: `masque_face_*` functions don't change
- **Blueprint format**: identical
- **Widget set**: identical
- **Hot reload**: already transport-agnostic (MSG_RECONNECT carries a URI)

NNG does the heavy lifting. We just need to configure it.

## Network Boundaries

Real networks are messy. QUIC uses UDP, and some firewalls block UDP entirely.

| Boundary | Problem | Solution |
|----------|---------|----------|
| Corporate firewall | Blocks UDP | QUIC-over-TCP relay, or WebSocket tunnel |
| NAT / CGNAT | UDP port mapping | QUIC connection migration handles rebinding |
| Home dialup | Unreliable, NAT'd | QUIC loss recovery + relay server |
| Container networking | Isolated network namespace | Expose port, or inter-container UDS |
| Air-gapped | No internet | Local UDS only, no proxy |

### Relay fallback

When direct QUIC fails, traffic routes through a relay server that both
sides can reach. The relay doesn't inspect content (encrypted), it just
forwards packets.

```
Direct:    App ──QUIC──→ Facade                 (ideal)
Relay:     App ──QUIC──→ Relay ──QUIC──→ Facade (firewall bypass)
WebSocket: App ──WSS──→ Proxy ──WSS──→ Facade   (corporate proxy)
```

QUIC's connection migration handles network changes (WiFi → 4G) without
reconnect. The connection ID is independent of IP address.

### Every system needs masqued

Every system that has an app needs masqued or a masqued proxy running.
This is the deployment model:

- **Full masqued**: app server, facade, broker — all local
- **Masqued proxy**: no local apps, just routes remote connections
- **Minimal masqued**: facade only, receives UI from remote masqued

The proxy is lightweight — it's just routing and auth. A Raspberry Pi
on a home network can run a masqued proxy that exposes all the household's
services. A cloud VPS can run a masqued proxy that brokers connections
between office and home.

## The masque:// URI Scheme

Like `http://` but for UIs instead of documents. Point a browser or facade
at a `masque://` URI and the service appears on your screen.

```
masque://user@host:port/path/to/service
```

| Component | Meaning |
|-----------|---------|
| `masque://` | Protocol scheme |
| `user` | Authentication identity |
| `host:port` | Masqued instance address |
| `/path/to/service` | App or surface identifier |

### Examples

```
masque://alice@home.example.com:4433/lights
masque://bob@office:4433/dashboard
masque://admin@cloud:4433/music-rack
masque://shared@lab:4433/classroom
```

### How it works

1. User opens `masque://alice@home:4433/lights` on any device
2. Local masqued proxy resolves the URI
3. Connects to the remote masqued at `home:4433` via QUIC
4. Authenticates as `alice` (pre-shared key or mTLS)
5. Requests the `/lights` surface
6. Remote masqued sends NEW_SURFACE with blueprint
7. Local facade renders the UI
8. User interacts — signals route back through the proxy chain

The user doesn't need to know the transport, the auth mechanism, or
the relay topology. `masque://user@host:port/service` is the address.
The proxy handles everything else.

### URI resolution — stateful sessions

Unlike HTTP (stateless), masque is stateful. A URI connects to a running
service, not a page. The service persists beyond any single connection.

```
masque://alice@home:4433/lights
  → connect QUIC to home:4433
  → authenticate as alice
  → request service "lights"
  → masqued: "lights" app already running?
      yes → send MSG_RECONNECT with current state (var cache replay)
      no  → spawn app, wait for REGISTER, send NEW_SURFACE
  → facade renders, var cache syncs
  → alice interacts
```

The app's lifecycle is independent of any facade. Multiple facades can
connect to the same app. The URI opens a window into a living service.

**Session states**:

| State | What happens |
|-------|-------------|
| First connect | App starts, facade gets NEW_SURFACE, initial state |
| Reconnect | App keeps running, facade reconnects, var cache replays |
| Disconnect | Facade goes away, app keeps running. State preserved |
| App crash | Masqued detects, notifies facade. Can auto-restart |

The URI doesn't "load" anything. It connects to a running service.
The service was started by someone (alice, admin, boot script).
The URI is just a connection string.

### URI in blueprints

Apps can embed `masque://` URIs as links:

```
Link[
    text("Open lights panel")
    target_url("masque://alice@home:4433/lights")
]
```

Clicking the link opens the remote surface. No install, no config.
The proxy handles the connection.

### URI in Var bindings

Dynamic URIs built at runtime:

```
Entry[
    placeholder("masque://user@host:port/service")
    Var[ bind("connect_uri") ]
    onchange("connect")
]
```

User types a `masque://` URI, app connects to the remote service.

## What Needs to Change

### masqued

1. Add QUIC listener configuration (`quic_listen` in config)
2. Add authentication handshake for remote connections
3. Add remote access control (allowlist)
4. Forward messages between local and remote transports (NNG does this)
5. Relay mode — forward traffic between clients when direct QUIC fails
6. `masque://` URI resolution — parse URI, resolve host, connect, auth

### Bind library

7. Support `quic://` URIs in `masque_bind_connect()`
8. No other changes — the library is already transport-agnostic

### Face library

9. Support `quic://` URIs in `masque_face_connect()`
10. No other changes

### Proxy

11. Lightweight masqued mode — routing + auth, no local apps
12. Relay fallback — forward encrypted packets between clients
13. WebSocket transport fallback — for UDP-blocking firewalls
14. Connection migration handling — QUIC connection ID persistence

### Config

15. `quic_listen` — masqued's QUIC listen address
16. `quic_key` — pre-shared key for authentication
17. `remote` section — allowlist of authorized remote connections
18. `relay` section — relay server configuration
19. `websocket` section — WebSocket fallback configuration

### Security (v2)

20. mTLS support — per-device certificates
21. Certificate management — generate, rotate, revoke
22. Audit logging — who connected when, from where

## Security Model

The blueprint format is secure by design. A blueprint is declarative —
it describes a layout, not code. No file access, no network calls, no
system commands, no Turing completeness. The worst a malicious blueprint
can do is be big and ugly.

**Trust tiers**:

| Tier | Source | Risk | Mitigation |
|------|--------|------|------------|
| Trusted | Local apps, known remotes | Low | Standard policies |
| Unknown | `masque://` URI from untrusted source | Medium | Resource limits |
| Blocked | Explicitly denied | None | Connection rejected |

**Resource limits for untrusted sources**:

```ini
[proxy]
max_windows_from_unknown = 3
max_widgets_per_surface = 500
max_surface_count = 5
```

A malicious blueprint from `MrEvil@BadPlace` can at most spawn 3 windows
with 500 widgets each. No code execution, no filesystem access, no data
exfiltration. The user sees an ugly UI and closes it. That's the worst
case — cosmetic, not catastrophic.

**Why this works**:

- Blueprints are parsed and validated by masqued — not executed
- Widgets render data, they don't run logic
- Var bindings push data, not commands
- Signals notify the app — the app decides what to do
- The app is local and trusted (or remote and authenticated)
- The facade is a renderer — it can't do anything the blueprint doesn't describe

This is the fundamental security property: the GUI layer is inert.
It can be ugly, but it cannot be harmful.

## Implementation

### Phase 1: QUIC listener

1. Add msquic library dependency (or use NNG's built-in QUIC support)
2. Configure masqued to listen on both UDS and QUIC
3. Test local QUIC connection (same machine, different transport)

### Phase 2: Remote facade

4. Add `--connect quic://` flag to facade binaries
5. Test remote facade connection over QUIC
6. Verify full handshake → NEW_SURFACE → render → signal flow

### Phase 3: Authentication

7. Implement pre-shared key authentication
8. Add auth handshake to QUIC connection setup
9. Reject unauthorized connections

### Phase 4: Hot reload across devices

10. Test MSG_RECONNECT with QUIC URI
11. Verify var cache replay to remote facade
12. Test seamless device migration

### Phase 5: Relay and fallbacks

13. Implement relay mode in masqued
14. Add WebSocket transport fallback
15. Test relay traversal through firewalls
16. Test connection migration across network changes

### Phase 6: masque:// URI scheme

17. Parse `masque://user@host:port/path` URIs
18. Resolve host, connect, authenticate
19. Route to correct surface
20. OS handler registration (xdg-mime for `masque://` on Linux)

### Phase 7: Access control and proxy mode

21. Add remote allowlist to config
22. Add groucho panel for managing remote access
23. Implement lightweight proxy-only mode (no local apps)
24. Audit logging for remote connections

### Phase 8: Production security

25. mTLS support
26. Certificate management
27. Key rotation
