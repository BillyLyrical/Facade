# sasquatch — Apache httpd for Masque

> Status: Proposal
> Date: 2026-07-13
> Builds on: `proxy.md`, `browsing.md`, `scale.md`, `transports.md`
> Related: `proxy.md` (transport, handoff, relay, security)

## What it is

sasquatch is a standalone server for remote masque services. It's
for apps on machines you don't own, where you don't control masqued.

**Note:** `masque://` is one way to do remote connects, but not the only
way. Other remote patterns exist (direct QUIC, SSH tunnels, relay
chains) — see `proxy.md` for transport architecture. sasquatch is the
server that enables any of these remote patterns.

**Local = native GUI** (you own the machine):
```
App → masqued → Facade
```

**Remote = web** (you don't own the machine):
```
Facade → masqued → QUIC → sasquatch → App
```

Users use both. Like native apps and web apps.

## Why sasquatch exists

masqued is the user's agent and shield. It manages local sessions,
spawns facades, handles UDS connections. But masqued is designed for
one user on one machine.

**Note:** masqued can sorta do all this anyway. It already has QUIC support,
session management, spawn logic, and can handle multiple connections.
sasquatch is really about:
1. **Security isolation** — masqued stays local, sasquatch faces the internet
2. **Service-oriented** — named services with directory-based config
3. **Multi-user** — many concurrent sessions, not just one user
4. **Scale** — designed for rack/cloud deployments

When you want to serve apps over the network — to phones, to other
machines, to teams — you need a sasquatch.

| masqued | sasquatch |
|---------|-----------|
| Local agent | Remote server |
| UDS only | QUIC + UDS/TCP |
| One user | Many users |
| Never exposed | Internet-facing |
| Spawns facades | Spawns apps |
| User's machine | Rack of servers |

## Code location

`sasquatch` code goes in `masque/src/sasquatch/` — part of the masque
ecosystem, shares code with masqued, but builds as a separate binary.

## Architecture

### Local (default, unchanged)

```
App → masqued → Facade
```

Everything works over UDS. No sasquatch needed.

### Remote (sasquatch)

```
┌─────────────────────────────────────────────────────┐
│  sasquatch server (remote, optional)                │
│                                                     │
│  QUIC listener (:54321)                              │
│       │                                             │
│       ├── service registry (directory scan)         │
│       │                                             │
│       ├── session manager                           │
│       │     ├── session 1: lights-app (pid 1234)    │
│       │     ├── session 2: thermostat (pid 1235)    │
│       │     └── session 3: dashboard (pid 1236)     │
│       │                                             │
│       └── UDS/TCP sockets for app connections       │
│             ├── /run/sasquatch/1/app.sock           │
│             ├── /run/sasquatch/2/app.sock           │
│             └── /run/sasquatch/3/app.sock           │
│                                                     │
└─────────────────────────────────────────────────────┘
         │
         ▼
     masqued (user's agent/shield)
         │
         ▼
     Facade (rapture/veneer/etc.)
```

## Connection flow

### Relay mode (masqued stays in path)

```
1. Facade → masqued (UDS) — via --masqued-socket
2. masqued → sasquatch (QUIC) — masqued proxies
3. sasquatch looks up service, spawns app
4. App → sasquatch (UDS/TCP, local to server)
5. Messages: facade ↔ masqued ↔ sasquatch ↔ app
```

Facade only needs `--masqued-socket`. masqued handles the remote.

### Direct mode (handoff, later)

```
1. Facade → masqued (UDS) — via --masqued-socket, initial setup
2. masqued → sasquatch (QUIC) — setup, get sasquatch URI
3. masqued → facade: "here's sasquatch's QUIC address"
4. Facade → sasquatch (QUIC) — via --connect masque://...
5. Messages: facade ↔ sasquatch ↔ app (no masqued)
```

Facade needs both flags:
- `--masqued-socket` — for local masqued (initial setup, auth)
- `--connect masque://...` — for remote sasquatch (data path)

**Start with relay mode. Add direct mode later.**

## Service discovery

sasquatch scans service directories on startup. Each subdirectory
is a service. When masqued connects, it queries "what services do you
have?" and caches the list.

```
~sasquatch/services/
├── lights/
│   ├── config
│   └── blueprint.masque
├── thermostat/
│   ├── config
│   └── blueprint.masque
└── dashboard/
    ├── config
    └── blueprint.masque
```

## Directory layout

**Note:** These are suggestions. Paths are configurable. Let the
community/unix-greybeard decide what works best for their deployment.

```
~sasquatch/                        # Home directory (sasquatch user owns everything)
├── config                         # Global server config
├── certs/
│   ├── server.pem                 # TLS certificate
│   └── server-key.pem             # TLS private key
├── services/                      # Service directories
│   ├── lights/
│   │   ├── config                 # Service config
│   │   └── blueprint.masque       # Optional blueprint
│   ├── thermostat/
│   │   ├── config
│   │   └── blueprint.masque
│   └── dashboard/
│       ├── config
│       └── blueprint.masque
├── run/                           # Runtime state (PID files, sockets)
│   └── sasquatch.pid
└── log/
    └── sasquatch.log
```

## Config format

```ini
; ~sasquatch/config
[sasquatch]
port = 54321
cert = ~sasquatch/certs/server.pem
key = ~sasquatch/certs/server-key.pem
psk = s3cret-k3y                ; optional pre-shared key
log = ~sasquatch/log/sasquatch.log
max_sessions = 4096
socket_dir = ~sasquatch/run      ; where UDS sockets live

; ~sasquatch/services/lights/config
[service]
mode = heavy                    ; heavy = one app per facade
app = /usr/local/bin/lights-app
args = --config /etc/lights.conf
blueprint = blueprint.masque    ; optional, relative to service dir
timeout = 30                    ; spawn timeout in seconds
```

## Service modes

### v0.1: Heavy mode only

One app per facade connection. Full isolation. Simple to implement.

```
Facade A ←→ sasquatch ←→ App A
Facade B ←→ sasquatch ←→ App B
```

### Later: Light mode

One app instance, many facades share it. Requires thread-safe bind lib.

```
Facade A ─┐
Facade B ─┼→ sasquatch ←→ App (single)
Facade C ─┘
```

### Later: Static mode

No app. Broker serves blueprint directly. Trivial to add.

```
Facade ←→ sasquatch ←→ (blueprint only)
```

## Wire protocol

Same as masqued. sasquatch reuses the masque wire protocol:
- `[uint8 msg_type][uint16 surface_id][payload...]`
- Same opcodes: HELLO, REGISTER, NEW_SURFACE, VAR, SIGNAL, etc.
- sasquatch is a transparent relay — it doesn't interpret messages

## What sasquatch does

**Like Apache, it's a server.** It:
- Listens on a port
- Accepts connections
- Serves content (app processes)
- Config-driven
- Handles many concurrent sessions

**What it does NOT do:**
- No masqued involvement (sasquatch is standalone)
- No blueprint parsing (apps do that)
- No widget rendering (facades do that)

## Transports

sasquatch uses transport abstraction for flexible app communication:
- **UDS** — for same-machine apps (fast, simple)
- **TCP** — for apps on different machines (containers, VMs)
- **QUIC** — for remote clients (masqued/facades)

For remote clients (masqued → sasquatch), QUIC is the primary transport.
For app communication (sasquatch → apps), use transport abstraction.

See `transports.md` for the transport architecture.

## Scalability

UDS is fine for single-server deployments. For cloud/rack:
- Apps might be in containers on different machines
- Need TCP/QUIC for cross-machine communication
- Use transport abstraction for flexible app communication

See `scale.md` for horizontal scaling architecture.

## Files to create

```
masque/src/sasquatch/
├── plan.md
├── Makefile
├── sasquatch.h        # Types (session, service, config)
├── main.c             # Entry, QUIC listener, event loop
├── service.c          # Service directory scan + lookup
├── session.c          # Session table, spawn, relay, cleanup
├── config.c           # Config parsing (INI)
├── relay.c            # Message relay (QUIC ↔ UDS/TCP)
└── log.c              # Logging
```

## Build dependencies

- picoquic (QUIC transport, remote side)
- picotls (TLS)
- libmasque-face.so (for wire protocol types)
- libipc.a (for UDS between sasquatch and apps, local side)
- libtransport.a (for transport abstraction, flexible app communication)
- pthread

## What needs to change in masqued

masqued needs a proxy path: when it sees a `masque://` URI, it
connects to the remote sasquatch via QUIC and proxies the session.

- `com/uri.h` — **new** — URI parser for `masque://`
- `masqued/session.c` — add `session_connect_remote()` path
- `masqued/masqued.c` — handle `--connect masque://` flag

## What needs to change in facades

For direct mode (later), facades need a `--connect` flag:
- `--masqued-socket <uri>` — connect to local masqued (existing)
- `--connect masque://user@host:port/service` — connect to remote sasquatch (new)

For v0.1 (relay mode), no facade changes needed.

## v0.1 scope

- Heavy mode only
- Directory-based service discovery
- Session relay (QUIC ↔ UDS/TCP)
- App spawn + cleanup
- Basic config parsing
- No auth, no caching, no admin API

## Verification

```bash
# 1. Create a service
mkdir -p ~sasquatch/services/test
cat > ~sasquatch/services/test/config << 'EOF'
[service]
mode = heavy
app = /path/to/test-app
timeout = 10
EOF

# 2. Start sasquatch
sasquatch --config /etc/sasquatch/config

# 3. Connect with facade (via masqued proxy)
rapture --masqued-socket /path/to/masqued.sock --session-id 1

# 4. Verify: widget tree appears, signals work
```
