# Dexterity — The Cunning Relay

> Status: PARKED — ace up the sleeve. Reserved wire command (CMD_RELAY, 0xFE)
> exists; actual capabilities are Committee-level decisions left for the future.
> This doc captures the vision and design space, not a work plan.
> QUIC already solves E2E encryption, connection migration, multiplexing, 0-RTT.
> Dexterity's niche: NAT traversal without public IP, UDP-blocked fallback,
> multi-hop relay chains, adaptive rerouting — none of which QUIC alone provides.
> No named consumer today. Do not implement from this doc.
> Date: 2026-07-15
> Builds on: `../doc/network.md`, `sasquatch.md`, `../doc/serendipities/transport.md`
> Related: `service_app.md`, `subsurface.md`
> Framing: CMD_RELAY (0xFE) — dexterity's expanded header type.
> Layout is Committee-owned. Stock components drop at 0xFE.
> See `../doc/wire.md` §CMD_EXPANDED and CMD_RELAY for the two-value scheme.

## What it is

Dexterity is a standalone binary that provides adaptive, reactive,
self-healing routing between facaded instances (and sasquatchs). It
is the user's champion — a cunning relay that protects the user,
adapts to problems, and heals broken connections.

Dexterity is NOT facaded. It is NOT sasquatch. It is a third thing:
the router. It sits between facadeds and makes connections work when
they shouldn't — NAT traversal, firewall traversal, multi-hop relay,
adaptive pathfinding.

```
Dexterity: the clever thing that makes the impossible connection work.
```

The name comes from the Irish folk hero tradition — Fionn mac Cumhaill,
the Salmon of Knowledge, the cunning champion who solves problems
through wit, not brute force. Dexterity is simple, clever, and always
on the user's side.

## When you need Dexterity

You DON'T need Dexterity when:
- Both ends are on the same machine (local mode)
- Both ends have routable IPs (direct QUIC works)
- One end has a public IP and the other can reach it

You DO need Dexterity when:
- Both ends are behind NAT (no routable IP)
- UDP is blocked (corporate firewall, hotel WiFi)
- Multiple network boundaries (container → host → internet → NAT → laptop)
- You want adaptive routing (path goes bad, find another)
- You want a network of relays that self-heal
- You want policy-driven routing (legal, latency, geography)

```
Without Dexterity:
  App (container) ←×→ Face (laptop)
  (both behind NAT, no routable IP, connection impossible)

With Dexterity:
  App (container) → Dexterity (public IP) → Face (laptop)
  (both connect outbound to Dexterity, connection works)
```

## Design principles

### 1. The user's tool, not the user's master

Dexterity is configured and controlled by the user. It is not a
service provider. It is not a cloud offering. It is a tool the user
runs, like a VPN client or a firewall. The user decides:
- Which Dexterities to trust
- What routing policy to use
- Whether to allow relay or demand E2E encryption
- When to hand off to direct connection

### 2. Trust is explicit, not assumed

Dexterity on a public machine is a trust problem. The user must
choose to trust it. Dexterity earns trust through:
- **Transparency**: Dexterity tells the user what it's doing
- **E2E encryption by default**: Dexterity forwards encrypted bytes,
  it cannot see the facade wire protocol
- **Policy controls**: The user sets rules, Dexterity follows them
- **Audit log**: Dexterity logs every routing decision
- **Open source**: The user can inspect the code

### 3. Simple core, emergent complexity

Dexterity is a simple relay with low cunning. It doesn't have a
complex routing algorithm. It has:
- A config file
- A database of known peers
- A simple policy engine
- A set of heuristic strategies
- A network of other Dexterities to talk to

The complexity emerges from the network, not from any single instance.
One Dexterity is a relay. A mesh of Dexterities is a self-healing
routing fabric.

### 4. Leverages and extends QUIC

Dexterity builds on picoquic. It uses QUIC's features:
- **Connection migration**: WiFi → 4G, connection survives
- **0-RTT connection establishment**: Fast reconnect
- **Multiplexed streams**: Multiple sessions over one connection
- **E2E encryption**: TLS 1.3, mandatory

Dexterity extends QUIC with:
- **Relay protocol**: Forward encrypted QUIC packets between connections
- **Mesh protocol**: Dexterities discover and share routing info
- **Policy protocol**: User sets rules, Dexterity enforces them

## Architecture

### Single Dexterity

```
┌─────────────────────────────────────────────────┐
│  Dexterity instance                             │
│                                                 │
│  ┌──────────────────────────────────────────┐   │
│  │  QUIC Listener (picoquic)                │   │
│  │  Accepts connections from facadeds       │   │
│  └──────────────────────────────────────────┘   │
│                    │                            │
│  ┌──────────────────────────────────────────┐   │
│  │  Router                                  │   │
│  │  - Connection table (who's connected)    │   │
│  │  - Route table (how to reach endpoints)  │   │
│  │  - Policy engine (allow/deny/prefer)     │   │
│  └──────────────────────────────────────────┘   │
│                    │                            │
│  ┌──────────────────────────────────────────┐   │
│  │  Peer Manager                            │   │
│  │  - Knows other Dexterity instances       │   │
│  │  - Shares routing info                   │   │
│  │  - Health monitoring                     │   │
│  └──────────────────────────────────────────┘   │
│                    │                            │
│  ┌──────────────────────────────────────────┐   │
│  │  DB (SQLite)                             │   │
│  │  - Peer list                             │   │
│  │  - Route cache                           │   │
│  │  - Policy rules                          │   │
│  │  - Audit log                             │   │
│  └──────────────────────────────────────────┘   │
│                                                 │
│  ┌──────────────────────────────────────────┐   │
│  │  GUI/TUI (optional)                      │   │
│  │  - Network map                           │   │
│  │  - Active routes                         │   │
│  │  - Policy controls                       │   │
│  │  - Health dashboard                      │   │
│  └──────────────────────────────────────────┘   │
│                                                 │
└─────────────────────────────────────────────────┘
```

### Mesh of Dexterities

```
    Dexterity A (Tokyo)          Dexterity B (London)
         │                              │
         │─────── mesh link ────────────│
         │                              │
    facaded X                      facaded Y
    (App)                          (Face)
```

Multiple Dexterity instances form a mesh. Each knows its neighbors.
They share:
- **Peer discovery**: "I exist, here's my address"
- **Route information**: "I can reach facaded X with 50ms latency"
- **Health status**: "Dexterity C is down, avoid it"
- **Policy hints**: "This region requires local routing"

The mesh is **peer-to-peer**. No central coordinator. Dexterities
discover each other through:
- **Static config**: User lists known peers
- **DNS SRV**: `facade-dex._udp.example.com`
- **mDNS**: Local network discovery
- **Gossip protocol**: Dexterities tell each other about new peers

## The trust problem

Dexterity on a public machine is a trust problem. The user's data
flows through it. How do we make this acceptable?

### Model: Split-plane with E2E encryption

Dexterity has two planes:

**Control plane (Dexterity sees):**
- Connection setup requests ("connect app X to face Y")
- Routing metadata (IPs, ports, latency, health)
- Policy decisions (allow/deny/route)
- Mesh protocol messages (peer discovery, route sharing)

**Data plane (Dexterity blind):**
- Var values (encrypted end-to-end)
- Signal payloads (encrypted end-to-end)
- Blueprint content (encrypted end-to-end)
- Widget state (encrypted end-to-end)

The control plane is **signed by the user's facaded**. Dexterity can
verify the signature but cannot forge control messages. The data plane
is **encrypted end-to-end** between the two facadeds. Dexterity
forwards opaque bytes.

```
facaded A ──[encrypted QUIC]──→ Dexterity ──[encrypted QUIC]──→ facaded B
              │                        │
              │ E2E encrypted          │ Sees routing metadata
              │ Dexterity blind        │ Blind to data
              ▼                        ▼
         Var values,              Connection table,
         signals,                 latency, health,
         blueprints               policy decisions
```

### Trust levels

| Level | What Dexterity sees | User action |
|-------|-------------------|-------------|
| Blind (default) | Routing metadata only | E2E encryption, Dexterity can't see data |
| Trusted | Control + data planes | User explicitly trusts this Dexterity |
| Audited | Everything, logged | User wants full audit trail |

The user sets trust level per Dexterity instance:

```ini
[dexterity:tokyo.example.com]
trust = blind          ; E2E encryption, Dexterity sees nothing

[dexterity:home-pi]
trust = trusted        ; User's own machine, full access

[dexterity:office-relay]
trust = audited        ; Corporate relay, log everything
```

### E2E encryption as default

Dexterity forwards encrypted QUIC packets without decrypting them.
The QUIC sessions are end-to-end — facaded A to facaded B. Dexterity
is a relay, not a man-in-the-middle.

This means:
- **Dexterity can't see var values** — encrypted by facaded A
- **Dexterity can't see blueprints** — encrypted by facaded A
- **Dexterity can't forge messages** — no keys, can't encrypt
- **Dexterity can only route** — sees connection metadata, not content

The user doesn't need to trust Dexterity with their data. They only
need to trust it with their routing metadata (IPs, latency, health).

## The relay protocol

### Packet forwarding

Dexterity operates at the QUIC packet level. It does NOT:
- Decrypt QUIC payloads
- Parse the facade wire protocol
- Know about blueprints, surfaces, or sessions

It DOES:
- Accept QUIC connections from facadeds
- Forward encrypted packets between connections
- Handle connection lifecycle (connect, disconnect, reconnect)
- Monitor connection health

```
Relay state:
  connection_A ←→ connection_B
  forward(A→B): read from A, write to B
  forward(B→A): read from B, write to A
  that's it
```

### Connection matching

How does Dexterity know which two facadeds to connect?

**Method 1: Explicit routing**
facaded A sends a control message: "Connect me to facaded B at
address X." Dexterity creates the route.

**Method 2: Name-based routing**
facaded A sends: "Connect me to facaded named 'home-server'."
Dexterity looks up 'home-server' in its peer database and routes.

**Method 3: Discovery routing**
facaded A sends: "I want to reach face type 'veneer'."
Dexterity queries the mesh for a facaded that has veneer and routes.

### Handoff to direct connection

Once Dexterity establishes a relay path, it can negotiate a direct
connection between the two facadeds. If both ends have routable IPs,
Dexterity hands off and gets out of the way.

```
Phase 1 (relay):     facaded A → Dexterity → facaded B
Phase 2 (handoff):   Dexterity tells A and B each other's IP
Phase 3 (direct):    facaded A ↔ facaded B (Dexterity steps aside)
```

This is the "matchmaker" pattern — Dexterity introduces the two
facadeds, then gets out of the way. Like facaded does for apps and
faces, but at the network level.

If the direct connection fails (NAT, firewall), Dexterity stays in
the relay path. The user doesn't notice — the connection works
either way.

## Adaptive routing

Dexterity is not a static relay. It adapts.

### Health monitoring

Dexterity continuously monitors:
- **Latency**: Round-trip time between Dexterity and each facaded
- **Packet loss**: How many packets are dropped
- **Connection stability**: How often connections disconnect
- **Peer health**: Are other Dexterities alive?

```
Health check:
  Dexterity → ping → facaded A
  Dexterity ← pong ← facaded A
  latency = 45ms, loss = 0%

  Dexterity → ping → Dexterity B
  Dexterity ← pong ← Dexterity B
  latency = 120ms, loss = 2%
```

### Problem detection

Dexterity detects problems through:
- **Latency spikes**: RTT increases beyond threshold
- **Packet loss**: Loss rate exceeds threshold
- **Connection drops**: QUIC connection closes unexpectedly
- **Peer timeout**: Another Dexterity stops responding

When a problem is detected, Dexterity:
1. Logs the event (audit trail)
2. Evaluates policy rules
3. Takes action (reroute, alert user, wait and retry)

### Reactive rerouting

When a path goes bad, Dexterity reroutes:

```
Before:  facaded A → Dexterity B → facaded C
         (Dexterity B detected: link to C is slow)

After:   facaded A → Dexterity B → Dexterity D → facaded C
         (rerouted through Dexterity D, which has a better path)
```

Rerouting is **instant** — Dexterity maintains multiple paths and
switches when one degrades. The facadeds don't notice.

### Policy-driven decisions

The user sets routing policy:

```ini
[policy]
# Prefer low latency
prefer = latency

# Avoid specific regions
avoid = country:XX

# Require specific path
require = dexterity:home-pi

# Allow relay chain length
max_hops = 3

# Auto-reroute on degradation
reroute_threshold = 100ms
reroute_loss_threshold = 5%
```

Dexterity follows policy automatically. The user doesn't need to
manually reroute — Dexterity does it.

## Self-healing mesh

### Peer watch

Dexterities watch each other. Each Dexterity maintains a health
status for every peer:

```
Dexterity A:
  peer B: healthy (latency 50ms, loss 0%)
  peer C: degraded (latency 200ms, loss 10%)
  peer D: dead (no response for 30s)
```

When a peer degrades, Dexterity:
1. Marks it as degraded
2. Reduces traffic through it
3. Finds alternative paths
4. Alerts the user (if configured)

When a peer dies, Dexterity:
1. Marks it as dead
2. Reroutes all traffic through it
3. Notifies the mesh
4. Monitors for recovery

### Mesh gossip

Dexterities share routing information through gossip:

```
Dexterity A → Dexterity B: "I can reach facaded X with 50ms latency"
Dexterity B → Dexterity C: "Dexterity A can reach X with 50ms"
Dexterity C → Dexterity A: "I can reach Y through Dexterity B"
```

Gossip is **eventual consistency** — Dexterities don't need perfect
knowledge of the mesh. They share what they know, and the mesh
converges.

### Emergent properties

From simple rules emerge complex behaviors:

1. **Self-healing**: If Dexterity B dies, A and C detect it and
   reroute through each other. No central coordinator needed.

2. **Latency-aware routing**: Dexterities share latency data.
   Packets automatically route through the fastest path.

3. **Geographic routing**: Dexterity in Tokyo routes Asian traffic.
   Dexterity in London routes European traffic. The mesh organizes
   by geography.

4. **Load balancing**: If one Dexterity is overloaded, others pick
   up the slack. Traffic distributes naturally.

5. **Trust propagation**: If Dexterity A trusts Dexterity B, and B
   trusts C, then A can route through C (with appropriate
   policy).

6. **Graceful degradation**: As Dexteritys die, the mesh shrinks
   but continues working. As they recover, the mesh grows.

7. **Connection migration**: When a user moves (WiFi → 4G), their
   facaded reconnects to the nearest Dexterity. The mesh adapts.

## The GUI/TUI

Dexterity provides a user interface for driving and monitoring.

### TUI (terminal, always available)

```
┌─ Dexterity ──────────────────────────────────────────┐
│                                                      │
│  Peers:                                              │
│    ● home-pi      (local)      5ms   0% loss         │
│    ● tokyo.dex    (remote)     45ms  0% loss         │
│    ○ london.dex   (remote)     120ms 2% loss         │
│    ✕ sydney.dex   (dead)       ---   ---             │
│                                                      │
│  Active Routes:                                      │
│    App "lights" → home-pi → veneer     [relay]       │
│    App "dash"   → tokyo.dex → flint  [relay]       │
│    App "monitor" → direct              [handoff]     │
│                                                      │
│  Policy:                                             │
│    prefer: latency                                   │
│    max_hops: 3                                       │
│    reroute: auto                                     │
│                                                      │
│  [q]uit  [p]olicy  [r]eroute  [m]esh  [l]og          │
└──────────────────────────────────────────────────────┘
```

### GUI (native facade face)

Dexterity itself is a facade app. Its GUI is a facade blueprint,
this means:
- The GUI is native (GTK, FLTK, terminal)
- The GUI works remotely (through the relay)
- The GUI is declarative (blueprint, not code)
- The GUI can be driven by an agent (AI face)

The Dexterity GUI shows:
- **Network map**: Visual graph of Dexterities and connections
- **Route table**: Active routes, latency, health
- **Policy editor**: Set routing rules
- **Health dashboard**: Real-time monitoring
- **Audit log**: Every routing decision, searchable

### Agent interface

Dexterity can be driven by an AI agent:

```
Agent → Dexterity: "Route app 'lights' through the fastest path"
Dexterity → Agent: "Routed through tokyo.dex (45ms, 0% loss)"

Agent → Dexterity: "What's wrong with the london connection?"
Dexterity → Agent: "london.dex has 2% packet loss, degraded"

Agent → Dexterity: "Reroute everything through tokyo"
Dexterity → Agent: "Done. 3 routes rerouted."
```

The agent interface is the same facade wire protocol. No special
API needed. The agent is just another face.

## Multi-hop relay

For complex networks, Dexterity chains relay through multiple hops.

### Chain topology

```
App (container)
  → Dexterity 1 (container host, public IP)
    → Dexterity 2 (internet relay)
      → Dexterity 3 (NAT gateway)
        → Face (home laptop)
```

Each Dexterity only knows its neighbors. The full path is negotiated
at connection time.

### Path negotiation

The facaded (or the first Dexterity in the chain) specifies the
relay chain:

```ini
[transport]
relay = quic://dex1.example.com:4433
relay_chain = quic://dex1.example.com:4433,quic://dex2.example.com:4433
```

Or Dexterity discovers the path automatically:

```
facaded A → Dexterity 1: "I need to reach facaded B"
Dexterity 1 → mesh: "Who can reach facaded B?"
Dexterity 3 → mesh: "I can, through Dexterity 2"
Dexterity 1 → facaded A: "Use chain: D1 → D2 → D3 → B"
```

### Chain healing

If a link in the chain breaks:

```
Before:  A → D1 → D2 → D3 → B
         (D2 detects: D3 is dead)

After:   A → D1 → D2 → D4 → D3 → B
         (D2 reroutes through D4)

Or:      A → D1 → D5 → B
         (D1 finds alternate path entirely)
```

The chain self-heals. The facadeds don't notice.

## WebSocket fallback

For networks that block UDP entirely (some corporate proxies),
Dexterity provides a TCP-based tunnel:

```
App ──WSS──→ Dexterity ──WSS──→ Face
```

Dexterity wraps QUIC packets in WebSocket frames. Same relay model,
different transport. NNG supports WebSocket natively.

The user configures fallback:

```ini
[transport]
prefer = quic
fallback = wss
```

Dexterity tries QUIC first, falls back to WebSocket if UDP is blocked.
The facadeds don't notice — same protocol, different transport.

## Configuration

### Minimal config

```ini
# dexterity.ini — minimal
[identity]
name = home-dex
listen = quic://0.0.0.0:4433

[peers]
# Known Dexterity peers
peer = tokyo.dex.example.com:4433
peer = london.dex.example.com:4433

[policy]
prefer = latency
max_hops = 3
```

### Full config

```ini
# dexterity.ini — full
[identity]
name = home-dex
listen = quic://0.0.0.0:4433
cert = /etc/dexterity/cert.pem
key = /etc/dexterity/key.pem
psk = s3cret-k3y-h3re

[peers]
peer = tokyo.dex.example.com:4433
peer = london.dex.example.com:4433
peer = home-pi.local:4433

# Auto-discovery
discovery = mdns
discovery = dns-srv:_facade-dex._udp.example.com

[policy]
prefer = latency
max_hops = 3
reroute_threshold = 100ms
reroute_loss_threshold = 5%
avoid = country:XX
require = dexterity:home-pi

[trust]
# Trust levels per peer
trust:home-pi = blind
trust:tokyo.dex = blind
trust:office-relay = audited

[gui]
# Enable TUI
tui = true
# Enable GUI (facade face)
gui = true
gui_blueprint = dexterity-dashboard

[db]
path = ~/.facade/dexterity/db.sqlite

[log]
path = ~/.facade/dexterity/log.txt
level = info
audit = true
```

## Security

### Threat model

| Threat | Mitigation |
|--------|-----------|
| Dexterity sees user data | E2E encryption by default |
| Dexterity forged by attacker | PSK/mTLS authentication |
| Dexterity logs sensitive data | Audit log configurable, user-controlled |
| Dexterity DDoS | Rate limiting per connection |
| Dexterity compromised | E2E encryption limits damage (can't see data) |
| Mesh poisoning | Peer authentication, gossip verification |

### Authentication

Dexterity authenticates connections using the same methods as facaded:

| Method | Status | Complexity | Security |
|--------|--------|------------|----------|
| Pre-shared key | ✅ Done | Low | Medium |
| Token | Proposed | Medium | Medium |
| mTLS | Proposed | High | High |

### Rate limiting

Dexterity limits connections per peer:

```ini
[rate_limit]
max_connections_per_peer = 10
max_bandwidth_per_peer = 10MB/s
max_packets_per_second = 1000
```

## Deployment topologies

### Home hub

```
┌──────────────────────────────────────────┐
│  Raspberry Pi                            │
│  ├── facaded (local apps + broker)       │
│  └── Dexterity (relay for remote access) │
│                                          │
│  Phone ←── WiFi ──→ Dexterity            │
│  Laptop ←── WiFi ──→ Dexterity           │
│  Cloud App ←── QUIC ──→ Dexterity        │
└──────────────────────────────────────────┘
```

### Cloud relay

```
┌──────────────────────────────────────────┐
│  Cloud VPS (public IP)                   │
│  └── Dexterity (relay mesh node)         │
│                                          │
│  Office facaded ←── QUIC ──→ Dexterity   │
│  Home facaded ←── QUIC ──→ Dexterity     │
│  Container facaded ←── QUIC ──→ Dexterity│
└──────────────────────────────────────────┘
```

### Mesh network

```
Dexterity Tokyo ←──→ Dexterity London
      ↑                    ↑
      │                    │
Dexterity Singapore ←──→ Dexterity Virginia

Each Dexterity serves local facadeds.
Mesh routes between regions.
```

## What needs to be built

| Piece | Effort | Notes |
|-------|--------|-------|
| QUIC relay (forward encrypted packets) | Medium | Core relay functionality |
| Connection matching (route facaded A to B) | Medium | Control plane protocol |
| Peer discovery (find other Dexterities) | Medium | mDNS, DNS SRV, gossip |
| Health monitoring (latency, loss, stability) | Small | Ping/pong protocol |
| Policy engine (allow/deny/prefer routes) | Medium | Simple rule engine |
| Reactive rerouting (switch paths on degradation) | Large | Path maintenance |
| Mesh gossip (share routing info) | Large | Gossip protocol |
| Handoff to direct connection | Medium | Negotiate direct path |
| WebSocket fallback | Medium | NNG WebSocket support |
| TUI (terminal interface) | Medium | ncurses or similar |
| GUI (facade face) | Medium | Blueprint + veneer/flint |
| Audit log | Small | SQLite logging |

## Phases

| Phase | What | Depends on |
|-------|------|-----------|
| Phase 1 | Basic QUIC relay (forward packets) | picoquic |
| Phase 2 | Connection matching (control plane) | Phase 1 |
| Phase 3 | Health monitoring | Phase 2 |
| Phase 4 | Policy engine | Phase 2 |
| Phase 5 | TUI | Phase 3 |
| Phase 6 | Handoff to direct connection | Phase 2 |
| Phase 7 | Peer discovery (mDNS, DNS SRV) | Phase 2 |
| Phase 8 | Reactive rerouting | Phase 3, 4 |
| Phase 9 | Mesh gossip | Phase 7, 8 |
| Phase 10 | WebSocket fallback | Phase 1 |
| Phase 11 | GUI (facade face) | Phase 5 |
| Phase 12 | Audit log | Phase 2 |

## Code location

`dexterity` code goes in `facade/src/dexterity/` — part of the facade
ecosystem, shares code with facaded (wire protocol, transport), but
builds as a separate binary.

Shared code with facaded:
- `com/wire.h` — wire protocol types and opcodes
- `com/transport.c` — transport abstraction
- `com/quic_transport.c` — QUIC transport (picoquic)

Dexterity-specific code:
- `dexterity/main.c` — entry, QUIC listener, event loop
- `dexterity/router.c` — connection matching, packet forwarding
- `dexterity/policy.c` — policy engine
- `dexterity/health.c` — health monitoring
- `dexterity/peer.c` — peer discovery and mesh gossip
- `dexterity/handoff.c` — direct connection negotiation
- `dexterity/db.c` — SQLite database
- `dexterity/tui.c` — terminal interface
- `dexterity/gui.c` — facade face interface
- `dexterity/audit.c` — audit logging
- `dexterity/config.c` — config parsing

## Open questions

1. **Control plane protocol**: What messages does Dexterity exchange
   with facadeds for routing? New opcodes? Or reuse existing ones?

2. **Mesh gossip protocol**: How do Dexterities share routing info?
   Custom protocol? Or reuse QUIC's multiplexing?

3. **Handoff timing**: When should Dexterity hand off to direct
   connection? Immediately? After a timeout? On user request?

4. **Trust verification**: How does Dexterity prove it's not lying
   about its capabilities? Can the user verify E2E encryption?

5. **GUI as facade app**: Should the Dexterity GUI be a separate
   facade app, or built into the Dexterity binary?

6. **Policy language**: Is INI config enough? Or do we need a
   more expressive policy language?

7. **Mesh size**: How many Dexterities can a mesh support before
   gossip overhead becomes a problem?

8. **Integration with facaded**: Does facaded need changes to
   support Dexterity? Or is it transparent?
