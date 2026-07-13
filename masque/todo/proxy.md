# Proxy — Remote Facades via QUIC

> Status: Phases 1–4 implemented, 5–8 proposed
> Date: 2026-07-12
> Builds on: `session_model.md`
> Enables: `browsing.md`

## The idea

Messages cross machine boundaries. App in New York, UI in Bombay.
Same wire protocol, same opcodes, same everything — just different
transport.

This document covers transport, handoff, relay, and security. It does
NOT cover the session/surface data model (see `session_model.md`) or
the `masque://` URI scheme (see `browsing.md`).

## Architecture

### Now

```
App ←→ UDS ←→ masqued ←→ UDS ←→ Facade
```

Everything local.

### With QUIC

```
App (New York) ←→ QUIC ←→ masqued ←→ QUIC ←→ Facade (Bombay)
```

masqued listens on both. Local facades use UDS (fast). Remote facades
use QUIC (encrypted, loss-resilient, fast handshake). Same protocol
over both transports.

## What stays the same

Wire protocol. App API. Facade API. Blueprint format. Widget set.
Hot reload. None of it cares about transport. The transport layer
is invisible to both ends.

## QUIC transport

### Server

masqued listens on both UDS and QUIC:

```ini
[transport]
quic_listen = quic://0.0.0.0:4433
quic_cert = /path/to/cert.pem
quic_key = /path/to/key.pem
quic_psk = s3cret-k3y-h3re
```

Uses picoquic. Transport abstraction in `masque/src/com/transport.h`
dispatches by URI scheme: `unix://` → NNG, `quic://` → picoquic.

### Client

Facades and apps connect via QUIC when given a `quic://` URI:

```bash
rapture --connect quic://user@host:4433
myapp --connect quic://host:4433
```

The bind and face libraries are already transport-agnostic. Just URI
parsing.

### Authentication

PSK is implemented. The broker validates the key in FACE_HELLO.

| Method | Status | Complexity | Security |
|--------|--------|------------|----------|
| Pre-shared key | ✅ Done | Low | Medium |
| Token | Proposed | Medium | Medium |
| mTLS | Proposed | High | High |

## Handoff

After the broker delivers the widget tree, how do signals/vars flow?

### Relay (v1, current)

```
App → broker → QUIC → facade
Fac → QUIC → broker → app
```

Broker sees everything. Adds one hop of latency. Acceptable for UI —
a var update is ~50 bytes, QUIC RTT is ~50ms.

### Direct handoff (v2, proposed)

```
App → QUIC → facade (direct)
```

Broker hands off after tree delivery. Lower latency. Broker can't
monitor the data path.

### Hybrid (v3, proposed)

```
Tree delivery: broker → facade (broker-mediated)
Data path: app ↔ facade (direct, QUIC)
Control plane: broker monitors, can intercept
```

Broker delivers the tree, negotiates a direct channel, keeps a
control channel for policy and re-handoff.

Start with relay. Move to handoff when latency matters.

## Hot reload across machines

Already works. MSG_RECONNECT carries a QUIC URI:

```
Admin → CMD_SWITCH_FACADE("rapture@tv:4433")
Broker → MSG_RECONNECT("quic://tv:4433/face/...")
Bind lib → disconnects old face → connects to new URI → replays cache
```

The app never notices. Var cache replays. UI appears on the new device.

## Session handoff

Hot reload transfers surfaces between devices. But session handoff
transfers control between people or agents.

### Person to person

Alice hands the session to Bob. Bob's tablet connects, Alice's phone
disconnects. The app never stops.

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
why they're handing off. Var cache gives state. Handoff notes give
intent.

Handoff notes are just a signal:
`masque_bind_send_signal_string(b, "handoff_notes", "text...")`.
Convention, not protocol.

**What transfers:**

| Thing | How |
|-------|-----|
| App state | Var cache replay |
| Widget tree | Blueprint re-sent via NEW_SURFACE |
| Signal handlers | App-side, survive swap |
| Task context | Handoff notes (convention) |

The app is the constant. Agents are temporary facades that come and go.

## Relay and fallbacks

Real networks are messy. QUIC uses UDP. Some firewalls block UDP.
Apps live in containers, VMs, cloud hosts, BSD jails — environments
where they can't accept incoming connections or where the network
between app and surface has multiple boundaries.

### The problem

```
App (container A)                    Surface (laptop)
     │                                    │
     ├── container network                ├── home WiFi
     ├── corporate LAN                    │
     ├── VPN tunnel                       │
     ├── internet                         │
     └── cloud VPC                        └── NAT
```

Direct QUIC between app and surface might be impossible. UDP might
be blocked. The app might not have a routable IP. The surface might
be behind NAT. Multiple network boundaries mean multiple hops.

### Relay mode

A relay is a masqued instance that forwards encrypted packets between
two QUIC connections without decrypting them. It doesn't need the
blueprint, the app, or the service. It just routes.

```
App ──QUIC──→ Relay ──QUIC──→ Surface
              (public IP)
```

The relay has a public IP. Both app and surface connect to it. The
relay forwards packets between them. The QUIC sessions are end-to-end
encrypted — the relay sees opaque bytes.

### Multi-hop relay

For complex networks, relay chains bridge multiple boundaries:

```
App (container)
  → Relay 1 (container host, has public IP)
    → Relay 2 (surface's NAT gateway)
      → Surface (home laptop)
```

Each relay only knows its neighbors. The full path is negotiated at
connection time. The app specifies the relay chain in its config:

```ini
[transport]
relay = quic://relay1.example.com:4433
relay_chain = quic://relay1.example.com:4433,quic://gw.home.net:4433
```

Or the broker advertises available relays:

```
App → QUIC to broker → broker says "use relay chain X to reach surface Y"
App → connects through relay chain → surface
```

### Topology

| Topology | When | Example |
|----------|------|---------|
| Star | Central relay, all traffic through it | Home hub, small office |
| Chain | Linear path through multiple boundaries | Container → host → internet → NAT → surface |
| Mesh | Relays discover each other, find shortest path | Large distributed deployment |

Star is simplest. Chain handles most real-world cases. Mesh is for
when you have masqued instances in many network zones.

### Apps in containers / VMs / jails

Apps inside containers typically:
- Can make outbound connections (reach the relay)
- Cannot accept inbound connections (no routable IP)
- May have restricted UDP (container network policies)

The app connects OUT to a relay. The surface connects OUT to the
same relay (or a different one in the chain). Neither end needs to
accept inbound connections.

```ini
# App in container — only outbound
[transport]
relay = quic://relay.example.com:4433

# Surface on laptop — also outbound through NAT
[transport]
relay = quic://relay.example.com:4433
```

Both connect to the relay. Relay forwards between them.

This is a killer feature. The app runs in a locked-down container —
no ports exposed, no UDP, no inbound — and its GUI renders on the
user's machine through the relay. The container is safe. The UI is
native. No X11 forwarding, no VNC, no browser, no JavaScript.

| Container security | GUI capability |
|--------------------|---------------|
| No inbound connections | App connects outbound to relay |
| No UDP | QUIC-over-TCP relay or WebSocket |
| No port exposure | Relay has the public IP |
| No filesystem access to host | Blueprints are declarative, no code |
| No network access beyond relay | App can only talk to its broker |

The GUI layer is inert. It can be ugly. It cannot be harmful.
Blueprints are declarative — no code execution, no file access, no
network calls. The container is locked down and the UI can't escape.

Perfect for:
- Running untrusted apps safely (GUI works, sandbox intact)
- Cloud IDEs (app in container, UI on laptop)
- CI/CD dashboards (build in jail, monitor from anywhere)
- Security research (run malware in container, observe UI)
- Multi-tenant SaaS (one container per customer, shared relay)
- BSD jails / chroot / snap / flatpak — same model

### The relay protocol

Relay operates at the QUIC packet level. It does NOT:
- Decrypt QUIC payloads
- Parse the masque wire protocol
- Know about blueprints, surfaces, or sessions

It DOES:
- Accept two QUIC connections
- Forward encrypted packets between them
- Handle connection lifecycle (connect, disconnect, reconnect)

The relay is stateless — it doesn't store messages, it forwards them.
If the relay dies, both ends detect the QUIC timeout and can reconnect
through a different relay.

```
Relay state:
  connection_A ←→ connection_B
  forward(A→B): read from A, write to B
  forward(B→A): read from B, write to A
  that's it
```

### WebSocket fallback

For networks that block UDP entirely (some corporate proxies),
WebSocket provides a TCP-based tunnel:

```
App ──WSS──→ WebSocket proxy ──WSS──→ Surface
```

The WebSocket proxy wraps QUIC packets in WebSocket frames. Same
relay model, different transport. NNG supports WebSocket natively.

### Discovery

How do app and surface find the right relay?

**Static config:** Both sides configure the relay address. Simple.

**Broker-assisted:** App connects to broker, broker says "use relay X
to reach surface Y." The broker knows the network topology.

**mDNS / local discovery:** For home networks, masqued instances
broadcast their presence. No relay needed if both are on the same LAN.

**DNS SRV:** `masque._udp.example.com` advertises relay endpoints.

### Deployment topologies

```
Home:
  Hub (Raspberry Pi) runs masqued
  ┌──────────────────────────────────┐
  │  masqued (broker + relay)        │
  │  ├── lights app                  │
  │  ├── thermostat app              │
  │  └── cameras app                 │
  │                                  │
  │  Phone ←── WiFi ──→ masqued     │
  │  Tablet ←── WiFi ──→ masqued    │
  │  Wall panel ←── WiFi ──→ masqued│
  └──────────────────────────────────┘

Office:
  Cloud VPS runs masqued (public IP)
  ┌──────────────────────────────────┐
  │  masqued (broker + relay)        │
  │  ├── dashboard app               │
  │  └── monitor app                 │
  └──────────────────────────────────┘
         ↑ QUIC              ↑ QUIC
    Office LAN            Home network
    (via relay)           (via relay)

Container cluster:
  ┌──────────────────────────────────┐
  │  Container network (no inbound)  │
  │  ├── app A (in container)        │
  │  └── app B (in container)        │
  │         ↓ outbound QUIC          │
  │  Relay (host machine, public IP) │
  └──────────────────────────────────┘
         ↓ QUIC
    External surfaces (anywhere)
```

### What needs to be built

| Piece | Effort | Notes |
|-------|--------|-------|
| Relay protocol (forward encrypted QUIC packets) | Medium | New file: `com/relay.c` |
| Relay config (`[relay]` section) | Small | Config parsing |
| Multi-hop relay chain | Large | Path negotiation, relay discovery |
| WebSocket fallback | Medium | NNG has WebSocket support |
| Broker-assisted relay selection | Medium | Broker knows topology |
| mDNS local discovery | Medium | For home/office LANs |

### Phase mapping

| Phase | What |
|-------|------|
| Phase 9a | Single relay (star topology) |
| Phase 9b | WebSocket fallback |
| Phase 9c | Multi-hop relay chains |
| Phase 9d | Broker-assisted relay selection |
| Phase 9e | mDNS / local discovery |

## Security

### The threat model

Blueprints are declarative. No code, no file access, no network calls.
The worst a malicious blueprint can do is be big and ugly.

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

### Access control

```ini
[remote]
allow = quic://alice@phone:*
allow = quic://bob@office:4433
deny = *
```

Per-service access control is configured in the service registry
(see `session_model.md`).

## Deployment

- **Full masqued**: app server, facade, broker, all local
- **Masqued proxy**: no local apps, just routes remote connections
- **Minimal masqued**: facade only, receives UI from remote masqued

A Raspberry Pi can proxy all the household's services. A cloud VPS
can broker between office and home.

## What needs to change

| Phase | What | Status |
|-------|------|--------|
| 1 | QUIC listener (picoquic, transport abstraction) | ✅ Done |
| 2 | Remote facade (`--connect quic://`) | ✅ Done |
| 3 | PSK auth | ✅ Done |
| 4 | Hot reload across devices (MSG_RECONNECT with QUIC URI) | ✅ Done |
| 5 | Relay mode (forward encrypted packets) | Proposed |
| 6 | WebSocket fallback (for UDP-blocking firewalls) | Proposed |
| 7 | Connection migration (WiFi → 4G) | Proposed |
| 8 | mTLS (per-device certificates) | Proposed |
