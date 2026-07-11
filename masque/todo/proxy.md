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

### 3. Multi-machine music FX rack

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

### 4. Home automation

Smart home app runs on a hub. UI renders on wall panels, phones,
tablets. Temperature sensors, door locks, lights — all connected
through masqued. QUIC ensures reliable communication even over WiFi.

### 5. Shared screen — multiple users, one surface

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

## What Doesn't Change

- **Wire protocol**: identical over UDS and QUIC
- **App API**: `masque_bind_*` functions don't change
- **Facade API**: `masque_face_*` functions don't change
- **Blueprint format**: identical
- **Widget set**: identical
- **Hot reload**: already transport-agnostic (MSG_RECONNECT carries a URI)

NNG does the heavy lifting. We just need to configure it.

## What Needs to Change

### masqued

1. Add QUIC listener configuration (`quic_listen` in config)
2. Add authentication handshake for remote connections
3. Add remote access control (allowlist)
4. Forward messages between local and remote transports (NNG does this)

### Bind library

5. Support `quic://` URIs in `masque_bind_connect()`
6. No other changes — the library is already transport-agnostic

### Face library

7. Support `quic://` URIs in `masque_face_connect()`
8. No other changes

### Config

9. `quic_listen` — masqued's QUIC listen address
10. `quic_key` — pre-shared key for authentication
11. `remote` section — allowlist of authorized remote connections

### Security (v2)

12. mTLS support — per-device certificates
13. Certificate management — generate, rotate, revoke
14. Audit logging — who connected when, from where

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

### Phase 5: Access control

13. Add remote allowlist to config
14. Add groucho panel for managing remote access
15. Audit logging for remote connections

### Phase 6: Production security

16. mTLS support
17. Certificate management
18. Key rotation
