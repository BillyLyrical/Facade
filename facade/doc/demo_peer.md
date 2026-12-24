# Peer demo one-pager (QUIC LAN)

> **Audience:** someone running or reviewing the multi-host demo.  
> **Status:** green path = `test/quic/test_net.sh` (N4, no root/netns).  
> **Full design / auth open questions:** [`network.md`](network.md).  
> **Logs:** [`debug_logs.md`](debug_logs.md) only — not a session journal.

## What this proves

App on **host B**, face on **host A**, same Facade wire as local. Each side talks **only to its own** facaded over local UDS. Brokers talk to each other over **configured QUIC** (TLS 1.3 + shared PSK).

**Letters** (same as [`StageC.md`](../../apps/demonstrator/StageC.md)):
**A = face side** (window here), **B = app side** (`hello` here).

```text
  host A                              host B
  ┌─────────────────────┐             ┌─────────────────────┐
  │        face (mock / │             │ app (hello)         │
  │        veneer)      │             │   │ UDS bind        │
  │        ▲ UDS face   │             │   ▼                 │
  │ facaded A ──────────┼── QUIC ─────┼── facaded B         │
  │   quic_listen=…:4433│  + PSK      │   peer=quic://A:4433│
  │   share = *         │             │   share = hello     │
  └─────────────────────┘             └─────────────────────┘
```

**One broker per `user@host`.** Clients never dial `quic://`. Remote = broker↔broker only.

## Ports and endpoints

| Thing | Default | Notes |
|-------|---------|--------|
| QUIC peer listen (A) | `quic://<lan-ip>:4433` | UDP; non-loopback **requires** `quic_psk` or facaded **refuses to start** |
| QUIC dial (B) | `peer = quic://<lan-ip>:4433` | Only these URIs; no discovery |
| Local BIND | `unix://$FACADE_HOME/sock/facaded.sock` | Apps |
| Local FACE | `unix://$FACADE_HOME/sock/face.sock` | Faces / `facade-ctl` |
| Demo certs | `$FACADE_HOME/certs/{cert,key}.pem` | `tools/quic_certs.sh` — **self-signed, demo only** |

Loopback-only peer (`127.0.0.1`) is fine for N2 tests; the **LAN golden path** uses a real interface IP so QUIC is not stuck on `127.0.0.1`.

## Peer config (minimal)

**Host A — listen + accept (face side):**

```ini
[transport]
quic_listen = quic://192.168.1.11:4433
quic_cert   = /home/you/.facade/certs/cert.pem
quic_key    = /home/you/.facade/certs/key.pem
quic_psk    = change-me-demo-psk

[peers]
share = *
```

**Host B — dial + share allowlist (app side):**

```ini
[transport]
quic_psk = change-me-demo-psk          ; must match A

[peers]
peer  = quic://192.168.1.11:4433
share = hello                          ; only this app name crosses; or *
```

Rules (deny-by-default):

- Empty `quic_psk` → inbound HELLO rejected; outbound peer dial refused.
- Non-loopback `quic_listen` + empty `quic_psk` → **listener refused**.
- Empty `share` on A → inbound `NEW_SURFACE` rejected.
- Empty `[prefs] admin` → all admin / remote admin denied.
- Peer sessions are never `is_admin`.

Full key tables: [`config.md`](config.md). Certs: `FACADE_HOME=… tools/quic_certs.sh`.

## Run the scripted demo (this machine)

```bash
# from repo root
~/bin/suck -t 20 -T 60 -v ./test/quic/test_net.sh   # or: timeout 60 ./test/quic/test_net.sh
./test/quic/test_peer.sh    # loopback N2 regression
./test/quic/test_auth.sh    # deny-by-default N3 regression
```

Expected end line: `N4 E2E: ALL PASS (mode=local peer=quic://…)` and `TWO_HOST: deferred — no second host` (or a real target if you set `PEER=` / `N4_REMOTE=1`).

**Two-host:** you choose the path — **Tier 1 copy payload** (same arch/OS; new account or second machine), **Tier 2 clone + build**, or **Tier 3 agent** (`apps/demonstrator/ai-setup-network-demo.md`). Full recipes: [`StageC.md`](../../apps/demonstrator/StageC.md). Optional internal helper: `tools/deploy.sh user@host`. Peer INI as above with each host’s own IP; B-side test: `PEER=quic://<A-ip>:4433 N4_REMOTE=1`.

## What this demo does **not** show

- Multi-user identity, per-principal keys, revocation, mTLS PKI  
- Production remote-access / multi-tenant product  
- Broker mesh, gossip, NAT traversal, 54321 shared public UDP edge  
- Faces or apps dialing across the network on their own  
- SSH as a shipped peer transport (option deferred — see [`network.md` N5](network.md))  
- Auth baked into new wire opcodes  

**Committee later:** keys vs SSH fingerprints vs mTLS; PSK sunset; peer admin policy; mesh vs pairwise only.

## Related

| Doc | Role |
|-----|------|
| [`network.md`](network.md) | Topology, auth scaffold, build plan N0–N7 |
| [`config.md`](config.md) | INI reference (`[transport]`, `[peers]`, …) |
| [`install.md`](install.md) | Setup, certs, deploy |
| [`debug_logs.md`](debug_logs.md) | How to read `~/.facade/log/` |
| [`../src/broker/plan.md`](../src/broker/plan.md) | Peer link implementation notes |
