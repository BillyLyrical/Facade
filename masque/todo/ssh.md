# SSH — Transport, Auth, and Remote Management

> Status: Proposal
> Date: 2026-07-13
> Related: `proxy.md`, `session_model.md`

## Why SSH

SSH is everywhere. Every server, every developer machine, every CI/CD
system. It's already configured, already trusted, already allowed
through firewalls. Port 22 is the one port that's always open.

Masque can use SSH for more than just transport. SSH gives us:

| Use | What | SSH feature |
|-----|------|-------------|
| Transport | Tunnel masque protocol through firewalls | Port forwarding |
| Auth | Authenticate users without PSK or mTLS | SSH keys |
| Remote start | Launch masqued or apps on remote machines | Remote execution |
| File transfer | Deploy blueprints, configs, translations | scp/sftp |
| Multi-hop | Reach machines behind multiple NATs/firewalls | ProxyJump |
| Agent forwarding | Auth without exposing private keys | SSH agent |

## SSH as transport

### Client-side tunnel

SSH tunnels masque's existing wire protocol. The server side doesn't
change — masqued still listens on UDS or QUIC. The SSH transport is
client-only.

```
Client (facade/app)                    Remote host
┌─────────────────┐                   ┌──────────────┐
│ facade          │                   │ masqued      │
│  ↓              │                   │  ↑           │
│ ssh_transport   │── SSH tunnel ────→│  UDS/QUIC    │
│  ↓              │   (port forward)  │  listener    │
│ UDS/QUIC        │                   │              │
│ protocol        │                   │              │
└─────────────────┘                   └──────────────┘
```

The SSH transport opens an SSH connection and requests TCP port
forwarding to the remote masqued's listener. The masque protocol
flows through the tunnel. SSH handles encryption, auth, and
firewall traversal.

### URI scheme

```
ssh://user@host:4433/service
```

| Part | Meaning |
|------|---------|
| `ssh://` | Use SSH transport |
| `user` | SSH username (maps to SSH key or password) |
| `host` | Remote host (resolves via `~/.ssh/config`) |
| `:4433` | Remote masqued port (forwarded through SSH) |
| `/service` | Service name (passed to broker) |

The transport layer resolves `ssh://` to an SSH tunnel, then
connects to the forwarded port using the underlying protocol.

### Implementation

Client-only. No SSH server needed in masqued.

| File | What |
|------|------|
| `com/ssh_transport.h` | SSH client ops declaration |
| `com/ssh_transport.c` | New file. Spawn `ssh -L` subprocess, read from forwarded port. |
| `com/transport.c` | Add `ssh_client_ops` to dispatch table. |
| `com/Makefile` | Conditional: `HAVE_SSH` if `ssh` binary exists. |

The implementation is simple:
1. Parse `ssh://user@host:port` URI
2. Spawn `ssh -L local_port:host:port user@host`
3. Connect to `localhost:local_port` using NNG (UDS or TCP)
4. masque protocol flows through the tunnel
5. On disconnect, kill the SSH subprocess

No libssh dependency. Just the `ssh` binary that's already installed.

### SSH config integration

SSH reads `~/.ssh/config` automatically. The user's existing
configuration works:

```
# ~/.ssh/config
Host home
    HostName 192.168.1.5
    User alice
    IdentityFile ~/.ssh/id_ed25519

Host office
    HostName office.example.com
    User alice
    ProxyJump jump.example.com
```

Then:

```bash
rapture masque://home:4433/lights
# SSH resolves "home" → 192.168.1.5, uses id_ed25519 key
```

ProxyJump works automatically — SSH handles multi-hop through
bastion hosts. The masque client doesn't need to know the topology.

## SSH as auth

SSH keys can replace PSK for authentication. The broker verifies the
SSH key instead of a shared secret.

### How it works

1. Facade connects via SSH transport
2. SSH authenticates with key (or agent)
3. Broker checks the SSH key against an allowlist
4. If allowed, session proceeds normally

```ini
# Broker config
[service:lights]
auth = ssh
ssh_keys = /etc/masque/authorized_keys
```

The `authorized_keys` file is the same format as `~/.ssh/authorized_keys`.
The broker extracts the key fingerprint from the SSH handshake and
checks it against the file.

### Advantages over PSK

| Property | PSK | SSH keys |
|----------|-----|----------|
| Shared secret | Yes (everyone uses same key) | No (per-user keys) |
| Revocation | Change the PSK (breaks everyone) | Remove one key |
| Audit | Can't tell who connected | Key fingerprint identifies user |
| Key management | Manual | SSH agent, ssh-keygen, existing tooling |
| Infrastructure | None | Already set up |

### Advantages over mTLS

| Property | mTLS | SSH keys |
|----------|------|----------|
| Setup | Generate CA, sign certs, distribute | Already done |
| Tooling | openssl, certbot | ssh-keygen, ssh-agent |
| Rotation | Cert expiry, renewal scripts | ssh-keygen, copy key |
| Complexity | High | Low |

SSH keys hit the sweet spot: per-user identity, easy revocation,
existing tooling, no PKI infrastructure needed.

## SSH for remote execution

### Start masqued remotely

```bash
ssh user@host "MASQUE_HOME=/opt/masque masqued &"
```

Or via the transport layer:

```bash
rapture --connect ssh://user@host:4433/lights --start-remote
```

The facade SSHes to the host, starts masqued if it's not running,
then connects. Useful for one-shot deployments or development.

### Start apps remotely

```bash
ssh user@host "MASQUE_HOME=/opt/masque /usr/bin/myapp &"
```

The app registers with the remote masqued. The facade connects via
SSH tunnel. Full round-trip without touching the remote shell.

### Remote management via SSH

Groucho could SSH to remote masqued instances and send admin commands:

```
Groucho → SSH tunnel → remote masqued → CMD_SWITCH_FACADE
```

The admin panel manages multiple masqued instances across machines.
Each is a `ssh://` URI in the service list.

## SSH for file transfer

### Deploy blueprints

```bash
scp blueprint.masque user@host:~/.masque/bluelights/
```

Or via the transport layer: the broker could pull blueprints from
the user's machine over SFTP when a service is registered.

### Deploy configs

```bash
scp config user@host:~/.masque/config
```

### Sync translations

```bash
rsync -av i18n/ user@host:~/.masque/i18n/
```

These aren't masque protocol features — they're deployment patterns.
But SSH makes them trivial.

## SSH ProxyJump for multi-hop

```
User → bastion → internal network → masqued
```

SSH ProxyJump handles this natively:

```bash
rapture masque://user@internal-host:4433/lights
```

With `~/.ssh/config`:

```
Host internal-host
    HostName 10.0.0.5
    ProxyJump bastion.example.com
```

The transport layer just uses `ssh -J bastion internal-host`.
SSH handles the multi-hop. The masque protocol doesn't know or care.

This replaces the need for multi-hop relay in many cases. SSH is
the relay.

## SSH vs QUIC

| Property | QUIC | SSH |
|----------|------|-----|
| Encryption | TLS 1.3 | SSH protocol |
| Auth | PSK, mTLS | Keys, agent, passwords |
| Firewall | UDP (often blocked) | TCP port 22 (always open) |
| Performance | Better (UDP, 0-RTT) | Worse (TCP, extra layer) |
| Connection migration | Yes | No |
| Server needed | Yes (picoquic) | No (just sshd, already there) |
| Setup | Needs certs or PSK | Already configured |
| Multiplexing | Native (QUIC streams) | No (one tunnel per connection) |
| Availability | Needs picoquic | ssh binary exists everywhere |

SSH is the "just works" transport. QUIC is the "fast" transport.
Use SSH when QUIC isn't available. Use QUIC when performance matters.

### When to use SSH

- Firewalls block UDP (corporate, hotels, airports)
- Remote host has SSH but no masqued QUIC listener
- Existing SSH infrastructure (bastion hosts, jump boxes)
- Quick setup (no certs, no PSK distribution)
- Container/VM access (SSH is usually available, UDP often isn't)
- Multi-hop networks (ProxyJump)

### When to use QUIC

- Performance-critical (real-time dashboards, audio/video control)
- Connection migration needed (WiFi → 4G)
- High connection count (QUIC multiplexes, SSH doesn't)
- Already have QUIC infrastructure

## What needs to be built

| Piece | Effort | Notes |
|-------|--------|-------|
| SSH transport (client-side tunnel) | Small | New file, ~200 lines |
| `ssh://` scheme in transport dispatch | Small | Add to transport.c |
| SSH config integration | None | ssh reads ~/.ssh/config automatically |
| SSH key auth | Medium | Broker checks key fingerprint against allowlist |
| Remote execution (`--start-remote`) | Medium | SSH + exec |
| Groucho remote management | Medium | Admin panel with ssh:// targets |

## Phase mapping

| Phase | What |
|-------|------|
| SSH transport | `com/ssh_transport.c`, client-side tunnel |
| SSH key auth | Broker-side key verification |
| SSH remote execution | `--start-remote` flag on facades |
| SSH management | Groucho panel for remote masqued instances |
