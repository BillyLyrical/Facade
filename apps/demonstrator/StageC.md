# Stage C — the peer runbook

> **Audience:** someone (or an AI agent) who finished the demonstrator tour
> and wants to reach Stage C themselves —
> app on host B, window on host A, real QUIC + PSK between brokers.
> **Status:** demo scaffold, green path = `test/quic/test_net.sh`.
> **Self-contained:** the commands, why they are shaped that way, and
> the honest non-claims. No Facade session required to read this.
> **Related:** [`demo_peer.md`](../../facade/doc/demo_peer.md) (one-pager),
> [`network.md`](../../facade/doc/network.md) (design), [`config.md`](../../facade/doc/config.md) (INI).

## What Stage C is

```text
  host A                              host B
  ┌─────────────────────┐             ┌─────────────────────┐
  │        face (veneer)│             │ app (hello/brochure) │
  │        ▲ UDS face   │             │   │ UDS bind        │
  │        │            │             │   ▼                 │
  │ facaded A ──────────┼── QUIC ─────┼── facaded B         │
  │   quic_listen=…:4433│  + PSK      │   peer=quic://A:4433│
  │   share = *         │             │   share = hello      │
  └─────────────────────┘             └─────────────────────┘
```

**Letters:**
- **host A** — face side: local build host; window appears here
- **host B** — app side: remote (or second account); `hello` runs here

Stages A and B proved the UI is a file and a session keeps it alive —
on one broker. Stage C adds the second broker: the blueprint crosses
host B → host A over the wire, A spawns its own Face, and the window
appears on A's desktop. Not a tunnel for pixels. Structure crosses;
pixels stay put.

**One broker per `user@host`.** Clients never dial `quic://`. Remote =
broker↔broker only.

**We are so confident that network Facade works that we will let you
decide how to test it.** Pick a tier below. The demonstrator guide only
prints paths — it never copies files, never ssh's, never starts your
second host (or second account). You (or your agent) do the work.

## Why the commands are shaped this way

- **You start everything.** The tour guide prints commands; it never
  starts the face-side broker or the app, and never copies a payload
  for you (design rule: the human drives).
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
$ <peer-home>/start_peer.sh     # starts face-side broker A, prints the app line
```

By hand, the same three steps:

```bash
# 1. broker A (face side) — listen + share=*
FACADE_HOME=/path/to/peer-home \
  /path/to/repo/facade/src/broker/facaded \
  --config /path/to/peer-home/config

# 2. brochure — app on B (the tour's broker B, or your own)
FACADE_HOME=/path/to/work \
  FACADE_BROKER_URI=unix:///path/to/work/bind.sock \
  LD_LIBRARY_PATH=/path/to/repo/facade/lib:$LD_LIBRARY_PATH \
  /path/to/repo/apps/brochure/brochure \
  --docs /path/to/repo/facade/doc \
  --landing /path/to/repo/apps/demonstrator/StageC.md

# 3. prove it — once per broker
facade-ctl --facaded-socket /path/to/work/face.sock \
  sessions          # B: brochure bound here
facade-ctl --facaded-socket /path/to/peer-home/sock/face.sock \
  sessions          # A: the veneer surface lives here
```

Expected: B lists the brochure bind session; A lists a `share=brochure`
surface spawned from the blueprint B sent. `peer://` URIs appear in the
peer lines. If A is missing, check `peer-home/log/facaded.out` — PSK
mismatch and empty `share` are the usual suspects.

## How to test it — you choose (Tier 1 / 2 / 3)

Same recipe on every tier: two `facaded`s, QUIC + PSK, config as data.
Only the *how* of getting binaries onto the second side differs.

| Tier | When | What **you** do |
|------|------|-----------------|
| **1. Copy payload** (start here) | Same arch + OS: new account on this box, or a second machine | Copy a small payload to fixed locations; run `tools/setup.sh`; set peer INI |
| **2. Clone + build** | Any machine you can clone onto | `git clone` + `make` / `tools/update.sh`; same peer INI |
| **3. Agent** | You have an AI coding agent | Point it at [`ai-setup-network-demo.md`](ai-setup-network-demo.md) — it does Tier 1 or 2 for you |

Optional internal helper (ours, not required): `tools/deploy.sh user@host`
(ssh/rsync). Audience paths above do not depend on it.

### Tier 1: copy payload (hand-stepped)

Two hosts, same arch + OS. **Jump between shells** — every block says
which host to run on. Nothing here is one end-to-end script; you drive
each line (design rule: the human drives).

**Letters match the diagram:** **A = face side** (window here), **B = app side** (hello here).

**First time? Use a throwaway account on host B.** A fresh user
(`test`, `facedemo`, …) keeps `~/.facade/` empty: no old config, no
stale DB, no surprise `share=` allowlist, nothing to clean up if the
run goes sideways. On the face side (A) your daily `~/.facade` is fine
— A only needs listener + certs + a face seat you already have.
Example: `ssh test@host-b` for every B-side line below; tear the
account down after (`sudo userdel -r test`).

**Ship binaries from the tree, not from `~/bin`.** A stale
`~/bin/facade-ctl` (or any tool) that predates the current
`libfacade-face` will print valid JSON then **segfault on exit**
(`rip=0` in teardown). Always `scp` from `$THIS/...` (the checkout),
or `make -C faces/facade-ctl install` on A first. Same rule on B:
only run what step 3 just copied into `~/.facade/bin/`.

**Set once** (in the A shell; never commit real values):

```bash
THIS=/path/to/Facade          # repo checkout on host A
THAT=user@host                # ssh to host B (throwaway account preferred)
FACE_IP=                      # host A LAN IP (the quic_listen / peer= address)
PSK=                          # shared demo secret; must match on both sides
```

No hardcoded LAN IPs in this recipe — only `FACE_IP` above (and the
same value in both INI heredocs).

#### 1. arch + glibc — both hosts must match

```bash
# host A
uname -m
ldd --version | head -1

# host B — MUST match host A
uname -m
ldd --version | head -1
```

#### 2. directories

```bash
# host A (face side) — may already exist from a local demo
mkdir -p ~/.facade/{lib,certs} ~/bin

# host B (app side)
mkdir -p ~/.facade/{lib,bin,certs,db,sock,log,apps}
```

#### 3. copy payload A → B

You choose the transport (`scp`, USB, rsync). File list:

```bash
# host A — local install (face side; may already be present)
# Prefer the tree over whatever sits in ~/bin (stale tools crash on exit)
cp "$THIS/facade/src/broker/facaded"   ~/bin/facaded
cp "$THIS"/facade/lib/libfacade-*.so.* ~/.facade/lib/
cp "$THIS"/facade/lib/libnng.so*       ~/.facade/lib/
cp "$THIS/faces/facade-ctl/facade-ctl" ~/bin/facade-ctl

# host A → host B — runtime libs
scp "$THIS"/facade/lib/libfacade-*.so.* "$THAT:.facade/lib/"
scp "$THIS"/facade/lib/libnng.so*       "$THAT:.facade/lib/"

# host A → host B — binaries (app side runs these from ~/.facade/bin/)
scp "$THIS/facade/src/broker/facaded"   "$THAT:.facade/bin/facaded"
scp "$THIS/apps/hello/hello"            "$THAT:.facade/bin/hello"
scp "$THIS/apps/countdown/countdown"    "$THAT:.facade/bin/countdown"
scp "$THIS/faces/facade-ctl/facade-ctl" "$THAT:.facade/bin/facade-ctl"
scp "$THIS/tools/setup.sh"              "$THAT:.facade/bin/facade-setup.sh"
scp "$THIS/tools/quic_certs.sh"         "$THAT:.facade/bin/quic_certs.sh"

# blueprints — WITHOUT these, the app exits 1 with empty stdout;
# the only clue is ~/.facade/log/<app>.log ("failed to load blueprint").
# Easy to miss mid-demo: process dies, no window, no terminal error.
ssh "$THAT" 'mkdir -p ~/.facade/apps/hello ~/.facade/apps/countdown'
scp "$THIS/apps/hello/hello.face"       "$THAT:.facade/apps/hello/hello.face"
scp "$THIS/apps/countdown/countdown.face"  "$THAT:.facade/apps/countdown/countdown.face"
scp "$THIS/apps/countdown/countdown2.face" "$THAT:.facade/apps/countdown/countdown2.face"

# certs only — do NOT copy host A's full config (wrong paths / prefs for B)
scp ~/.facade/certs/cert.pem ~/.facade/certs/key.pem "$THAT:.facade/certs/"
```

Face side (**A**) also needs `veneer` in `~/bin/` (or your face path)
and a local `tools/setup.sh` / prior demo DB so the face seat exists —
skip if A is already your daily-driver machine.

#### 4. `ldd` gate on the copy target

RUNPATH is baked to **host A's** absolute paths. Always override on B:

```bash
# host B
chmod 600 ~/.facade/certs/key.pem
LD_LIBRARY_PATH=~/.facade/lib ldd ~/.facade/bin/facaded
LD_LIBRARY_PATH=~/.facade/lib ldd ~/.facade/bin/hello
LD_LIBRARY_PATH=~/.facade/lib ldd ~/.facade/bin/countdown
LD_LIBRARY_PATH=~/.facade/lib ldd ~/.facade/bin/facade-ctl
# any "not found" → stop; wrong OS/arch or a missed scp. Tier 2 instead.
```

#### 5. peer INI — heredoc, not a copied config

A heredoc (`cat >> file <<EOF` … `EOF`) is how we write the stanza
without shipping A's whole `~/.facade/config`. `<<EOF` expands `$HOME`,
`$FACE_IP`, `$PSK`; `<<'EOF'` would not. The closing `EOF` must sit
alone on its own line.

**Do not append twice** — replace any existing `[transport]` / `[peers]`
blocks on re-runs.

```bash
# host A (face side) — listen + allow inbound shares
# (if config already has [transport]/[peers], strip them first)
cat >> ~/.facade/config <<EOF

[transport]
quic_listen = quic://${FACE_IP}:4433
quic_cert   = ${HOME}/.facade/certs/cert.pem
quic_key    = ${HOME}/.facade/certs/key.pem
quic_psk    = ${PSK}

[peers]
share = *
EOF
```

```bash
# host B (app side) — minimal config; do NOT copy A's config over
# (writes a fresh ~/.facade/config — adjust if you need to preserve one)
FACE_IP=...   # same value as above
PSK=...       # same value as above
cat > ~/.facade/config <<EOF
[broker]
listen        = unix://${HOME}/.facade/sock/facaded.sock
face_listen   = unix://${HOME}/.facade/sock/face.sock
db_path       = ${HOME}/.facade/db/facade.db
blueprint_dir = ${HOME}/.facade/apps

[face]
default = veneer

[transport]
quic_psk = ${PSK}

[peers]
peer  = quic://${FACE_IP}:4433
share = hello,countdown
EOF
```

Full key tables: [`config.md`](../../facade/doc/config.md); shorter
paste form: [`demo_peer.md`](../../facade/doc/demo_peer.md).

#### 6. start the listener first (A), then B

```bash
# host A (face side) — must be up before B dials
systemctl --user restart facaded
# or: ~/.facade/facaderade restart
# expect a quic_listen line; refuse = empty PSK / bad cert / port busy
# logs: tools/logs.sh facaded | tail -20   (from the repo)
```

```bash
# host B (app side) — foreground; Ctrl-C to stop
LD_LIBRARY_PATH=~/.facade/lib ~/.facade/bin/facaded --config ~/.facade/config
```

#### 7. run hello on B → window on A, then quit

```bash
# host B
FACADE_BROKER_URI=unix://$HOME/.facade/sock/facaded.sock \
LD_LIBRARY_PATH=$HOME/.facade/lib \
~/.facade/bin/hello
echo "hello exit=$?"
```

Window appears on **host A's** desktop (veneer). Click **Greet** (signal
crosses the peer), then **Quit** — the app exits on B and A’s window
closes (peer `CMD_CLOSE`). No `[X]` needed on A.

**If exit=1 and no window:** `tail ~/.facade/log/hello.log` on B —
almost always `failed to load blueprint` (step 3 missed `hello.face`).
`hello` does not print that error to stdout.

#### 8. then countdown on B → richer window on A

```bash
# host B (after hello has quit)
FACADE_BROKER_URI=unix://$HOME/.facade/sock/facaded.sock \
LD_LIBRARY_PATH=$HOME/.facade/lib \
~/.facade/bin/countdown
echo "countdown exit=$?"
```

Countdown window on A: **Start / Stop / Reset**, then **Toggle** (1↔2
windows via `countdown2.face`). Quit the same way as hello when done.

**If exit=1:** `tail ~/.facade/log/countdown.log` — same blueprint
gotcha; both `countdown.face` and `countdown2.face` ship in step 3.

#### 9. proof — sessions on both sides

Run this while countdown (or hello) is still up:

```bash
# host A (face surface + peer:// lines)
LD_LIBRARY_PATH=~/.facade/lib \
~/.facade/bin/facade-ctl --facaded-socket ~/.facade/sock/face.sock sessions
# or ~/bin/facade-ctl if already on PATH there

# host B (app bind lives here)
LD_LIBRARY_PATH=~/.facade/lib \
~/.facade/bin/facade-ctl --facaded-socket ~/.facade/sock/face.sock sessions
```

Expected: **B** lists the app bind (`hello` or `countdown`); **A** lists
a `share=…` surface spawned from the blueprint B sent (`peer://` on peer
lines). If A is missing, check A's `~/.facade/log/facaded.log` — PSK
mismatch and empty `share` are the usual suspects.

**`facade-ctl` notes (from a real run):**

- Not assumed on a fresh copy target — step 3 ships it from the **tree**.
- A stale `~/bin/facade-ctl` can print the JSON then **segfault**
  (exit 139, jump to NULL in teardown) if it predates the installed
  `libfacade-face`. Proof is only trustworthy when ctl and libs come
  from the same build — re-`scp` from `$THIS` or `make install`.
- On a same-box second account, install it beside `facaded`.

### Tier 2: clone + build

On each host, from a full clone (no arch/OS assumptions beyond toolchain):

```bash
git clone <repo> && cd <repo>
make -C facade/src/broker
make -C facade/src/face
make -C faces/veneer
make -C apps/hello
tools/setup.sh
# then certs + peer INI + start order as in Tier 1 §3–6
```

Or `tools/update.sh` if the tree is already built.

### Tier 3: your agent

Point the agent at
[`ai-setup-network-demo.md`](ai-setup-network-demo.md).
It asks how many hosts you have, then runs Tier 1 or Tier 2 for you.
Same non-claims; same proof (`facade-ctl sessions`).

### Optional: scripted remote check

After either tier, if you want the automated peer smoke:

```bash
PEER=quic://<A-ip>:4433 N4_REMOTE=1 ./test/quic/test_net.sh
```

Expected end line: `N4 E2E: ALL PASS (mode=remote peer=quic://…)`.
Without `PEER=`/`N4_REMOTE=1` the same script prints
`TWO_HOST: deferred — no second host`.

Our internal ssh helper (not an audience requirement):
`tools/deploy.sh user@host` — see its header.

## What Stage C does not show

Honest non-claims (same list as [`demo_peer.md`](../../facade/doc/demo_peer.md)):

- Multi-user identity, per-principal keys, revocation, mTLS PKI
- Production remote-access / multi-tenant product
- Broker mesh, gossip, NAT traversal, shared public UDP edge
- Faces or apps dialing across the network on their own
- SSH as a shipped peer transport (deferred — [`network.md`](../../facade/doc/network.md) N5)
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
| [`demo_peer.md`](../../facade/doc/demo_peer.md) | One-page peer demo (ports, minimal configs) |
| [`network.md`](../../facade/doc/network.md) | Topology, auth scaffold, build plan N0–N7 |
| [`config.md`](../../facade/doc/config.md) | INI reference (`[transport]`, `[peers]`, …) |
| [`install.md`](../../facade/doc/install.md) | Setup, certs, deploy |
| [`vision.md`](../../facade/doc/vision.md) | Why the wire carries structure |
