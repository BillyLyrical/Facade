# Stage C — the peer runbook

> **Audience:** someone who finished the demonstrator tour (or an AI
> agent) and wants to reach Stage C themselves — app on host A, window
> via host B, real QUIC + PSK between brokers.
> **Status:** demo scaffold, green path = `test/quic/test_net.sh`.
> **Self-contained:** the commands, why they are shaped that way, and
> the honest non-claims. No Facade session required to read this.
> **Related:** [`demo_peer.md`](demo_peer.md) (one-pager),
> [`network.md`](network.md) (design), [`config.md`](config.md) (INI).

## What Stage C is

```text
  host A                              host B
  ┌─────────────────────┐             ┌─────────────────────┐
  │ app (brochure)      │             │        face (veneer)│
  │   │ UDS bind        │             │        ▲ UDS face   │
  │   ▼                 │             │        │            │
  │ facaded A ──────────┼── QUIC ─────┼── facaded B         │
  │   peer=quic://B:4433│  + PSK      │   quic_listen=…:4433│
  │   share = brochure   │             │   share = *         │
  └─────────────────────┘             └─────────────────────┘
```

Stages A and B proved the UI is a file and a session keeps it alive —
on one broker. Stage C adds the second broker: the blueprint crosses
host A → host B over the wire, B spawns its own Face, and the window
appears on B's desktop. Not a tunnel for pixels. Structure crosses;
pixels stay put.

**One broker per `user@host`.** Clients never dial `quic://`. Remote =
broker↔broker only.

## Why the commands are shaped this way

- **You start everything.** The tour guide prints commands; it never
  starts broker B or brochure (design rule: the human drives).
- **Config is data.** Each broker is a plain INI (`--config <file>`).
  Same keys on both hosts; only the IPs differ. No hidden state.
- **Deny-by-default.** Empty PSK → inbound HELLO rejected; non-loopback
  `quic_listen` without PSK → listener refuses to start; empty `share`
  → inbound `NEW_SURFACE` rejected. Scaffold, not production auth —
  see non-claims below.
- **Proof is sessions, not vibes.** `facade-ctl sessions` against each
  broker's face socket shows which side holds what. Topology is the
  claim; a second screen on another desktop is not (on one box).

## One box (what the tour's C1 does)

Two brokers on this machine is honest — the topology is still real.
Loopback-only peer (`127.0.0.1`) is a test, not the LAN proof; use a
real interface IP when you can.

The tour writes a ready sandbox (config, certs, faces db, launcher)
and prints its path. If you still have it:

```bash
$ <peer-home>/start_peer.sh     # starts broker B, prints the brochure line
```

By hand, the same three steps:

```bash
# 1. broker B — listen + share=*
FACADE_HOME=/path/to/peer-home \
  /path/to/repo/facade/src/broker/facaded \
  --config /path/to/peer-home/config

# 2. brochure — app on A (the tour's broker A, or your own)
FACADE_HOME=/path/to/work \
  FACADE_BROKER_URI=unix:///path/to/work/bind.sock \
  LD_LIBRARY_PATH=/path/to/repo/facade/lib:$LD_LIBRARY_PATH \
  /path/to/repo/apps/brochure/brochure \
  --docs /path/to/repo/facade/doc \
  --landing /path/to/repo/facade/doc/StageC.md

# 3. prove it — once per broker
facade-ctl --facaded-socket /path/to/work/face.sock \
  sessions          # A: brochure bound here
facade-ctl --facaded-socket /path/to/peer-home/sock/face.sock \
  sessions          # B: the veneer surface lives here
```

Expected: A lists the brochure bind session; B lists a `share=brochure`
surface spawned from the blueprint A sent. `peer://` URIs appear in the
peer lines. If B is missing, check `peer-home/log/facaded.out` — PSK
mismatch and empty `share` are the usual suspects.

## Two machines (the real recipe)

Same config, same peers section, same commands — IPs instead of one
box.

```bash
# from repo root — ships ~/bin/*, ~/.facade/lib/*, tools/setup.sh
tools/deploy.sh user@host          # add --dev to sync the repo too
```

Then on **each** host, set `[transport]` and `[peers]` (full key
tables: [`config.md`](config.md); copy-paste blocks:
[`demo_peer.md`](demo_peer.md)):

- **B (face side):** `quic_listen = quic://<B-ip>:4433`, cert/key,
  `quic_psk`, `[peers] share = brochure` (or `*`).
- **A (app side):** matching `quic_psk`, `peer = quic://<B-ip>:4433`,
  `share = brochure`.

Run the peer test against the remote target:

```bash
PEER=quic://<B-ip>:4433 N4_REMOTE=1 ./test/quic/test_net.sh
```

Expected end line: `N4 E2E: ALL PASS (mode=remote peer=quic://…)`.
Without `PEER=`/`N4_REMOTE=1` the same script prints
`TWO_HOST: deferred — no second host`.

Proof, same as one box: `facade-ctl sessions` on A vs B — A shows the
app bind, B shows the face surface.

## What Stage C does not show

Honest non-claims (same list as [`demo_peer.md`](demo_peer.md)):

- Multi-user identity, per-principal keys, revocation, mTLS PKI
- Production remote-access / multi-tenant product
- Broker mesh, gossip, NAT traversal, shared public UDP edge
- Faces or apps dialing across the network on their own
- SSH as a shipped peer transport (deferred — [`network.md`](network.md) N5)
- Auth baked into new wire opcodes

PSK + deny-by-default is demo scaffold. Committee later: keys vs SSH
fingerprints vs mTLS; PSK sunset; peer admin policy; mesh vs pairwise
only.

## Relaunch the tour

```bash
# from repo root — stage A then B again
apps/demonstrator/run.sh
```

## Related

| Doc | Role |
|-----|------|
| [`demo_peer.md`](demo_peer.md) | One-page peer demo (ports, minimal configs) |
| [`network.md`](network.md) | Topology, auth scaffold, build plan N0–N7 |
| [`config.md`](config.md) | INI reference (`[transport]`, `[peers]`, …) |
| [`install.md`](install.md) | Setup, certs, deploy |
| [`vision.md`](vision.md) | Why the wire carries structure |
