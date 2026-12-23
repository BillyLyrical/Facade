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

**We are so confident that network Facade works that we will let you
decide how to test it.** Pick a tier below. The demonstrator guide only
prints paths — it never copies files, never ssh's, never starts your
second host (or second account). You (or your agent) do the work.

## Why the commands are shaped this way

- **You start everything.** The tour guide prints commands; it never
  starts broker B or brochure, and never copies a payload for you
  (design rule: the human drives).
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

## How to test it — you choose (Tier 1 / 2 / 3)

Same recipe on every tier: two `facaded`s, QUIC + PSK, config as data.
Only the *how* of getting binaries onto the second side differs.

| Tier | When | What **you** do |
|------|------|-----------------|
| **1. Copy payload** (start here) | Same arch + OS: new account on this box, or a second machine | Copy a small payload to fixed locations; run `tools/setup.sh`; set peer INI |
| **2. Clone + build** | Any machine you can clone onto | `git clone` + `make` / `tools/update.sh`; same peer INI |
| **3. Agent** | You have an AI coding agent | Point it at [`../apps/demonstrator/ai-setup-network-demo.md`](../apps/demonstrator/ai-setup-network-demo.md) — it does Tier 1 or 2 for you |

Optional internal helper (ours, not required): `tools/deploy.sh user@host`
(ssh/rsync). Audience paths above do not depend on it.

### Tier 1: copy payload

**Same machine, new account** (no second box, no firewall, no scp):

1. Create or pick a second user (`otheruser`).
2. **As you**, from the built repo, copy into that account (you do this —
   nothing in the tour runs it for you):

```bash
# payload — dynamically linked; same arch + same OS version required
REPO=/path/to/Facade          # your checkout
DEST=/home/otheruser          # or ssh host: for a second machine

# both sides need facaded + runtime libs
install -D "$REPO/facade/src/broker/facaded" "$DEST/bin/facaded"
mkdir -p "$DEST/.facade/lib"
cp -a "$REPO"/facade/lib/libfacade-*.so.* "$DEST/.facade/lib/" 2>/dev/null || true
cp -a "$REPO"/facade/lib/libnng.so*        "$DEST/.facade/lib/" 2>/dev/null || true

# face side (B): renderer + toolkit comes from the OS
install -D "$REPO/faces/veneer/veneer" "$DEST/bin/veneer"

# app side (A): one app (hello is enough)
install -D "$REPO/apps/hello/hello" "$DEST/bin/hello"

# helpers the second account will run
install -D "$REPO/tools/setup.sh" "$DEST/facade-setup.sh"
install -D "$REPO/tools/quic_certs.sh" "$DEST/quic_certs.sh"
chown -R otheruser:otheruser "$DEST/bin" "$DEST/.facade" \
  "$DEST/facade-setup.sh" "$DEST/quic_certs.sh" 2>/dev/null || true
```

**Second machine (same arch + OS):** same file list; ship with `scp`,
USB, whatever you like — **you** choose the transport. Then on each host:

3. `ldd ~/bin/facaded ~/bin/veneer` — any `not found` means wrong OS/arch; stop and use Tier 2.
4. Generate certs once; put `cert.pem` / `key.pem` under `~/.facade/certs/` on **both** sides (`tools/quic_certs.sh`).
5. Peer INI (copy-paste: [`demo_peer.md`](demo_peer.md); keys: [`config.md`](config.md)):
   - **B:** `quic_listen = quic://<B-ip>:4433`, cert/key, `quic_psk`, `[peers] share = *` (or `hello`).
   - **A:** matching `quic_psk`, `peer = quic://<B-ip>:4433`, `share = hello`.
6. Start `facaded` on B first, then A. Run `hello` on A. Window appears on B.

Proof: `facade-ctl sessions` on each side — A shows the app bind, B shows
the face surface (`peer://` on the peer lines).

### Tier 2: clone + build

On each host, from a full clone (no arch/OS assumptions beyond toolchain):

```bash
git clone <repo> && cd <repo>
make -C facade/src/broker
make -C facade/src/face
make -C faces/veneer
make -C apps/hello
tools/setup.sh
# then peer INI + certs as in Tier 1 steps 4–6
```

Or `tools/update.sh` if the tree is already built.

### Tier 3: your agent

Point the agent at
[`ai-setup-network-demo.md`](../apps/demonstrator/ai-setup-network-demo.md).
It asks how many hosts you have, then runs Tier 1 or Tier 2 for you.
Same non-claims; same proof (`facade-ctl sessions`).

### Optional: scripted remote check

After either tier, if you want the automated peer smoke:

```bash
PEER=quic://<B-ip>:4433 N4_REMOTE=1 ./test/quic/test_net.sh
```

Expected end line: `N4 E2E: ALL PASS (mode=remote peer=quic://…)`.
Without `PEER=`/`N4_REMOTE=1` the same script prints
`TWO_HOST: deferred — no second host`.

Our internal ssh helper (not an audience requirement):
`tools/deploy.sh user@host` — see its header.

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
