# Transports — Architecture, Requirements, and Candidates

> Status: Reference
> Date: 2026-07-13

## Architecture

Masque's comms stack has three layers:

```
Wire protocol    MSG_NEW_SURFACE, MSG_FACE_VAR, etc.
                 Opaque bytes. Transport-agnostic.
                 Defined in wire.h. Never changes.

Transport ops    server_init, server_send, client_connect, etc.
                 Abstraction in transport.h.
                 Each transport implements the same interface.

IPC backend      NNG pair sockets, picoquic, SSH tunnels, etc.
                 Carries the wire protocol over a specific medium.
                 Selected by URI scheme.
```

The wire protocol doesn't know about transports. Transports don't know
about the wire protocol. They meet at the transport ops interface.

## The transport ops interface

```c
/* Server-side */
typedef struct {
    const char *scheme;                          /* "unix", "quic", etc. */
    int  (*server_init)(transport_t *t, const char *uri, int flags);
    int  (*server_send)(transport_t *t, int client_handle, const void *data, size_t len);
    int  (*server_broadcast)(transport_t *t, const void *data, size_t len);
    int  (*server_get_event_fd)(const transport_t *t);
    ipc_event_t *(*server_read_event)(const transport_t *t);
    int  (*server_get_peer_pid)(transport_t *t, int client_handle, int *pid_out);
    void (*server_destroy)(transport_t *t);
} masque_server_ops_t;

/* Client-side */
typedef struct {
    const char *scheme;
    int  (*client_connect)(transport_t *t, const char *uri);
    int  (*client_send)(transport_t *t, const void *data, size_t len);
    int  (*client_get_event_fd)(const transport_t *t);
    ipc_event_t *(*client_read_event)(const transport_t *t);
    void (*client_destroy)(transport_t *t);
} masque_client_ops_t;
```

Every transport implements these ops. The event loop doesn't care which
transport it's polling — it just calls `server_get_event_fd()` and
polls that fd.

## Requirements for new transports

### 1. Must expose a file descriptor

This is the hard requirement. Our event loop is `poll()` on fds.

```c
int fd = transport->server_get_event_fd(transport);
// fd is passed to poll() in the main event loop
```

The transport must provide an fd that becomes readable when there's
an event (message received, client connected, client disconnected).
Without this, the transport can't integrate with the event loop.

How the transport gets this fd:
- Socket fd (TCP, UDP, UDS, VSOCK, Bluetooth) — natural fit
- Pipe or eventfd (for transports that don't have sockets) — sideband signal
- QUIC uses a self-pipe: picoquic's packet loop writes to a pipe when
  an event arrives, the event loop polls the pipe's read end

If the transport can't expose an fd, it can't be a transport.

### 2. Must deliver ordered, reliable byte streams

The wire protocol assumes messages arrive in order, complete. No
dropped packets, no reordering. TCP guarantees this. UDS guarantees
this. QUIC guarantees this (despite being UDP-based).

If the transport is unreliable (raw UDP, Bluetooth BLE), it must add
reliability on top. Or it's not suitable.

### 3. Must support the NNG pair model

NNG's pair socket is the foundation. One end sends, the other receives.
Bidirectional. No request/response, no pub/sub, no routing.

The transport must support this model:
- Server accepts connections from multiple clients
- Each client has a bidirectional byte stream to the server
- Messages are framed (NNG frames, or the transport frames itself)
- Server can send to any client, receive from any client

Transports that only support one direction (e.g., stdout/stdin piping)
don't work.

### 4. Must handle multiple concurrent connections

The server (masqued) handles many clients simultaneously. The transport
must support this without forking a process per connection.

Socket-based transports handle this naturally (accept + multiplex).
SSH tunnels would need one subprocess per connection (acceptable for
low connection counts).

### 5. Must support the event types

The transport must deliver these events through `server_read_event()`:

| Event | Meaning |
|-------|---------|
| `IPC_EVENT_CONNECT` | New client connected |
| `IPC_EVENT_DISCONNECT` | Client disconnected |
| `IPC_EVENT_MSG` | Message received from client |

If the transport can't distinguish connect/disconnect from messages,
it can't integrate properly.

### 6. Client identity (optional but valuable)

`server_get_peer_pid()` returns the PID of the connecting process.
This is how masqued computes app identity (`/proc/pid/exe` → name=hash).

UDS supports this via `SO_PEERCRED`. QUIC can't do this (remote
process). SSH can't do this (tunneled).

For remote transports, identity comes from the auth layer (PSK,
SSH keys, mTLS certs) rather than the transport layer. This is fine
— the transport reports -1 for PID, and auth handles identity.

## Existing transports

### UDS (NNG pair over Unix Domain Socket)

```c
// transport.c dispatches "unix://" → nng_server_ops
ipc_server_t *srv = ipc_server_init("unix:///path/to/sock", 0);
```

| Property | Value |
|----------|-------|
| Scheme | `unix://` |
| Speed | Fastest (kernel bypass, no network stack) |
| Scope | Same machine only |
| Auth | SO_PEERCRED (PID, UID, GID) |
| Encryption | None (kernel-mediated, secure by file permissions) |
| File descriptor | Yes (NNG's internal fd) |
| poll() compatible | Yes |
| Max connections | Hundreds |
| Reliability | Ordered, reliable |

The default. Used for all local communication.

### QUIC (picoquic)

```c
// transport.c dispatches "quic://" → quic_server_ops
masque_transport_t *t = transport_create("quic://0.0.0.0:4433");
```

| Property | Value |
|----------|-------|
| Scheme | `quic://` |
| Speed | Fast (UDP, 0-RTT resumption) |
| Scope | Network (any routable address) |
| Auth | PSK (done), mTLS (proposed) |
| Encryption | TLS 1.3 (mandatory) |
| File descriptor | Yes (self-pipe from picoquic event loop) |
| poll() compatible | Yes (via self-pipe) |
| Max connections | Hundreds |
| Reliability | Ordered, reliable (QUIC guarantees) |
| Connection migration | Yes (QUIC native) |
| Firewall | UDP (often blocked) |

The remote transport. Self-pipe pattern bridges picoquic's callback
model into our poll() event loop.

### SSH (proposed)

```c
// transport.c dispatches "ssh://" → ssh_client_ops
// Client-only: spawns ssh -L, connects to forwarded port
```

| Property | Value |
|----------|-------|
| Scheme | `ssh://` |
| Speed | Medium (TCP + SSH layer) |
| Scope | Network (any SSH-reachable host) |
| Auth | SSH keys, agent, passwords |
| Encryption | SSH protocol |
| File descriptor | Yes (forwarded socket fd) |
| poll() compatible | Yes |
| Max connections | Low (one SSH subprocess per tunnel) |
| Reliability | Ordered, reliable (TCP) |
| Connection migration | No (TCP socket) |
| Firewall | TCP port 22 (always open) |
| Server ops | None (client-only tunnel) |

The "just works" transport. No server changes needed — SSH tunnels
to the existing UDS/QUIC listener.

## Candidate transports

### WebSocket

```c
// NNG supports WebSocket natively
// transport.c dispatches "ws://" or "wss://" → ws_server_ops
```

| Property | Value |
|----------|-------|
| Scheme | `ws://`, `wss://` |
| Speed | Medium (HTTP upgrade + framing) |
| Scope | Network |
| Auth | None, or HTTP headers (token, cookies) |
| Encryption | TLS (wss://) |
| File descriptor | Yes (NNG's WebSocket transport exposes fd) |
| poll() compatible | Yes |
| Max connections | Hundreds |
| Reliability | Ordered, reliable (TCP underneath) |
| Connection migration | No |
| Firewall | Always works (HTTP/HTTPS port) |
| Browser support | Yes (every browser has WebSocket) |

**Why it matters:** WebSocket is the one transport that works everywhere.
Corporate proxies, HTTP load balancers, browsers, CDNs. If a device
has a web browser, it can talk WebSocket. For a web-based facade
(lightweight, no install), WebSocket is the path.

NNG already has WebSocket support. The implementation is adding the
transport ops wrapper, not writing a WebSocket stack.

**When to use:**
- Browser-based facades
- Corporate networks that block everything except HTTP/HTTPS
- CDN/proxy/load balancer in the path
- Fallback when QUIC and SSH aren't available

### VSOCK (virtio socket)

```c
// VM ↔ host communication
// transport.c dispatches "vsock://" → vsock_server_ops
```

| Property | Value |
|----------|-------|
| Scheme | `vsock://` |
| Speed | Fast (no network stack, hypervisor-mediated) |
| Scope | VM ↔ host only |
| Auth | CID (Context ID) identifies VM |
| Encryption | None (hypervisor-mediated, secure by isolation) |
| File descriptor | Yes (standard socket fd) |
| poll() compatible | Yes |
| Max connections | Hundreds |
| Reliability | Ordered, reliable |
| Connection migration | No |
| Firewall | N/A (hypervisor internal) |
| Requires | Linux, QEMU/Firecracker/KVM |

**Why it matters:** VMs are everywhere — cloud computing, containers
via Firecracker, Lambda, CI/CD isolation. VSOCK gives direct VM ↔ host
communication without going through the network stack. No IP address
needed, no NAT, no port mapping, no firewall rules.

The socket API is identical to TCP: `socket(AF_VSOCK, ...)`, `bind()`,
`listen()`, `accept()`, `send()`, `recv()`. It's a standard socket —
poll() works, NNG can use it directly.

**When to use:**
- App in VM, UI on host machine
- Cloud functions (Lambda, Firecracker)
- CI/CD runners in VMs
- Any case where the app is in a VM and the user is on the host

### Bluetooth / BLE

| Property | Value |
|----------|-------|
| Scheme | `bt://` |
| Speed | Slow (BLE: ~1 Mbps, Classic: ~3 Mbps) |
| Scope | Short range (~10-100m) |
| Auth | Pairing |
| Encryption | BLE secure connections |
| File descriptor | Yes (L2CAP socket) |
| poll() compatible | Yes |
| Max connections | Low (~7 for Classic, more for BLE) |
| Reliability | Depends on profile (RFCOMM is reliable) |
| Requires | BlueZ, hardware |

**Why it matters:** IoT, wearables, embedded devices. When there's no
WiFi and no network, Bluetooth is the only option. A masqued running
on an embedded device, UI on a phone.

**When to use:**
- Hardware devices without WiFi
- Wearables, sensors, actuators
- Proximity-based interaction

**Why to defer:** Niche use case. Low bandwidth. Complex pairing.
BlueZ API is painful. Wait until someone has a real embedded use case.

## Decision framework

When evaluating a new transport, ask:

### Does it have an fd for poll()?

If no → not suitable. The entire event loop depends on this.
Exception: the transport can provide a sideband pipe/eventfd, but
this adds complexity and latency.

### Is it ordered and reliable?

If no → the transport must add reliability, or it's not suitable.
The wire protocol assumes ordered, complete messages.

### Does it support bidirectional communication?

If no → not suitable. NNG pair sockets are bidirectional.
Half-duplex transports (some serial protocols) don't work.

### Does it support multiple concurrent connections?

If no → limited use. SSH tunnels (one subprocess per connection) are
acceptable for low counts. Bluetooth (7 connections max) is acceptable
for embedded. But the primary transports must handle hundreds.

### Can it identify the connecting process?

If yes → great, use it for identity (SO_PEERCRED on UDS).
If no → identity comes from the auth layer. Transport reports -1.

### What's the authentication model?

| Transport | Natural auth |
|-----------|-------------|
| UDS | SO_PEERCRED (PID/UID) |
| QUIC | PSK, mTLS |
| SSH | SSH keys |
| WebSocket | HTTP headers (token, cookies) |
| VSOCK | CID (VM identity) |
| Bluetooth | Pairing |

The transport's natural auth informs the auth layer. Don't fight it —
use what the transport gives you.

### What's the encryption model?

| Transport | Encryption |
|-----------|-----------|
| UDS | None (file permissions) |
| QUIC | TLS 1.3 (mandatory) |
| SSH | SSH protocol |
| WebSocket | TLS (wss://) or none (ws://) |
| VSOCK | None (hypervisor-mediated) |
| Bluetooth | BLE secure connections |

For remote transports, encryption is mandatory. Local transports (UDS,
VSOCK) are secure by isolation.

### What's the firewall profile?

| Transport | Port | Blocked? |
|-----------|------|----------|
| UDS | N/A | N/A (local) |
| QUIC | UDP:4433 | Sometimes |
| SSH | TCP:22 | Rarely |
| WebSocket | TCP:80/443 | Never |
| VSOCK | N/A | N/A (hypervisor) |
| Bluetooth | N/A | N/A (radio) |

If the transport's default port is commonly blocked, it needs a fallback
strategy (port hopping, relay, alternative transport).

## Transport selection

The user picks a transport via URI scheme. The system picks the right
ops from the dispatch table. No runtime negotiation.

```c
const char *scheme = transport_scheme(uri);  // "unix", "quic", "ssh"
const masque_server_ops_t *ops = transport_server_ops(uri);
```

Multiple transports can coexist. masqued can listen on UDS and QUIC
simultaneously. A facade can connect via SSH while another connects
via QUIC. The wire protocol is the same over all of them.

```
masqued
├── UDS listener    (local facades and apps)
├── QUIC listener   (remote facades and apps)
└── [future] WebSocket listener (browser facades)
```

## Adding a new transport

1. Implement `masque_server_ops_t` and/or `masque_client_ops_t`
2. Expose an fd via `server_get_event_fd()` / `client_get_event_fd()`
3. Implement `server_read_event()` to deliver CONNECT/DISCONNECT/MSG
4. Register in `transport.c`'s dispatch table
5. Add scheme parsing to `transport_scheme()`
6. Conditional compilation: `#ifdef HAVE_TRANSPORT_NAME`
7. Test: unit test the transport ops, integration test with masqued

Keep it simple. The transport is a pipe for bytes. Don't add protocol
logic, don't parse messages, don't manage sessions. That's the wire
protocol layer's job.

## Network layer serendipities

The transport abstraction gives us things we didn't design for.
They fall out of the architecture.

### The protocol doesn't know about the network

The wire protocol is opaque bytes over an ordered reliable stream.
It doesn't know if it's running over UDS, QUIC, SSH, WebSocket,
Bluetooth, or a carrier pigeon. It just sends and receives.

This means:
- **Test locally, deploy remotely** — same protocol over UDS in
  development, QUIC in production. No code changes.
- **New transports need zero protocol changes** — implement the ops
  interface, register in the dispatch table. Done.
- **Protocol debugging is transport-independent** — capture the wire
  bytes, analyze them. Doesn't matter which transport carried them.

### Transports compose

You can tunnel one transport inside another:

```
QUIC over SSH:    app → SSH tunnel → QUIC → broker
SSH over QUIC:    app → QUIC → SSH jump host → broker
QUIC over Tor:    app → Tor → QUIC → broker
```

The inner transport doesn't know about the outer one. Each layer
handles its own concern. This happens naturally because transports
are just ordered reliable byte streams.

### Graceful degradation

If QUIC is blocked (UDP firewall), fall back to SSH. If SSH is
blocked, fall back to WebSocket. If WebSocket is blocked, fall
back to TCP+TLS. Same application code on all of them.

```
Try QUIC → fails (UDP blocked)
Try SSH  → fails (port 22 blocked)
Try WSS  → succeeds (HTTPS always works)
```

The facade tries transports in order of preference. The user doesn't
notice. The UI renders the same way.

### Transparent connection migration

QUIC's connection ID is independent of IP address. When the user's
network changes (WiFi → 4G → hotel WiFi), the connection survives.

The application never knows. Vars keep flowing. Signals keep
arriving. The facade doesn't reconnect, doesn't replay state,
doesn't show a loading screen. It just works.

This falls out of QUIC's design, not ours. We get it for free
because our transport layer exposes it as "the fd is still valid."

### Automatic geographic routing

With the relay mesh, users naturally connect to the nearest broker.
No explicit routing configuration. No load balancer. No DNS
geo-routing.

```
User in Tokyo → connects to Tokyo edge broker (2ms)
User in London → connects to London edge broker (2ms)
User in Virginia → connects to origin broker (2ms)
```

The mesh self-organizes. Users find the nearest broker. State
propagates from origin to edges. This happens because the relay
mesh is a peer network — messages flow along the shortest path.

### Transport-specific identity

Each transport provides identity in its own way:

| Transport | Identity | How |
|-----------|----------|-----|
| UDS | Process PID/UID | SO_PEERCRED |
| QUIC | TLS certificate | mTLS |
| SSH | SSH key fingerprint | SSH auth |
| WebSocket | HTTP header | Token/cookie |
| VSOCK | VM CID | Hypervisor |

The auth layer doesn't need to implement all of these. It uses
what the transport provides. UDS gives PID for free. QUIC gives
certificates for free. SSH gives key fingerprints for free.

The identity model adapts to the transport. Local apps are
identified by PID (strong, kernel-enforced). Remote users are
identified by certificate or key (strong, cryptographically
verified). The broker doesn't need to choose one model — it
uses whatever the transport gives it.

### Uniform message format across all transports

The same 5-byte header `[type][surface_id]` goes over UDS, QUIC,
SSH, WebSocket, Bluetooth, VSOCK. The message format never changes.

This means:
- **One set of parsing code** — works for all transports
- **One set of test fixtures** — test with UDS, deploy on QUIC
- **One set of debugging tools** — capture bytes from any transport
- **One set of documentation** — the wire protocol doc covers everything

### Firewall traversal is a transport concern, not a protocol concern

The application doesn't know about firewalls. The transport layer
handles it:

- QUIC uses UDP — might be blocked, falls back to relay
- SSH uses TCP/22 — almost always open
- WebSocket uses TCP/80/443 — always open

The application just says `masque://user@host:4433/service`. The
transport layer figures out how to get there. If the direct path
is blocked, it tries alternatives. The UI renders the same way
regardless.

### Encryption is free

QUIC encrypts everything (TLS 1.3, mandatory). SSH encrypts
everything (SSH protocol). The application never sees plaintext
on the wire.

Even UDS is secure — kernel-mediated, file permissions, no network
exposure. The only transport without encryption is VSOCK, which is
secure by hypervisor isolation.

The application doesn't need to implement encryption. The transport
handles it. The wire protocol is plaintext (for simplicity), but
the transport layer encrypts it before it hits the wire.

### The ops interface is the contract

The transport ops interface is the only contract between the
transport layer and the rest of the system. If a transport
implements the ops correctly, everything works:

```c
server_init, server_send, server_broadcast,
server_get_event_fd, server_read_event,
server_get_peer_pid, server_destroy,

client_connect, client_send,
client_get_event_fd, client_read_event,
client_destroy
```

That's 12 functions. Implement them for any transport, and the
transport works with masqued, the bind library, the face library,
the broker, the relay mesh, everything.

This is the power of a clean interface. The transport layer is
a plugin system. New transports are plugins. The rest of the
system doesn't change.
