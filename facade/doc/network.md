# Network / Multi-host — topology, transports, auth (spec + build plan)

> Status: **Spec + build plan** (demo spine). Auth *product* identity = **dev committee later**.  
> Date: 2026-12-16 (consolidated)  
> Supersedes (deleted, in git history): `doc/quic.md` · `todo/multihost.md` · `todo/network.md` · `todo/proxy.md` · `todo/ssh.md` · `todo/transports.md`  
> Related: [`demo_peer.md`](demo_peer.md) (one-pager) · [`dexterity.md`](todo/dexterity.md) (NAT relay — **out of scope**) · [`scale.md`](todo/scale.md) (future broker mesh) · [`browsing.md`](todo/browsing.md) (`face://`) · [`../PLAN.md`](../PLAN.md) Phase 2 / 6 / 7 · [`ipc_flow.md`](ipc_flow.md) · [`config.md`](config.md) · [`../src/com/plan.md`](../src/com/plan.md)

---

## Why this doc exists

The demo must prove **Facade operates across a network** without inventing a custom identity product or overclaiming “secure multi-user.”

It also freezes the **multi-host topology** so we stop re-litigating it: **one broker per `user@host`; clients never dial the network; remote is broker↔broker only.** The local broker is how the user keeps control (config prefs, allow/deny, what is exposed).

**Demo bar (non-negotiable):**

1. App on host B, face on host A — **same wire as local**, each side talking only to **its own** facaded.
2. Two inter-broker paths in the plan: **QUIC** (headline when UDP works) and **SSH** (firewall / trust-by-sshd). **Either may carry the network proof** — see [Demo strategy](#demo-strategy-enough-to-prove-network).
3. Auth for demo = **TLS in transit + one shared secret on the peer link** (QUIC path) **or trust sshd on the tunnel** + **deny-by-default** remote admin/ctl. Not multi-user. Not mTLS CA. Not new wire opcodes for auth.
4. Written **non-claims** in the demo one-pager (what it does / does not do / what the committee decides later).

### Demo strategy (enough to prove network)

**Goal:** prove Facade works across a machine boundary with the **smallest** green path — not a multi-tenant edge product.

| Beat | Path | Proves | Cost |
|------|------|--------|------|
| **A — SSH tunnel (recommended minimum)** | `ssh -L` carries peer link; each broker still uses `quic://127.0.0.1:…` (or later `tcp://`) on loopback | **Real two-host** app↔face; identity = sshd; no public UDP; no cert distribution on the wire | Needs SSH access between hosts; UDP never exposed |
| **B — Native QUIC** | Direct `quic://host:4433` + PSK | Headline “QUIC peer” story | UDP open/firewall; demo certs + PSK |
| **A then B** | Same peer wire; only the **dial URI** changes | Full demo bar (2) | Slightly more setup |

**Recommendation for “just enough”:** ship **beat A first** (SSH → loopback QUIC or tcp behind tunnel). It exercises **N2 peer link + share bridge** without fighting NAT/UDP. Keep **B** as the optional headline when the LAN allows UDP. Do **not** block the network proof on a multi-user 54321 demuxer (below).

SSH **cannot** address `user@host:~/.facade/sock/….sock` — SSH connects to **sshd**, not a UDS path. Reaching a remote UDS means “run a command *on* that host” (or proxy UDS over SSH); mesh clients still never dial foreign UDS.

---

## Topology (normative)

### Rule

```
One broker per user@host.

Clients (app, face, ctl, acme)  →  ONLY local broker (unix:// under $FACADE_HOME)
Remote reachability            →  ONLY configured broker ↔ broker links
Transport between brokers      →  quic:// (preferred) or ssh-tunneled tcp (fallback)
```

- **The local broker is the sole network edge and policy point.** User config decides who we peer with, what sessions/vars are shared, and what a remote peer may do.
- **A face never dials `quic://` a foreign host.** QUIC’s client/dial capability exists so **brokers** can outbound-connect to peers (and so tests can dial a listener). It is not a client shortcut around the local broker.
- Future “html-like” / `face://` remote browse still **goes through the local broker** — same control story.
- **Broker↔broker mesh / gossip** (many peers, subscriptions) is **future** ([`scale.md`](todo/scale.md)); this spec is **configured pairwise peers**, not a mesh.

### Diagram (demo)

```
  Host A (user@A)                         Host B (user@B)
  ┌─────────────────────────┐             ┌─────────────────────────┐
  │ face (veneer/flintlock) │             │ app (hello/acme)        │
  │ facade-ctl (local only) │             │ facade-ctl / acme       │
  └───────────┬─────────────┘             └───────────┬─────────────┘
              │ unix://…/face.sock                    │ unix://…/facaded.sock
              ▼                                       ▼
        ┌───────────┐     quic://A:4433 (or ssh) ┌───────────┐
        │ facaded A │ ══════════════════════════ │ facaded B │
        │ share=*   │     user config prefs      │ peer: A   │
        └───────────┘   (allow / share / deny)   └───────────┘
```

**Letters** (same as [`demo_peer.md`](demo_peer.md), [`StageC.md`](../../apps/demonstrator/StageC.md)): **A = face side** (window, `quic_listen`), **B = app side** (`hello`, dials `peer=`).

Preferred demo beat: **A** = face + facaded (QUIC listen + `share`); **B** = app + facaded (`peer = quic://A:4433`). ctl/acme run **on the host that owns the session they drive**, or over the peer link via **local** ctl → local broker → peer (never ctl→foreign UDS/QUIC as a client bypass).

### Why not “face dials remote broker”?

| | Face dials foreign `quic://` | Broker A ↔ broker B |
|--|-----------------------------|----------------------|
| Client control | Face chooses remote | **User config on each broker chooses peers** |
| Local story | Host may have no real facaded role | Each host is always a full citizen |
| Auth edge | Every remote client authenticates | **One peer edge**, policy at each broker |
| Matches “everything is user prefs” | No | **Yes** |

Face-dial remains a **transport-level** capability (used by brokers and tests). It is **not** the multi-host product topology.

### Future option: direct App ↔ Face handoff

At the transport layer, a direct App ↔ Face connection over `quic://` (or NNG `tcp://`) is possible without wire-protocol changes: `facade_transport_t` abstracts all transports behind the same `server_init` / `client_connect` ops, and faces already accept a `listen_uri` in `FACE_HELLO` and hand it back to the app in `OK_SURFACE`.

**Latency reality:** In the broker ↔ broker path (`src/broker/peer.c`), frames still cross the network only **once** (`app → facaded B → single QUIC stream → facaded A → local UDS face`). Direct handoff eliminates only the two local UDS bounces and userspace frame copies on each broker (tens of microseconds on LAN), not a network round-trip.

**Tradeoffs vs broker ↔ broker:**

| Concern | Broker ↔ broker (current) | Direct App ↔ Face handoff (possible, not built) |
|---------|---------------------------|-------------------------------------------------|
| Network RTTs per frame | 1 (B → A over peer QUIC) | 1 (App → Face over QUIC/NNG) |
| Local UDS hops | 2 (one per host) | 0 |
| Policy & auth edge | **One edge** per host (`facaded A`: `quic_psk`, `share`, deny-by-default) | Every exposed face needs its own network listener & auth boundary |
| Firewall / SSH tunnel | Single configured peer port or `ssh -L` at `facaded` | Requires per-face ports / firewall rules |
| Session lifecycle & `ctl` | Centralized in both brokers (`facade-ctl`, takeover, redial) | Broker loses inline visibility on data-channel traffic |

**When it would make sense (opt-in only):** If profiling ever shows the local UDS broker hops mattering (e.g. high-frequency var streams) or if the committee revisits peer topology in [`todo/scale.md`](todo/scale.md), an opt-in handoff could let `facaded A` mint a one-time, session-scoped token in `OK_SURFACE` alongside a face endpoint URI while keeping policy, `share` checks, and admin control at the brokers. Not built today; broker ↔ broker remains the shipped topology.

---

## Layers (do not complect)

```
Transport   unix:// (local clients)  |  quic:// (broker peers)  |  ssh-tunneled tcp (peer fallback)
Identity    SO_PEERCRED (local)      |  peer auth (PSK scaffold now; keys/SSH fp/mTLS later)
Authz       session boundary; config allowlist only; deny-by-default on peer/admin
Relay       dexterity — later, only if NAT forces it (dexterity.md)
```

**Transport ≠ identity ≠ authz.** Channel security does not tell you *who* the peer is beyond the auth layer.

---

## Transports

### Stack

```
Wire protocol    CMD_NEW_SURFACE, FACE_HELLO, vars, signals, …
                 Opaque bytes. Transport-agnostic. wire.h.
Transport ops    server_init / client_connect / get_event_fd / read_event / …
                 transport.h — same interface every transport implements.
Backend          NNG (unix://, future tcp://) | picoquic (quic://) | ssh -L (client tunnel)
                 Selected by URI scheme.
```

### Requirements for any transport

1. **Expose an fd** (or self-pipe) for `poll()` — hard requirement.
2. **Ordered, reliable** byte streams (wire assumes complete in-order messages).
3. **Pair model**: bidirectional stream per connection; server multiplexes many clients.
4. **Events**: CONNECT / DISCONNECT / MSG via `server_read_event()`.
5. **Identity optional at transport layer**: UDS `SO_PEERCRED` → pid; remote transports report none — **auth layer** owns peer identity.

### Scheme dispatch

```
unix://  → nng_server_ops / nng_client_ops     (ipc_server.c / ipc_client.c)
quic://  → quic_server_ops / quic_client_ops   (quic_transport.c)  [HAVE_QUIC]
ssh://   → (future) client-only tunnel → then unix/tcp underneath
tcp://   → (future) NNG TCP — enables ssh -L without a second protocol
```

### Current use cases (today)

Even with remote sessions mediated broker ↔ broker, both shipped URI schemes have concrete roles today:

- **`unix://` (local addressing & isolation):**
  - **Multi-broker / multi-home isolation on one host:** Separate `facaded` instances for dev, tests, `squiz`, or two-home demos (`test/quic/test_net.sh`) avoid socket collisions by setting distinct `unix://` URIs on `[broker] listen`, `face_listen`, `--bind`, and `--facaded-socket`.
  - **Self-describing data-channel handoff:** `FACE_HELLO` and `OK_SURFACE` carry `listen_uri` (`unix://$FACADE_HOME/sock/<face>-<sid>-<nonce>.sock`), keeping the wire field transport-qualified rather than a bare path.
- **`quic://` (operator-configured broker peering):**
  - **Headless app / container / remote VM → local desktop UI:** Run `facaded` + app on a headless host with `peer = quic://<desktop-ip>:4433` so the native window renders on a workstation with zero app/face changes.
  - **Multi-desktop fan-out from one host:** `[peers] peer` is repeatable (comma-joined), so one app host can dial multiple users' `quic://` desktops while each desktop's `[peers] share` allowlist decides what appears.
  - **QUIC behind an SSH tunnel when UDP is blocked:** Pointing `peer = quic://127.0.0.1:14433` through `ssh -L 127.0.0.1:14433:127.0.0.1:4433 <host>` works today with no code changes (PSK still required for `PEER HELLO`).
  - **Two-host verification & CI/demo scripting:** `test/quic/test_net.sh` (`PEER=quic://… N4_REMOTE=1`) and `tools/deploy.sh` exercise this path directly.

**Not wired to these schemes yet:** `[broker] listen`, `[broker] face_listen`, and client flags (`--facaded-socket` on `facade-ctl`/`facade-acme`/`dandy`) still connect directly over NNG UDS (`unix://` only, not `quic://`); `transport_scheme()` (`src/com/transport.c`) currently recognizes only `unix://` and `quic://` (`tcp://` and `ssh://` are future); and there is no interactive/GUI peer or remote-face picker yet (peers are configured in `~/.facade/config`).

### Transport comparison (demo-relevant)

| | `unix://` | `quic://` | SSH tunnel |
|--|-----------|-----------|------------|
| Scope | Same machine | Network (routable) | Any sshd host |
| Encryption | Kernel / file perms | TLS 1.3 (mandatory) | SSH protocol |
| Natural identity | SO_PEERCRED | Auth layer (PSK/keys/mTLS) | SSH keys / agent |
| Firewall | N/A | UDP often blocked | TCP/22 almost always open |
| Role here | **All local clients** | **Broker↔broker** | **Broker↔broker when UDP hostile** |

### Candidates (not in demo)

| Scheme | Why defer |
|--------|-----------|
| `ws://` / `wss://` | Browser faces / corporate HTTP-only — after demo |
| `vsock://` | VM↔host — niche until a real VM use case |
| `bt://` | Embedded — wait for hardware demand |
| `usb://` | Not specified — discussion only ([future transports & embedded HMI](#future-transports--embedded-hmi-discussion--not-built)) |

Decision checklist for a new transport: fd for poll? ordered+reliable? pair-bidirectional? multi-connection? CONNECT/DISCONNECT/MSG? natural auth/encryption/firewall profile? — if no fd and no sideband pipe, it cannot be a transport. **OSC / MIDI / HID are edge app protocols, not transports** — see embedded section below.

### Adding a transport (summary)

Implement server and/or client ops → expose fd → register in `transport.c` → scheme in `transport_scheme()` → `#ifdef HAVE_*` → unit + facaded integration test. **No protocol logic in the transport.**

---

## Future transports & embedded HMI (discussion — not built)

> **Status:** brainstorm only (2026-12-17). Nothing here is scheduled for N0–N7.  
> **Audience:** anyone exploring Facade as a control-surface / embedded UI stack (synths, panels, sensors).  
> **Related:** [Transports](#transports) (requirements + candidates) · [`serendipities/transport.md`](serendipities/transport.md) · [`demo_peer.md`](demo_peer.md) (what the demo actually claims).

### Layering (do not invert)

| Layer | Belongs here | Examples |
|-------|----------------|----------|
| **Transport ops** | Byte pipes under the **same** Facade wire (`transport.h`) | `unix://`, `quic://`, planned `tcp://` / `ssh://`, candidates `ws://`, `vsock://`, **`bt://`**, **`usb://`** |
| **Wire** | Framed messages (surface, vars, signals, HELLO…) | Unchanged on every pipe |
| **Edge interop** | *Other* protocols speaking to **apps** (or a bridge app) | **OSC**, MIDI, HID reports, Modbus, many device APIs |

**Rule of thumb:** if it moves Facade frames with ordered reliable bytes + an fd for `poll()`, it is a **transport**. If it already has its own address space / typetags / note protocol, it is **edge I/O** — same class as talking to a synth from `hello`, not a new `libipc` backend.

### Candidate transports (expanded)

Existing short list: `ws://`/`wss://` (browser / HTTP-only paths), `vsock://` (VM↔host), `bt://` (embedded — wait for hardware demand). **USB is not in the tree today** (prior art is Bluetooth/VSOCK only).

| Scheme / medium | Shape | Why consider | Why still deferred |
|-----------------|-------|-------------|---------------------|
| `bt://` / BLE | RFCOMM or BLE byte stream → existing ops | Phone/tablet as face when no IP LAN; panel gear already has BLE | Pairing/trust, MTU/fragmentation, sleepy links; demand not proven |
| `usb://` (CDC-ACM / bulk) | Gadget device exposes a TTY/pipe; host side same framing | Wired kiosk / instrument face; no UDP, no Wi‑Fi | Not a spec’d scheme yet; **HID** and **USB-MIDI** are *not* full byte pipes for blueprints — stay edge devices |
| `ws://` / `wss://` | Browser face or corporate TCP/443 | HTML/dandy-style face without local binary | After demo (already deferred) |
| `vsock://` | Hypervisor CID | VM guests as faces/hosts | Niche until a real VM use case |
| `tcp://` | NNG TCP | Unlocks documented `ssh -L` recipe without a second protocol | Already marked future in scheme dispatch |

Checklist for any of the above is unchanged: **fd for poll, ordered+reliable, pair-bidirectional, multi-connection, CONNECT/DISCONNECT/MSG, auth/encryption/firewall profile** — or it is not a transport (see decision checklist above).

**OSC is not on this list.** OSC is an application protocol (addresses, typetags, bundles). Native `osc://` as a Facade transport would invert layers and gain little vs UDP + Facade framing. **Right shape:** gateway at the **app** edge (below).

### OSC (and friends) as edge gateways

For musical / industrial devices that already speak OSC (or MIDI, etc.):

```text
  [synth / MCU / softsynth]
          │  OSC / MIDI / HID  — device protocol, device timing
          ▼
  bridge app (ordinary bind client)  ──UDS──►  facaded  ──►  face UI
     maps /cutoff ↔ var,  signal → /note_on
```

- Bridge is **an app**, not a transport and not a face — same topology rule: clients stay local to *their* broker.
- Mapping is explicit naming (blueprint `bind` / `onclick` ↔ OSC address), not magic.
- Realtime note/motor loops **stay on the device path**; Facade carries **control + display**, not sample-accurate streams.
- Optional later recipe (docs only, like N5’s `ssh -L`): liblo sidecar + config table. **Not** an N-goal; not built.

### Embedded / “standard interface protocol” (utility discussion)

**Why Facade is a plausible HMI/control-surface protocol**

- Declarative **blueprint** + **vars** + **signals** suits panels and remote UIs: structure once, then state and events — no framebuffer streaming (unlike VNC/X11).
- One wire over UDS, QUIC, or a future `bt://`/`usb://` — firmware bridge and a rich desktop face share the session model.
- Seat/take maps to “who owns the panel” (local glass vs remote tablet) without a second remote-desktop product.
- Demo discipline (deny-by-default, non-claims, no public BIND/FACE) transfers to device exposure.

**What it is not**

| Not this | Why |
|----------|-----|
| Sample-accurate I/O bus | Wrong layer; keep MIDI/OSC/CAN on MCU or bridge |
| 8 KB MCU runtime | Blueprint parser + NNG + sqlite → **Linux-class board** or companion chip running facaded |
| Finished multi-vendor “standard” | Wire/blueprint/identity still evolving; would need a **device profile** + frozen non-claims first |

**Topology-consistent embedded pattern**

```text
MCU / sensor / synth ──UART/OSC/HID──► bridge app ──UDS──► facaded
                                              │
              face (BLE panel / desktop / phone) ◄── FACE UDS or broker peer
```

Device electronics = **app-side I/O**. “Display anywhere” = normal faces + optional broker↔broker QUIC (already built). USB/BT, if ever added, are how the **face** or the **bridge** reaches the box — not a reason to open BIND/FACE to the wire.

**In-car control UI (another candidate domain)** — same pattern as general embedded HMI: head-unit **bridge app** owns climate/media/seat state and talks CAN/LIN/OEM APIs on the edge; **faces** render cluster / center stack / passenger glass; multi-display ≈ multi-face / seat takeover. **Not** vehicle dynamics or ASIL safety loops; **not** automotive productization — infotainment-class UI only (QM). Stricter constraints than a desk Pi: boot/RAM, no root, glanceable latency — measure knob→var paths; do not put FACE/BIND on vehicle Ethernet without a gateway story. Non-claim: “in-car control UI discussion,” **not** “car-wide standard protocol.”

### Open questions (if anyone pursues this)

1. Is **`bt://`/`usb://`** worth a spike only after a concrete device (one synth, one panel), or pure paper?
2. **Device profile:** minimal widget set, var rate limits, blueprint size budget for small screens?
3. **Discovery:** static config (current peer model) vs mDNS/BLE advertise — default stay static?
4. **Who owns OSC mapping** — app code, a shared `tools/` recipe, or a separate bridge project?
5. **Trust:** device-local UDS only, vs QUIC peer from a trusted LAN, vs BLE pairing as identity — committee-level, same family as peer identity open questions.
6. Non-claim language: “control surface / HMI demo,” **not** “audio engine,” **not** “USB gadget product,” **not** “OSC-native Facade,” **not** “ASIL / car-wide protocol.”

### Explicit non-claims (this section)

- No `osc://`, `usb://`, or `bt://` implementation exists or is promised by N0–N7.
- No change to topology: clients remain local-UDS; remote remains configured broker↔broker.
- Bluetooth/USB/OSC discussion does **not** reopen SSH (N5) or peer identity (committee).
- Embedded utility is **exploratory** — not a demo bar and not a product commitment.
- In-car control UI is the same class of exploration — **not** safety-certified automotive software.

---

## Single public port / multi-user host (54321)

**Problem:** one broker per `user@host`, but a host may run several users’ facaded processes. Only one process can own a given UDP port for inbound peers (no `SO_REUSEPORT` — kernel 4-tuple hash sends a peer to an **arbitrary** broker).

### Options (inbound single port)

| # | Shape | Meaning | Cost |
|---|--------|---------|------|
| **1** | **One peerable `user@host` on 54321** | Only that user’s broker is mesh-reachable; others stay UDS-local or dial **out** | Simplest; other users need another path to peer |
| **2** | **Primary edge + internal secondaries** | Primary owns 54321; secondaries reach mesh via localhost to primary, or **outbound-only** peers | Primary = host SPOF / policy chokepoint |
| **3** | **Root-or-high-port mux/demuxer on 54321** | One socket owner authenticates peer → hands off to `127.0.0.1:<per-user-quic-port>` | New process **in the crypto path**; extra trust boundary |
| **—** | Per-user ports in peer config | Upstream knows `host:54322` etc. | **Normative fallback**; 54321 only as single-user demo default |

**54321 is >1024** — a demuxer does **not** need root unless it binds 443/22.

### QUIC vs a dumb forwarder

- ClientHello/**SNI is encrypted** in QUIC Initial — a stateless UDP rewriter **cannot** read which user without **terminating** QUIC.
- Real demux = **L7 mux**: terminate QUIC+TLS, read peer HELLO (identity + PSK), connect to backend, splice. Connection IDs cannot be “handed off” to facaded like a TCP splice.
- **Outbound-only secondaries** (variant of 1/2): brokers that never listen still **dial** the mesh — QUIC-friendly, no shared listen port.

### SSH as the host mux (already in plan)

**Port 22 is already a multi-user demux** with identity (sshd). After auth, `ssh -L` / remote command reaches **that** user’s localhost broker. No custom UDP mux. See [SSH](#ssh-fallback-peer-transport--trust).

### What must stay off the public port

| Never on 54321 / mux backend exposed publicly | Why |
|-----------------------------------------------|-----|
| BIND / FACE UDS or their TCP equivalents | Clients are **local-only**; public edge would bypass topology |
| Remote `--admin` without explicit allow | Deny-by-default (N3) |

Optional **broker↔broker handoff** after peer auth is a **separate** gate (see Proxy/handoff) — demuxer only gets you to the **right broker**, it is not a client fabric.

### Demo / build stance

- **Not required for N2–N4.** Network proof = beat A/B above (per-user or loopback+SSH).
- Demuxer (option 3) = **future ops component**, own plan/threat model — **non-goal** for this demo spine.
- Freeze: *multi-user host inbound = one peerable user, primary-edge, outbound-only, or SSH:22; single UDP port is not multi-tenant.*

---

## QUIC (primary peer transport)

### What / why

QUIC (RFC 9000): UDP + TLS 1.3 in one handshake; multiplexed streams; 0-RTT; connection migration. Facade uses **picoquic** (sibling tree) + picotls. ALPN: `"facade"`.

Why Facade cares: encryption without a second product, reliability for trees/vars, no head-of-line blocking across surfaces, migration for laptops/phones — **as the pipe between brokers**.

### Role under this topology

| Endpoint | Role |
|----------|------|
| facaded listens `quic://…` | Accept **peer brokers** (and loopback tests) |
| facaded dials `quic://peer` | Outbound **peer** connection per user config |
| face/app/ctl | **Never** dial `quic://` for multi-host (local UDS only) |
| `test/quic` | Loopback client/server transport smoke |

Config (already named in tree; wiring = build plan):

```ini
[broker]
listen = unix://$FACADE_HOME/sock/facaded.sock
face_listen = unix://$FACADE_HOME/sock/face.sock

[transport]
quic_listen = quic://0.0.0.0:4433    ; opt-in; refuse non-loopback without peer auth
quic_cert = …
quic_key = …
quic_psk = …                         ; demo shared secret on peer HELLO

[peers]
peer = quic://host-b.example:4433    ; user-configured; only these
; peer = ssh://…                     ; later / via tunnel
```

### picoquic notes

- Sibling: `../picoquic/` (from facade repo) — `build/libpicoquic-core.a` + picotls. **Do not silent-delete.**
- Not PIC → link into **executables** (`facaded`, tests), not `libfacade-broker.so`.
- Link order: picoquic-log and picoquic-core circular → `--start-group` / `--end-group`; then picotls + `-lssl -lcrypto`.
- Certs for demo: `$FACADE_HOME/certs/` self-signed OK **with non-claim**; not production keys in git.
- Test: `make -C test/quic` — **`PICOQUIC_DIR` from `config.mk` (`../picoquic`)**, not `~/dev/picoquic`.

### Alternative QUIC engines (community discussion — not decided)

Demo/build plan uses **picoquic** (already in tree, N0 green). Other options for a later committee pass — **do not swap mid-demo**:

| Engine | Package / source | Shape | Notes for Facade |
|--------|------------------|-------|------------------|
| **picoquic** (current) | sibling `../picoquic` + picotls | Own packet loop thread → self-pipe → our `poll()` | Wired behind `transport.h`; RFC-author impl; keep until it hurts |
| **ngtcp2** | Debian: `libngtcp2-dev` + `libngtcp2-crypto-gnutls-dev` (also pairs with OpenSSL/picotls from source) | **Sans-I/O** — you own UDP sockets + event loop | “You own the loop” matches Facade’s poll model *in theory*; would mean rewriting `quic_transport.c` (sockets, crypto helper, CC, streams). Clean Unix C API; no HTTP/3 needed for peer link |
| **OpenSSL 3.5 native QUIC** | `libssl-dev` (Debian 13+) | `SSL*` client/server methods | Familiar TLS stack; still a full transport rewrite; no third-party QUIC lib |
| **msquic** | Microsoft repo / `libmsquic` | Own worker threads, GSO/XDP | Production throughput; heavier runtime model than Facade wants |
| **lsquic** | LiteSpeed, needs BoringSSL | HTTP/3-centric | BoringSSL not in Debian; overkill for broker peer wire |

**Community question:** stay on picoquic (embeddable, already proven in `test/quic`) vs **ngtcp2 via apt** (distro-managed, sans-I/O into *our* poll loop, less vendored tree)? Either way the **transport ops interface stays** — engine is behind `quic://` dispatch. Decision belongs with the same committee as peer identity (`multihost`-era open questions), not the demo critical path.

### Honest status (2026-12-16)

| Piece | Status |
|-------|--------|
| `com/quic_transport.c` + transport ops | In tree; into `libipc.a` when `HAVE_QUIC` |
| `transport.c` dispatch | NNG always; QUIC after `transport_register` (via `facade_broker_register_transport` bridge — libipc hidden in `.so`) |
| picoquic sibling built | **Yes** — `b561872` (2026-12-16 pull + rebuild; fusion OFF → Makefiles link core/minicrypto/openssl only) |
| `facaded` linked `HAVE_QUIC` + register + listen | **Yes (N1)** — picoquic/picotls/OpenSSL into **exe only**; `facaded --quic-listen quic://127.0.0.1:4433` accepts `test/quic` client (2026-12-16) |
| Demo certs | `tools/quic_certs.sh` → `$FACADE_HOME/certs/` (self-signed, non-claim) |
| Client `ipc_client_connect` → `quic://` | **No** — always `nng_dial` UDS path |
| FACE_HELLO PSK **check** (broker) | Partial (when `quic_psk` set) |
| FACE_HELLO PSK **send** (peer/client) | **Yes** — peer HELLO carries PSK (thin; committee owns identity) |
| Peer broker link (session bridge) | **Yes (N2)** — `[peers]` share → remote face; tree+var+signal round-trip (`test/quic/test_peer.sh`) |
| `test/quic` Makefile default path | **Fixed** — uses `config.mk` `PICOQUIC_DIR` (`../picoquic`) |
| Live `~/.facade/config` | UDS only; no `quic_listen` / peers |

Older docs claimed “remote face ✅ / facaded QUIC ✅” — **overclaims**; truth is the table above.

---

## SSH (fallback peer transport + trust)

SSH is everywhere; port 22 usually open. For this topology SSH is **how two brokers reach each other when UDP is hostile**, and optionally **who** is trusted (sshd already authenticated the machine/user). For the **minimum network demo**, SSH can be the **primary carrier** (beat A above): prove two-host Facade first; native QUIC is the headline when UDP works.

> **N5 status (2026-12-17): not built.** The SSH *option* is documented here and in [N5](#n5--ssh-option--deferred-to-committee) for the **Facade Central Committee** to accept, reshape, or drop. Operator did not implement a scripted beat or `ssh://` client; see N5 for the decision brief, options, and risks. QUIC LAN (N4) remains the shipped network proof.

### How QUIC interacts with sshd

**They do not speak to each other.** QUIC is UDP; sshd is TCP/22. SSH only **carries bytes** (or provides identity), it does not terminate or route QUIC.

```text
peer broker ──QUIC/TLS──► [optional: bytes inside ssh -L over TCP/22] ──► local facaded quic://127.0.0.1:…
```

| Role | What SSH does | What it does not do |
|------|---------------|---------------------|
| Tunnel | `ssh -L` moves packets between localhost ports | Parse ALPN, PSK, or Facade wire |
| Identity | sshd authenticates `user@host` before the tunnel exists | Replace peer HELLO PSK on the QUIC path (unless committee says “tunnel = auth”) |
| Multi-user mux | 22 already demuxes **users** → that user’s local forward | Accept `user@host:~/.facade/sock/….sock` as an SSH destination |

**SSH cannot connect to a UDS path.** `user@remote:~/.facade/sock/…` is not an SSH URI. Reaching a remote socket = run something *on* that host (shell, `socat` over SSH, forced command). Mesh clients still **never** dial foreign UDS — only broker↔broker (possibly tunneled).

### Demo beat (client-only tunnel; no SSH server inside facaded)

```bash
# On host B (app) — forward local port to host A's (face) peer listener (QUIC or tcp on loopback on A)
ssh -L 127.0.0.1:14433:127.0.0.1:4433 user@host-a
# facaded B peer config: quic://127.0.0.1:14433  (QUIC still ends on A's facaded)
```

Or: A listens `tcp://127.0.0.1:PORT` behind the tunnel; B dials `tcp://127.0.0.1:14433` — SSH is the auth; no custom crypto. Same **peer/session wire** either way.

| Piece | Demo |
|-------|------|
| `ssh -L` recipe | **Required documentation** (beat A can be the network proof) |
| `ssh://` scheme + `ssh_transport.c` | Optional (N5+); spawn `ssh -L`, dial localhost |
| SSH key fingerprint allowlist on peer | **Committee / later** — not demo PSK replacement yet |
| Remote exec `ssh user@host facaded` | Deploy pattern (`tools/deploy.sh`), not wire protocol |

### QUIC vs SSH (peers)

| | QUIC | SSH |
|--|------|-----|
| Auth today | TLS + shared PSK scaffold | Trust existing sshd |
| Firewall | UDP often blocked | TCP/22 |
| Perf / migration | Better / yes | Worse / no |
| Server | picoquic in facaded | sshd already there |
| Multi-user one port | Needs mux (above) or per-user ports | **Native** (sshd) |

**Use QUIC when UDP works; SSH when it doesn’t (or as the minimal two-host proof).** Same peer/session wire either way.

---

## Proxy / relay / handoff (future; not demo)

> Merged from old `todo/proxy.md`. **Phases 1–4 status corrected** (see Honest status). Relay/handoff remain **proposed**.

### Data path after peer authorization

Same shape as **local handoff**: brokers establish + authorize the peer/session first; **then** they **may** hand off direct app ↔ face data-path comms so every var need not re-enter both brokers’ session SM.

**Handoff is optional and conditional — only if it is possible and safe:**

| Gate | Rule |
|------|------|
| Authorized first | No direct path without completed peer auth + user-config allow |
| Possible | Both ends reachable for a direct channel (or equivalent dumb lane); if not, stay broker-mediated |
| Safe | Local broker remains **control plane**: policy, re-handoff, teardown; direct path must not bypass user prefs or open an unauthenticated client dial |
| Fail closed | If safety/reachability checks fail → keep broker-mediated path; never “upgrade” blindly |

Default for the demo spine: **broker-mediated** (proven, simplest). Direct handoff = optimization when gates pass — not a requirement for first green.

### Relay (opaque forwarder — **not** broker federation)

When both ends lack inbound reachability: a **relay** forwards **encrypted QUIC packets** without parsing Facade. Distinct from peer brokers (which *do* speak Facade). Dexterity/NAT mesh → [`dexterity.md`](todo/dexterity.md); **non-goal for demo**.

### Handoff / session transfer (product, later)

After peer link is up and a session is authorized, brokers **may** hand off direct app ↔ face data comms (like local handoff) — **only if possible and safe** (see Data path gates). Hot reload / `CMD_SWITCH_FACE` / person-to-person / agent delegation remain **design ideas** under this umbrella but are **not** the network demo spine. Agent faces still attach through the **local** broker.

### Discovery

Demo: **static config peers only**. mDNS / DNS SRV / gossip = later (`scale.md`).

---

## Auth — initial planning (demo scaffold + committee boundary)

### Principles (freeze for demo; committee owns product identity)

1. **Transport ≠ identity ≠ authz.**
2. **Peer channel:** QUIC ⇒ TLS 1.3 always; optional shared `quic_psk` (or equivalent) on the **broker peer HELLO**. SSH path ⇒ trust sshd; still no open admin on `0.0.0.0` without intent.
3. **Local identity stays `SO_PEERCRED`** on UDS — unchanged.
4. **Fail closed.** No QUIC listen unless configured; refuse/warn non-loopback listen without peer auth; no bind admin / ctl `--admin` path to a remote broker without explicit config allowlist.
5. **No new auth opcodes.** Auth material lives in HELLO payload / config, not a parallel wire protocol.
6. **Everything remote is user config:** `[peers]`, share/allow lists, deny defaults — never “open to the internet because QUIC is up.”
7. **Demo non-claims are part of Done** (below).
8. **Committee decides later:** peer principal keys vs SSH fingerprints vs mTLS; PSK sunset; multi-user; whether peer may drive admin at all.

### What the demo implements (thin)

| Control | Demo behavior |
|---------|----------------|
| TLS | Always on for QUIC |
| Peer PSK | Required when `quic_psk` set; **required for any non-loopback `quic_listen`** (refuse or hard-warn) |
| Peer HELLO fail | Log peer + reject; no session bridge |
| Local TAKE / face attach policy | Must **not** be granted to an unauthenticated remote peer as if it were local |
| Remote admin / ctl `--admin` | **Default deny** on peer path; allow only via explicit config |
| Wire | No auth opcodes |

**Out of demo scope:** `authorized_keys` tables, mTLS CA ops, token refresh, multi-user co-drive, revocation UX.

### What “initial auth planning” still must decide (committee)

Open questions (from old multihost + this topology):

1. **Peer principal:** one shared PSK forever vs per-peer PSK file vs SSH host/user fingerprint vs mTLS client cert on the QUIC peer connection?
2. **Key home:** file beside config (`authorized_keys`-style) vs DB? — **prefer file** (authz policy never in DB; matches admin allowlist philosophy).
3. **PSK sunset:** keep as single-operator shortcut, or drop after keys land?
4. **Directionality:** same peer credential both ways, or A-trusts-B ≠ B-trusts-A?
5. **What a peer may import:** read-only tree/vars vs allow signals/ctl from the remote user’s **local** ctl (always via local broker)?
6. **App vs face:** both sides always local — so “app vs face auth” becomes **“which sessions may cross the peer link”** (config), not two client auth stacks.
7. **Admin across peer:** ever, or local-only forever?

**This doc does not pick a final identity system.** Demo = PSK scaffold + deny-by-default + non-claims.

### Non-claims (paste into demo script / README)

**The demo shows:**

- Each host runs **its own** facaded; apps/faces/ctl use **local UDS only**
- **Broker↔broker** over **QUIC** (TLS 1.3 + shared PSK) **and/or SSH-tunneled** loopback (sshd as carrier/identity)
- User **config** chooses peers and what is shared; deny-by-default remote admin
- Local UDS path unchanged and still the default
- (If built) one public port discussion = **not** multi-tenant — see Single public port

**The demo does not show:**

- Multi-user identity, per-principal keys, revocation, or mTLS PKI
- A production remote-access / multi-tenant product
- A 54321 demuxer / shared UDP edge across users (future ops, non-goal here)
- Broker mesh, gossip, or NAT traversal
- Auth baked into new wire opcodes
- Faces or apps dialing across the network on their own
- SSH to `user@host:~/.facade/sock/….sock` (not an SSH address)

**Committee later:** keys vs SSH fingerprints vs mTLS; PSK sunset; peer admin policy; mesh vs pairwise only.

---

## Build plan (N0–N7)

Order: **picoquic green → facaded HAVE_QUIC → peer link → config/deny → LAN golden path (no netns) → SSH fallback → docs → PLAN tick.**

### N0 — picoquic / test hygiene

- Confirm `../picoquic/build/libpicoquic-core.a` + picotls.
- Fix `test/quic/Makefile`: use `config.mk` `PICOQUIC_DIR` / `../picoquic` (drop `~/dev/picoquic` default).
- `make -C test/quic` green; `HAVE_QUIC=1` on com rebuild.
- Never silent-delete the sibling; note any “temporary bug” here if it recurs.

**Done when:** `test/quic` passes.

### N1 — Link QUIC into facaded

- Broker Makefile: when picoquic present, `-DHAVE_QUIC`, link `quic_transport.o` + picoquic/picotls/OpenSSL **into the exe** (not the `.so`).
- `transport_register(&quic_server_ops, &quic_client_ops)` before listener init.
- Certs under `$FACADE_HOME/certs/` (openssl one-liner in `tools/` or install doc); demo self-signed + non-claim.

**Done when:** `facaded --quic-listen quic://127.0.0.1:4433` logs listener start and accepts a `test/quic` client.

### N2 — Peer link (broker ↔ broker) — **replaces old “face dials quic”**

1. Config: `[peers] peer = quic://host:port` (+ `quic_psk`).
2. facaded **dials** configured peers (and/or accepts inbound peer on `quic_listen`) using `transport_client_ops` / server ops.
3. **Peer HELLO** (or reused FACE_HELLO with peer role — pick simplest that does not fork auth): send/verify PSK; establish bridge session.
4. **Minimal bridge semantics for demo:** opt-in sessions/vars/signals marked shareable in config flow A↔B so a **local** face on A can render an **app** on B; ctl on either host drives via **its local** broker.
5. App/face/ctl **stay on UDS** — no client `quic://` multi-host path required for the beat.
6. Lifecycle **20/20 on pure local UDS** still green (bridge off = no behavior change).

**Done when:** two processes (two netns later) : app+facaded B, face+facaded A, peer up over QUIC, tree+var+signal round-trip; local-only config unchanged. **Green 2026-12-17** — `test/quic/test_peer.sh` (two homes on one host; same wire as two-ns).

### N3 — Config prefs + deny-by-default auth

| Control | Behavior |
|---------|----------|
| Non-loopback `quic_listen` without peer auth | Refuse or hard warn |
| Wrong PSK | No peer bridge |
| Share/allow lists | Only configured sessions/vars cross |
| Remote admin / ctl `--admin` | Denied unless explicit allowlist |
| Local TAKE policy | Not inherited by unauthenticated peers |

**Done when:** wrong PSK fails; unshared session does not cross; remote admin refused by default. **Green 2026-12-17** — `test/quic/test_auth.sh` ALL PASS (wrong PSK / unshared / B empty share / remote admin / non-loopback refuse); N2 `test_peer.sh` + lifecycle 20/20 still green.

### N4 — LAN-peer golden path (no netns) then two-host

**Revised:** Facade cannot assume root or `CAP_NET_ADMIN` — **no netns/veth**.

1. Script: `test/quic/test_net.sh` — two-home layout; **peer URI configurable** (`PEER=quic://host:4433`, `FACADE_PEER_IP`).
2. Default peer = **non-loopback host LAN IP** + PSK (proves QUIC leaves `127.0.0.1`, no privileges). Override for a real second machine. If only loopback: honest DEFERRED — **never fake two-ns**.
3. Beats: app+facaded B, face+facaded A, peer QUIC; `facade-ctl` `sessions` on B (owns app session) and `sessions`/`take`/`set`/`signal`/`release` on A (face host / drive seat); acme load/reload **only if applicable** (hello demo: not applicable).
4. Two-host: same script against a `deploy.sh` target with `PEER=quic://<host>:4433 N4_REMOTE=1` when one exists; **record pass/fail OR “deferred — no second host”** here.
5. Open point recorded: `take` on B for `peer://` (role=1) → tree timeout (not inventing ctl-over-QUIC); sessions-only on B. Full ctl drive sequence runs on A.

**Done when:** green on best available network path without mid-run debug; two-host result recorded (incl. deferral).

### N5 — SSH option — **deferred to committee**

**Status: not built. Deferral recorded (N5 done-when satisfied).**  
**Decision owner: Facade Central Committee** (peer identity, transport policy, demo claims). This plan does **not** pick SSH over QUIC, does **not** add `ssh://` to the wire, and does **not** treat localhost `ssh -L` as a two-host proof.

#### Why deferred (not “impossible”)

| Factor | Observation (2026-12-17) |
|--------|---------------------------|
| Second host | No configured `deploy.sh` target; two-host SSH beat cannot run end-to-end here. |
| Local tunnel auth | `sshd` listens on :22, but unattended `ssh -L` to `localhost` needs a key in `authorized_keys` that this operator chose not to change for a demo. |
| Network proof already green | N4 `test_net.sh` proves QUIC off loopback without root/`CAP_NET_ADMIN`. SSH is **insurance**, not the only path. |
| Policy call | Whether sshd identity *is* peer identity, whether `ssh://` belongs in facaded, and what the demo may claim are **committee** questions — not demo-script questions. |

#### What SSH would be (same peer wire, different carrier)

SSH does **not** parse Facade, ALPN, or PSK. It only **forwards TCP** (and optionally answers “who may open the tunnel”):

```text
# Host B (app / client)                   # Host A (face — already running facaded)
ssh -L 127.0.0.1:14433:127.0.0.1:4433 user@host-a
# B config: peer = quic://127.0.0.1:14433
# A config: quic_listen = quic://127.0.0.1:4433 + quic_psk
# Bytes: B ──QUIC──► :14433 ══ ssh -L over :22 ══► A :4433
```

Optional variant (not built): A listens `tcp://127.0.0.1:…` behind the tunnel; B dials `tcp://127.0.0.1:14433` — SSH is the crypto/auth; same session/share wire. `tcp://` is still **future** transport in this tree (see transports table above).

Full mechanics, non-claims, and QUIC↔sshd interaction: **[SSH (fallback peer transport + trust)](#ssh-fallback-peer-transport--trust)** earlier in this file.

#### Options the committee can choose

| # | Option | What ships | Effort | Demo claim if chosen |
|---|--------|------------|--------|----------------------|
| **S0** | **Stay QUIC-only** (status quo after this deferral) | Docs only (this section + SSH recipe above). N5 closed as deferred. | None | “Network proof = QUIC LAN; SSH not in demo.” |
| **S1** | **Documented recipe only** | Keep/expand `ssh -L` how-to; no test, no `ssh://` in code. | Docs | “Operator *may* tunnel; not exercised in CI.” |
| **S2** | **Scripted localhost beat** | `test/quic/test_ssh.sh`: loopback QUIC + `ssh -L` to localhost + share bridge asserts. Needs key auth to localhost (or documented setup). | Small test | “Tunnel recipe works on one box.” **Not** two-host. |
| **S3** | **Real two-host SSH beat** | Same script with `PEER`/`ssh` to a second machine via `deploy.sh`. | Medium + second host | “Two-host Facade over sshd carrier.” Closest to old beat A. |
| **S4** | **First-class `ssh://` client** | `com/ssh_transport.c`: spawn `ssh -L`, dial forwarded port; optional `peer = ssh://user@host:…`. | Medium transport | “Peer config can name SSH.” Still client-only; no SSH server in facaded. |
| **S5** | **Tunnel = peer identity** | Committee policy: sshd auth replaces or supplements PSK HELLO; optional key-fingerprint allowlist. | Design + auth work | Strong identity story — **explicitly out of scope until committee owns it.** |

**Recommendation of this plan (not a decision):** keep **S0** until a second host exists or UDP is actually hostile; prefer **S2** over **S3** if a cheap recipe proof is wanted; treat **S4/S5** as product/auth work, not demo blockers. N4 already satisfies “network proof.”

#### Do we need it?

- **Yes, if** UDP/firewall will be common in the field, or the project wants sshd as the trust narrative (multi-user already demuxes on :22).
- **No, if** LAN QUIC + PSK scaffold is enough for the demo and non-claims already say identity is committee-owned.

N5 was ordered as “parallel; can be the network proof.” **N4 became the network proof instead.** SSH remains optional insurance.

#### Risks (if anyone builds S2–S5 later)

1. **Overclaim** — localhost tunnel ≠ two-host; “SSH done” ≠ identity done.
2. **Conflation** — tunnel (carrier) vs PSK/HELLO (peer auth) vs sshd (host/user). Mixing them silently is how demos lie.
3. **Scope creep** — auto-spawn tunnels, bastions, `ssh user@host:~/.facade/sock/…` (invalid), remote facaded lifecycle.
4. **Timebox** — plan risk table: *SSH half-done → timebox N5; QUIC LAN is the required beat.*
5. **Local ops** — long-lived `-L` processes, port collisions (e.g. 14433), key material in test homes.
6. **Non-goals** — no SSH server inside facaded; mesh/NAT/54321 demux remain non-goals above.

#### Decision questions for the committee

1. Is **sshd** an acceptable **peer trust** anchor (S5), or only a **byte carrier** with PSK unchanged?
2. Should `peer = ssh://…` be a **supported config** (S4) or forever “operator runs `ssh -L` by hand” (S1/S2)?
3. What may the **demo/README claim** when SSH is used (and what must stay non-claim)?
4. Does a **scripted localhost beat** (S2) count as done for any future gate, or only **two-host** (S3)?
5. Who owns **key fingerprint allowlists** vs PSK sunset (cross-ref auth open questions above)?

**Done when (this plan):** one scripted SSH beat **or** deferral written here.  
**Result: deferral written 2026-12-17 — N5 not built; options S0–S5 above for Facade Central Committee.**

### N6 — Docs / tooling

- Demo one-pager: topology, ports, PSK, peer config, **non-claims**.
- `install.md` / `config.md`: `quic_listen`, `[peers]`, certs (link `debug_logs.md` for logs only).
- `tools/demo_remote.sh` note in `deploy.sh`.
- **Do not** edit `facade/spec/**`.

**Done when:** non-claims in demo doc; config/install updated. **Green 2026-12-17** — [`demo_peer.md`](demo_peer.md) one-pager; `config.md` `[transport]`/`[peers]`; `install.md` peer/QUIC section; `deploy.sh` + `tools/about.md` note for planned `demo_remote.sh`.

### N7 — PLAN tick

- Phase 2: two-ns/two-host peer golden path green.
- Phase 6: security notes = this scaffold + “committee owns identity.”
- Final gate: lifecycle 20/20 on UDS.

**Done when:** PLAN Phase 2/6 notes updated; lifecycle still 20/20. **Green 2026-12-17** — `PLAN.md` Phase 2 = partial (LAN golden path green, two-host deferred) + Phase 6 = partial (PSK/deny green; identity = committee); lifecycle **20/20**.

> Note: “two-ns” in older bullets was **revised out** of N4 (no root/netns). Phase 2 records **LAN QUIC** golden path + deferred two-host instead.

---

## Explicit non-goals (this plan)

- Dexterity / NAT relay mesh ([`dexterity.md`](todo/dexterity.md) left in place)
- WebSocket / VSOCK / Bluetooth / USB transports (**discussion only** in [Future transports & embedded HMI](#future-transports--embedded-hmi-discussion--not-built) — not scheduled)
- OSC / MIDI as Facade transports (edge gateways only, same section)
- Multi-viewer / multi-user co-drive
- **54321 multi-user demux / shared public UDP edge** (see Single public port — future ops)
- Broker gossip mesh / subscription routing ([`scale.md`](todo/scale.md))
- Changing broker session SM for concurrency or auth
- Restoring removed external prior-art HTML
- Editing `facade/spec/**`
- Final auth product (committee)

---

## Risks

| Risk | Mitigation |
|------|------------|
| picoquic “temporary bug” | Keep sibling; N0 pins test path; never silent-delete |
| Peer bridge breaks local UDS | Off by default; URI/config gated; lifecycle 20/20 every gate |
| PIC / link pain in `.so` | QUIC only in **exe** |
| Geeks see PSK as bad auth | Non-claims + deny-by-default + no README overclaim |
| Scope creep to full mesh | Pairwise configured peers only; mesh → scale.md |
| SSH half-done | Timebox N5; QUIC LAN is the required beat |
| Peer wire design stalls N2 | Smallest shareable session path first; freeze auth opcodes = none |

---

## Done when (this plan)

- [x] N0: picoquic verified (`b561872`); `test/quic` green with `../picoquic`
- [x] N1: facaded listens `quic://` when configured (exe-only HAVE_QUIC; `test/quic client` accepts)
- [x] N2: **two brokers** peer over QUIC; local face on A shows app on B (`test/quic/test_peer.sh` ALL PASS; lifecycle 20/20)
- [x] N3: wrong PSK fails; share/deny + remote admin deny by default (`test/quic/test_auth.sh` ALL PASS; lifecycle 20/20)
- [x] N4: LAN-peer golden path green without netns/root (`test/quic/test_net.sh` ALL PASS on `192.168.1.11`); two-host **deferred — no second host**
- [x] N5: SSH **not built** — deferral + committee decision brief (options S0–S5) recorded under N5; QUIC LAN remains the network proof
- [x] N6: non-claims in demo doc (`demo_peer.md`); config/install updated; `deploy.sh` notes planned `demo_remote.sh`
- [x] N7: PLAN Phase 2/6 notes updated (LAN peer path + committee-owned identity); lifecycle still **20/20**
- [ ] Final peer identity **not** invented here — open questions handed to committee
