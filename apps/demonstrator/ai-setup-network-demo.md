# AI setup: Facade two-host network demo

> **Tier 3 option.** The audience default is **Tier 1: copy payload**
> yourself (see `apps/demonstrator/StageC.md`). Use this file when you want an
> agent to run Tier 1 or Tier 2 for you. The demonstrator guide never
> copies or ssh's — you (or this agent) do the work.

You are setting up a Facade network demo on two machines. The goal: an app runs on **host B**, its window renders on **host A** via QUIC. Each host runs its own `facaded`; the brokers talk to each other over QUIC + PSK. Apps and faces never cross the network directly — only broker-to-broker.

**Letters** (same as `StageC.md`): **A = face side** (window here), **B = app side** (`hello` here).

## Facade's AI controls

Facade ships first-class CLI tools for agents — both speak one JSON object per stdin line, one JSON reply per line on stdout:

- **`facade-acme`** (`~/bin/facade-acme`) — the **bind/logic seat**: host your own blueprint as an app, `set` vars, read `signals`. This is how you'd drive a demo app programmatically. Docs: `facade/doc/facade_acme.md`; agent tips: `apps/facade-acme/ai-acme-advice.md`.
- **`facade-ctl`** (`~/bin/facade-ctl`) — the **face-seat inspector/driver**: connect to facaded's FACE socket, list live sessions, take a session's seat, read the real widget tree, fire signals like a button would, then release. `facade-ctl sessions` is how you verify the demo worked (peer surfaces show `peer://` URIs). Docs: `facade/doc/facade_ctl.md`; agent tips: `faces/facade-ctl/ai-ctl-advice.md`.

Use these instead of grepping logs or poking SQLite when you need to check state or drive the demo.

## What you need from the user

Before starting, ask:

1. **How many machines do you have?** If two: get both IPs (A and B). If one: offer the single-host variant below.
2. **Which host are you on right now?** (A or B)
3. **Do both hosts have the Facade repo cloned and built?** If not, which one do you want to set up first?

If the user says "just do it" — assume they are on host A (face side), ask for B's IP, and proceed.

## Single-host variant (two users, one machine)

If the user only has one machine, they can still test the full peer path with two users:

1. Create a second user if needed: `sudo useradd -m otheruser` (or use an existing one).
2. Copy known-good binaries into the second user's home:
   ```bash
   # As root or with sudo, from host A's repo:
   cp facade/src/broker/facaded /home/otheruser/bin/
   cp faces/veneer/veneer /home/otheruser/bin/
   cp apps/hello/hello /home/otheruser/bin/
   cp facade/lib/*.so /home/otheruser/.facade/lib/
   chown -R otheruser:otheruser /home/otheruser/bin /home/otheruser/.facade
   ```
3. As `otheruser`, run `tools/setup.sh` to create config/db/systemd unit.
4. Configure peer on both users (same as steps 3–4 below, but with `FACADE_HOME=/home/otheruser/.facade` for the second user).
5. Start facaded for both users, run hello as one, check the window appears via the other's veneer.

This proves the peer code works end-to-end (real QUIC handshake, real wire, real deny-by-default) without needing a second physical machine. It doesn't prove physical network separation — but that's not what we're testing here.

## Assumptions

- Both hosts: same architecture (x86_64), same OS version (or close enough that dynamically linked binaries work).
- Both hosts can reach each other on the LAN (no firewall blocking UDP 4433).
- Host A has a display (X11 or Wayland) — it will render the window.
- A shared secret (PSK) will be used for QUIC auth. Generate one or use `change-me-demo-psk` for a demo.

## Step 1: Build on both hosts (if needed)

On each host, from the repo root:

```bash
make -C facade/src/broker    # facaded + libfacade-broker.so
make -C facade/src/face      # libfacade-face.so
make -C faces/veneer         # veneer (GTK3 face binary)
make -C apps/hello           # hello (test app)
```

Or if the repo is already built: `tools/update.sh` on each host.

## Step 2: Generate certs (one host only)

On **either** host (we'll copy to both):

```bash
FACADE_HOME=/tmp/facade-certs tools/quic_certs.sh
# Creates /tmp/facade-certs/certs/{cert,key}.pem
```

Copy `cert.pem` and `key.pem` to `~/.facade/certs/` on **both** hosts:

```bash
mkdir -p ~/.facade/certs
cp /tmp/facade-certs/certs/*.pem ~/.facade/certs/
```

(If the certs are already at `~/.facade/certs/` from a previous setup, skip this.)

## Step 3: Configure host A (face side — listens)

Edit `~/.facade/config` on **host A**:

```ini
[transport]
quic_listen = quic://<HOST_A_IP>:4433
quic_cert   = /home/<user>/.facade/certs/cert.pem
quic_key    = /home/<user>/.facade/certs/key.pem
quic_psk    = <SHARED_PSK>

[peers]
share = *
```

Replace `<HOST_A_IP>` with host A's LAN IP, `<user>` with the actual username, `<SHARED_PSK>` with your chosen secret.

## Step 4: Configure host B (app side — dials)

Edit `~/.facade/config` on **host B**:

```ini
[transport]
quic_psk = <SHARED_PSK>

[peers]
peer  = quic://<HOST_A_IP>:4433
share = hello
```

The PSK must match host A's. `share = hello` means only the `hello` app crosses the wire (use `*` to allow all).

## Step 5: Start facaded on both hosts

On **host A** first (it listens):

```bash
systemctl --user restart facaded
# Or if no systemd: ~/.facade/facaderade restart
```

Check it's up:

```bash
tools/logs.sh facaded | tail -5
# Should show "quic_listen" or similar peer line
```

On **host B**:

```bash
systemctl --user restart facaded
```

## Step 6: Run the demo

On **host B**, start the hello app:

```bash
apps/hello/hello --blueprint apps/hello/hello.face
```

The window should appear on **host A's** display, rendered by veneer. Host B's terminal will show the wire activity (var/signal messages crossing the peer link).

## Verification

On host B, check the log for peer activity:

```bash
grep "share→peer" ~/.facade/log/facaded.log | tail -3
```

You should see lines confirming the hello app's surface crossed to host A.

On host A, check that veneer spawned:

```bash
pgrep -a veneer
```

## Troubleshooting

| Symptom | Fix |
|---------|-----|
| facaded refuses to start on A | `quic_psk` is empty — set it in `[transport]` |
| "connection refused" from B | A's facaded isn't running, or firewall blocks UDP 4433 |
| Window doesn't appear on A | Check `~/.facade/log/facaded.log` on A for spawn errors; ensure veneer is in `~/bin/` and registered (`sqlite3 ~/.facade/db/facade.db 'SELECT id,path FROM faces;'`) |
| "no non-loopback address" | Both hosts must have a real LAN IP (not just 127.0.0.1) |

## What this proves

- App on B, window on A — same Facade wire as local.
- Broker-to-broker QUIC with TLS 1.3 + PSK.
- Deny-by-default: only `share`d apps cross; empty share = nothing crosses.
- Each side talks only to its own facaded over local UDS.

## What this does NOT prove

- Multi-user identity, per-principal keys, revocation, mTLS PKI.
- Production remote-access or multi-tenant product.
- NAT traversal, broker mesh, or discovery.
- Faces or apps dialing across the network on their own.

For the full design and open questions: `facade/doc/network.md`. For the wire protocol one-pager: `facade/doc/demo_peer.md`.
