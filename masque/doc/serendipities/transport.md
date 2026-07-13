# Transport Layer Serendipities

The transport abstraction gives us things we didn't design for.
They fall out of the architecture.

## The protocol doesn't know about the network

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

## Transports compose

You can tunnel one transport inside another:

```
QUIC over SSH:    app → SSH tunnel → QUIC → broker
SSH over QUIC:    app → QUIC → SSH jump host → broker
QUIC over Tor:    app → Tor → QUIC → broker
```

The inner transport doesn't know about the outer one. Each layer
handles its own concern. This happens naturally because transports
are just ordered reliable byte streams.

## Graceful degradation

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

## Transparent connection migration

QUIC's connection ID is independent of IP address. When the user's
network changes (WiFi → 4G → hotel WiFi), the connection survives.

The application never knows. Vars keep flowing. Signals keep
arriving. The facade doesn't reconnect, doesn't replay state,
doesn't show a loading screen. It just works.

This falls out of QUIC's design, not ours. We get it for free
because our transport layer exposes it as "the fd is still valid."

## Automatic geographic routing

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

## Transport-specific identity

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

## Uniform message format across all transports

The same 5-byte header `[type][surface_id]` goes over UDS, QUIC,
SSH, WebSocket, Bluetooth, VSOCK. The message format never changes.

This means:
- **One set of parsing code** — works for all transports
- **One set of test fixtures** — test with UDS, deploy on QUIC
- **One set of debugging tools** — capture bytes from any transport
- **One set of documentation** — the wire protocol doc covers everything

## Firewall traversal is a transport concern, not a protocol concern

The application doesn't know about firewalls. The transport layer
handles it:

- QUIC uses UDP — might be blocked, falls back to relay
- SSH uses TCP/22 — almost always open
- WebSocket uses TCP/80/443 — always open

The application just says `masque://user@host:4433/service`. The
transport layer figures out how to get there. If the direct path
is blocked, it tries alternatives. The UI renders the same way
regardless.

## Encryption is free

QUIC encrypts everything (TLS 1.3, mandatory). SSH encrypts
everything (SSH protocol). The application never sees plaintext
on the wire.

Even UDS is secure — kernel-mediated, file permissions, no network
exposure. The only transport without encryption is VSOCK, which is
secure by hypervisor isolation.

The application doesn't need to implement encryption. The transport
handles it. The wire protocol is plaintext (for simplicity), but
the transport layer encrypts it before it hits the wire.

## The ops interface is the contract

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
