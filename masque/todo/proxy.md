# Proxy — Remote Facades via QUIC

> Status: Proposal
> Date: 2026-07-12

## The idea

The GUI doesn't care where it lives. The app doesn't care where the GUI
lives. masqued already brokers between them — now it does it over the
network.

User's GUI follows them. Work machine, phone on the train, home TV.
App in New York, UI in Bombay. A music rack controlling synths across
three continents, if that's your thing.

## The proxy

masqued is the broker. The proxy is masqued with legs — the management
layer for anything that crosses a machine boundary.

| Responsibility | What it does |
|----------------|--------------|
| Routing | Which app talks to which facade, over what transport |
| Policy | User picks "this app, this facade, this device" |
| Auth | Who's allowed, from where, with what credentials |
| State | Var cache replay on reconnect, device migration |
| Security | Encryption, access control, audit logging |
| Discovery | Remote facades announce themselves |

The wire protocol doesn't change. NNG handles the transport. The facade
is a renderer. The app is logic. masqued decides who talks to whom.

## Architecture

### Now

```
App ←→ UDS ←→ masqued ←→ UDS ←→ Facade
```

Everything local. Same machine, same user, same everything.

### With QUIC

```
App (New York) ←→ QUIC ←→ masqued ←→ QUIC ←→ Facade (Bombay)
```

masqued listens on both. Local facades use UDS (fast). Remote facades
use QUIC (encrypted, loss-resilient, fast handshake). Same protocol
over both transports. Same MSG_NEW_SURFACE, same MSG_FACE_VAR, same
everything.

## What stays the same

Wire protocol. App API. Facade API. Blueprint format. Widget set.
Hot reload. None of it cares about transport. NNG does the heavy
lifting. We just configure it.

## The masque:// URI

Like `http://` but for UIs instead of documents.

```
masque://user@host:port/service
```

| Part | Meaning |
|------|---------|
| `masque://` | Scheme |
| `user` | Who's connecting |
| `host:port` | Which masqued |
| `/service` | Which app |

Examples:

```
masque://alice@home:4433/lights
masque://bob@office:4433/dashboard
masque://admin@cloud:4433/music-rack
```

### It's stateful

Unlike HTTP, masque is stateful. The URI connects to a running service,
not a page. The service keeps running whether you're connected or not.

```
masque://alice@home:4433/lights
  → connect, authenticate
  → app already running?
      yes → replay var cache, show current state
      no  → start app, show initial state
  → alice pokes at it
  → alice disconnects, app keeps running
  → alice reconnects later, same state
```

| Situation | What happens |
|-----------|-------------|
| First connect | App starts, initial state |
| Reconnect | App kept running, replay state |
| Disconnect | App keeps running, waits |
| App crash | Masqued detects, can restart |

### URIs in blueprints

```
Link[
    text("Open lights")
    target_url("masque://alice@home:4433/lights")
]
```

### URIs as variables

```
Entry[
    placeholder("masque://user@host:port/service")
    Var[ bind("connect_uri") ]
    onchange("connect")
]
```

## How it works

### Remote facade

```bash
rapture --connect quic://user@newyork.example.com:4433
```

masqued treats it like any other FACE_HELLO. Facade gets the blueprint,
renders the UI, sends signals and vars back. QUIC is fast enough
(1-RTT handshake, 0-RTT resumption on reconnect).

### Remote app

```bash
myapp --connect quic://user@bombay.example.com:4433
```

Same deal. App registers, spawns or reuses a facade, UI renders
wherever the facade is.

### Hot reload across machines

User opens groucho on home TV. Clicks "switch to this device."
Groucho sends CMD_SWITCH_FACADE. masqued sends MSG_RECONNECT to the
app with the TV's QUIC URI. Bind lib swaps the face connection.
Var cache replays. UI appears on the TV. App never noticed.

### Automatic migration

Phone detects you're home (geofence, WiFi, manual trigger). Tells
masqued to hand off to the TV's facade. MSG_RECONNECT fires. Done.

## Session handoff

Hot reload isn't just swapping facades. It's transferring control.
The app keeps running. The person (or agent) changes.

### Person to person

Alice hands the session to Bob. Bob's tablet connects, Alice's phone
disconnects. The app never stops. Bob picks up where Alice left off.

| Situation | What happens |
|-----------|-------------|
| Shift change | Nurse hands dashboard to next nurse |
| Pair work | Developer hands debug session to colleague |
| Support | User shares screen with support agent |
| Presentation | Presenter hands control to audience member |

### Agent delegation

An AI agent connects as a facade, does work, hands back to the user.
The app never knew it wasn't a human.

```
User → agent → works 5 minutes → hands back → user sees results
```

### Agent to agent

Same mechanism. Agents need handoff notes — what was happening,
why they're handing off. Humans look at the screen and figure it out.
Agents need it spelled out.

**Var cache** gives state. **Handoff notes** give intent.

```
Agent A: "Bug in main.c:42, suspect DB schema mismatch"
Agent B: "Confirmed. Fixed migration.sql"
Agent C: "Verified, tests pass. Ready for user review"
→ User sees pre-filled PR, one click to approve
```

Handoff notes are just a signal:
`masque_bind_send_signal_string(b, "handoff_notes", "text...")`.
Convention, not protocol. Before disconnecting, say what you were
doing and why.

**What transfers**:

| Thing | How |
|-------|-----|
| App state | Var cache replay |
| Widget tree | Blueprint re-sent with NEW_SURFACE |
| Signal handlers | App-side, survive swap |
| Task context | Handoff notes (convention) |
| Task history | Chain of previous notes |

**What doesn't** (doesn't need to):

| Thing | Why not |
|-------|---------|
| Agent memory | Each has its own context |
| Agent model | Different LLMs, fine |
| Rendering state | Facades render independently |

The app is the constant. Agents are temporary facades that come and go.

## Security

### Authentication

QUIC encrypts everything (TLS 1.3, mandatory). But encryption isn't
authentication.

| Method | Complexity | Security |
|--------|------------|----------|
| Pre-shared key | Low | Medium |
| SSH keys | Medium | High |
| mTLS | High | High |

v1: pre-shared key in config. Production: mTLS with per-device certs.

```ini
[transport]
quic_listen = quic://0.0.0.0:4433
quic_key = s3cret-k3y-h3re
```

### Access control

```ini
[remote]
allow = quic://alice@phone:*
allow = quic://bob@office:4433
deny = *
```

### The threat model

Blueprints are declarative. No code, no file access, no network calls,
no Turing completeness. The worst a malicious blueprint can do is be
big and ugly.

| Tier | Source | Risk | What happens |
|------|--------|------|-------------|
| Trusted | Local, known remotes | Low | Normal |
| Unknown | masque:// from untrusted | Medium | Resource limits |
| Blocked | Explicitly denied | None | Rejected |

```ini
[proxy]
max_windows_from_unknown = 3
max_widgets_per_surface = 500
max_surface_count = 5
```

`MrEvil@BadPlace` can spawn 3 ugly windows. No code execution, no
filesystem access, no data exfiltration. Cosmetic, not catastrophic.

The GUI layer is inert. It can be ugly. It cannot be harmful.

## Network boundaries

Real networks are messy. QUIC uses UDP. Some firewalls block UDP.

| Boundary | Problem | Solution |
|----------|---------|----------|
| Corporate firewall | Blocks UDP | QUIC-over-TCP relay, or WebSocket |
| NAT / CGNAT | Port mapping | QUIC connection migration |
| Home dialup | Unreliable, NAT'd | QUIC loss recovery + relay |
| Containers | Isolated namespace | Expose port, or inter-container UDS |
| Air-gapped | No internet | UDS only, no proxy |

### Relay

```
Direct:    App ──QUIC──→ Facade                 (ideal)
Relay:     App ──QUIC──→ Relay ──QUIC──→ Facade (firewall)
WebSocket: App ──WSS──→ Proxy ──WSS──→ Facade   (corporate)
```

NNG handles many protocols. Part of the proxy's job is adapting to
complex routing — NNG will have useful solutions for most transport
problems. Place proxies in the right places and the traffic gets through.
Don't fight the transport layer. Work with it.

QUIC connection migration handles network changes (WiFi → 4G) without
reconnect. Connection ID is independent of IP address.

### Deployment

Every machine with an app needs masqued or a masqued proxy.

- **Full masqued**: app server, facade, broker, all local
- **Masqued proxy**: no local apps, just routes remote connections
- **Minimal masqued**: facade only, receives UI from remote masqued

A Raspberry Pi on a home network can proxy all the household's services.
A cloud VPS can broker between office and home.

## Use cases

### Cross-device GUI

App runs on a server. User accesses from any device. Each facade
adapts the same blueprint. Hot reload handles transitions.

### Remote development

App on a build machine, UI on your laptop. No local install.
Just `--connect quic://buildmachine:4433`.

### Hardware manufacturers

Put masqued in the hardware. One blueprint, every screen. No iOS app,
no Android app, no Windows driver, no macOS-only software.

```
┌─────────────────────────────┐
│  Moog Subsequent 37         │
│  ┌───────────┐              │
│  │ masqued   │←── QUIC ───→ Phone (veneer)
│  │ synth app │←── QUIC ───→ Laptop (rapture)
│  │ blueprint │←── QUIC ───→ Touchscreen (waxeye)
│  └───────────┘              │
└─────────────────────────────┘
```

Manufacturer writes one blueprint. Supports every platform. The hardware
IS the app. User opens `masque://synth@moog.local:4433/panel` on
whatever screen is nearby.

Presets are var state snapshots. Save, load, share. Firmware updates
change the blueprint, not the hardware.

### Multi-machine music FX

Synth on a rack, effects on a DSP, UI on a touchscreen. masqued
routes signals between them. User patches a cable in the UI, audio
flows.

### Home automation

Hub runs masqued. Wall panels, phones, tablets all render the same
blueprint. Sensors, locks, lights — all masque services.

### Shared screen

Multiple users, same surface. masqued fans out the widget tree to N
facades. Each signal carries a `source_id`.

```
User A ──→ QUIC ──→ ┌──────────┐
User B ──→ QUIC ──→ │  masqued  │ ←→ App
User C ──→ QUIC ──→ └──────────┘
```

Pair programming, classrooms, presentations, remote support.

### Third-party services

Flight company runs masqued on a big server. Users connect via
`masque://` URIs. No browser, no HTML, no JavaScript. Native UI
on the user's machine.

Service pays for the server. User pays nothing.

Advantage over web: native rendering, no DOM, no CSS, no JS.
Advantage over native apps: no app store, no platform builds,
no update cycles.

### Distributed service mesh

Services on different machines, different networks, different
continents. Patched together like a Eurorack.

```
┌──────────┐                  ┌─────────────────────┐
│ masqued  │←── QUIC ──→│ Synth service (rack)
│          │←── QUIC ──→│ Effects service (DSP)
│          │←── QUIC ──→│ Mixer service (console)
│          │←── QUIC ──→│ Recorder service (NAS)
└──────────┘                  └─────────────────────┘
```

User patches signals between services in the UI. Each service runs
wherever it makes sense — close to the hardware, close to the data.

The trifecta: service mesh (composable), proxy (anywhere), hot reload
(follows the user, or transfers to another person, or transfers to an
agent).

## What else this buys us

**Accessibility by default.** Local facades handle screen readers,
high contrast, font scaling. App can't opt out.

**Bandwidth.** A var update is 50 bytes. A web page is 2MB.

**Real-time by default.** Var updates push instantly via NNG. No
polling, no WebSocket hacks.

**Composability.** Apps embed masque:// URIs as links. Dashboards
compose widgets from multiple remote services.

**Edge computing.** App near the data. UI near the user.

**IoT.** Sensors and actuators as masque services. No cloud.

**Legacy integration.** Wrap an old system in a masque app. Its GUI
becomes a masque:// URI. Migration without replacement.

**No vendor lock-in.** Blueprints are plain text. Facades are open
source. Build one for any platform.

## The mature vision

When the whole world is using it, and we're allowed to daydream:

**The browser dies.** `masque://` replaces `http://`. No more HTML,
CSS, JavaScript frameworks. Blueprints are universal. Facades adapt.

**The app store dies.** Services are masque:// URIs. No install, no
update, no platform lock-in.

**Your UI follows you.** Home → work → phone → car → glasses. You
never think about devices.

**Agents are first-class facades.** They see what you see. They click
what you would click. Three agents do the work. You click one button.

**The concert hall.** 20 musicians, each with a masqued synth.
Conductor has a dashboard showing all 20. A rig crashes — masqued
auto-restarts, replays state. Audience never noticed.

**The hospital.** Patient monitors are masque services. Doctor connects
from home at 3am. Adjusts prescription. Nurse's dashboard updates
instantly.

**The classroom.** Teacher's app, 30 student screens. Teacher clicks
one — "show me what you're thinking." That screen appears on the wall.

**The kitchen.** Oven is a service. Fridge is a service. Recipe app
queries the fridge. You tap preheat. Dinner happens.

**The identity layer.** Your masque:// URI is your identity. Not a
username, not an email. Your masqued, your keys, your data. No login
forms. No passwords. No OAuth.

**The death of SaaS.** Open source blueprints replace proprietary UIs.
Your data stays on your machine.

**The mesh.** Every device runs masqued. They discover each other.
They compose. Your phone's camera streams to your laptop directly.
No cloud. No cable. The network is the computer.

## What needs to change

### masqued

1. QUIC listener (`quic_listen` in config)
2. Authentication handshake
3. Access control (allowlist)
4. Relay mode (forward traffic when direct QUIC fails)
5. `masque://` URI resolution

### Libraries

6. `quic://` support in `masque_bind_connect()`
7. `quic://` support in `masque_face_connect()`
(Both already transport-agnostic. Just URI parsing.)

### Proxy

8. Lightweight masqued mode (routing + auth, no local apps)
9. Relay fallback (forward encrypted packets)
10. WebSocket fallback (for UDP-blocking firewalls)

### Config

11. `quic_listen` — listen address
12. `quic_key` — pre-shared key
13. `remote` — allowlist
14. `relay` — relay server config

### Security (v2)

15. mTLS (per-device certificates)
16. Certificate management
17. Audit logging

## Implementation

### Phase 1: QUIC listener

1. Add msquic (or use NNG's built-in QUIC)
2. Listen on both UDS and QUIC
3. Test local QUIC (same machine, different transport)

### Phase 2: Remote facade

4. `--connect quic://` flag on facades
5. Test remote connection over QUIC
6. Verify full handshake → NEW_SURFACE → render → signals

### Phase 3: Authentication

7. Pre-shared key auth
8. Auth handshake in QUIC setup
9. Reject unauthorized connections

### Phase 4: Hot reload across devices

10. MSG_RECONNECT with QUIC URI
11. Var cache replay to remote facade
12. Device migration test

### Phase 5: Relay and fallbacks

13. Relay mode in masqued
14. WebSocket transport fallback
15. Firewall traversal test
16. Connection migration across network changes

### Phase 6: masque:// URI scheme

17. Parse `masque://user@host:port/path`
18. Resolve, connect, authenticate
19. Route to correct surface
20. OS handler registration (xdg-mime on Linux)

### Phase 7: Access control and proxy mode

21. Remote allowlist in config
22. Groucho panel for managing remote access
23. Lightweight proxy-only mode
24. Audit logging

### Phase 8: Production security

25. mTLS
26. Certificate management
27. Key rotation
