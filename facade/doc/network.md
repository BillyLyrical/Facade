# Network / Multi-host — topology, transports, auth (spec + build plan)

> Status: **Spec + build plan** (demo spine). Auth *product* identity = **dev committee later**.  
> Date: 2026-12-16 (consolidated)  
> Supersedes (deleted, in git history): `doc/quic.md` · `todo/multihost.md` · `todo/network.md` · `todo/proxy.md` · `todo/ssh.md` · `todo/transports.md`  
> Related: [`dexterity.md`](../todo/dexterity.md) (NAT relay — **out of scope**) · [`scale.md`](../todo/scale.md) (future broker mesh) · [`browsing.md`](../todo/browsing.md) (`face://`) · [`session_model.md`](../todo/session_model.md) · [`../PLAN.md`](../PLAN.md) Phase 2 / 6 / 7 · [`ipc_flow.md`](ipc_flow.md) · [`config.md`](config.md) · [`../src/com/plan.md`](../src/com/plan.md)

---

## Why this doc exists

The demo must prove **Facade operates across a network** without inventing a custom identity product or overclaiming “secure multi-user.”

It also freezes the **multi-host topology** so we stop re-litigating it: **one broker per `user@host`; clients never dial the network; remote is broker↔broker only.** The local broker is how the user keeps control (config prefs, allow/deny, what is exposed).

**Demo bar (non-negotiable):**

1. App on host A, face on host B — **same wire as local**, each side talking only to **its own** facaded.
2. Two inter-broker protocols: **QUIC** (headline) and **SSH** (firewall / trust-by-sshd fallback).
3. Auth for demo = **TLS in transit + one shared secret on the peer link** + **deny-by-default** remote admin/ctl. Not multi-user. Not mTLS CA. Not new wire opcodes for auth.
4. Written **non-claims** in the demo one-pager (what it does / does not do / what the committee decides later).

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
- **Broker↔broker mesh / gossip** (many peers, subscriptions) is **future** ([`scale.md`](../todo/scale.md)); this spec is **configured pairwise peers**, not a mesh.

### Diagram (demo)

```
  Host A (user@A)                         Host B (user@B)
  ┌─────────────────────────┐             ┌─────────────────────────┐
  │ app (hello/acme)        │             │ face (veneer/flint)     │
  │ facade-ctl / acme       │             │ facade-ctl (local only) │
  └───────────┬─────────────┘             └───────────┬─────────────┘
              │ unix://…/facaded.sock                 │ unix://…/face.sock
              ▼                                       ▼
        ┌───────────┐     quic://A:4433 (or ssh) ┌───────────┐
        │ facaded A │ ══════════════════════════ │ facaded B │
        │ peers: B  │     user config prefs      │ peers: A  │
        └───────────┘   (allow / share / deny)   └───────────┘
```

Preferred demo beat: **A** = app + facaded (QUIC listen + peer B); **B** = face + facaded (peer A). ctl/acme run **on the host that owns the session they drive**, or over the peer link via **local** ctl → local broker → peer (never ctl→foreign UDS/QUIC as a client bypass).

### Why not “face dials remote broker”?

| | Face dials `quic://A` | Broker B ↔ broker A |
|--|----------------------|----------------------|
| Client control | Face chooses remote | **User config on B chooses peers** |
| Local story | B may have no real facaded role | B is always a full citizen |
| Auth edge | Every remote client authenticates to A | **One peer edge**, policy at each broker |
| Matches “everything is user prefs” | No | **Yes** |

Face-dial remains a **transport-level** capability (used by brokers and tests). It is **not** the multi-host product topology.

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
Wire protocol    MSG_NEW_SURFACE, FACE_HELLO, vars, signals, …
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

Decision checklist for a new transport: fd for poll? ordered+reliable? pair-bidirectional? multi-connection? CONNECT/DISCONNECT/MSG? natural auth/encryption/firewall profile? — if no fd and no sideband pipe, it cannot be a transport.

### Adding a transport (summary)

Implement server and/or client ops → expose fd → register in `transport.c` → scheme in `transport_scheme()` → `#ifdef HAVE_*` → unit + facaded integration test. **No protocol logic in the transport.**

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
[transport]
listen = unix://$FACADE_HOME/sock/facaded.sock
face_listen = unix://$FACADE_HOME/sock/face.sock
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
| `transport.c` dispatch | NNG always; QUIC after `transport_register` |
| picoquic sibling built | **Yes** — `b561872` (2026-12-16 pull + rebuild; fusion OFF → Makefiles link core/minicrypto/openssl only) |
| `facaded` linked `HAVE_QUIC` + register + listen | **No** (Makefile “not linked at this stage”) |
| Client `ipc_client_connect` → `quic://` | **No** — always `nng_dial` UDS path |
| FACE_HELLO PSK **check** (broker) | Partial (when `quic_psk` set) |
| FACE_HELLO PSK **send** (peer/client) | **Missing / unverified** |
| Peer broker link (session bridge) | **Not implemented** |
| `test/quic` Makefile default path | **Fixed** — uses `config.mk` `PICOQUIC_DIR` (`../picoquic`) |
| Live `~/.facade/config` | UDS only; no `quic_listen` / peers |

Older docs claimed “remote face ✅ / facaded QUIC ✅” — **overclaims**; truth is the table above.

---

## SSH (fallback peer transport + trust)

SSH is everywhere; port 22 usually open. For this topology SSH is **how two brokers reach each other when UDP is hostile**, and optionally **who** is trusted (sshd already authenticated the machine/user).

### Demo beat (client-only tunnel; no SSH server inside facaded)

```bash
# On host B — forward local port to host A's QUIC (or tcp) peer listener
ssh -L 127.0.0.1:14433:127.0.0.1:4433 user@host-a
# facaded B peer config points at 127.0.0.1:14433 (or a small tcp:// listener)
```

Or documented recipe: facaded also listens `tcp://127.0.0.1:PORT` **behind** `ssh -L`; peer dial uses `tcp://` — SSH is the auth; no custom crypto.

| Piece | Demo |
|-------|------|
| `ssh -L` recipe | **Required documentation** |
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

**Use QUIC when UDP works; SSH when it doesn’t.** Same peer/session wire either way.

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

When both ends lack inbound reachability: a **relay** forwards **encrypted QUIC packets** without parsing Facade. Distinct from peer brokers (which *do* speak Facade). Dexterity/NAT mesh → [`dexterity.md`](../todo/dexterity.md); **non-goal for demo**.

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
- **Broker↔broker** over **QUIC** (TLS 1.3) with a **shared PSK** on the peer link
- Optional **SSH** path for environments that block UDP (if N5 shipped)
- User **config** chooses peers and what is shared; deny-by-default remote admin
- Local UDS path unchanged and still the default

**The demo does not show:**

- Multi-user identity, per-principal keys, revocation, or mTLS PKI
- A production remote-access / multi-tenant product
- Broker mesh, gossip, or NAT traversal
- Auth baked into new wire opcodes
- Faces or apps dialing across the network on their own

**Committee later:** keys vs SSH fingerprints vs mTLS; PSK sunset; peer admin policy; mesh vs pairwise only.

---

## Build plan (N0–N7)

Order: **picoquic green → facaded HAVE_QUIC → peer link → config/deny → two-ns proof → SSH fallback → docs → PLAN tick.**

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
4. **Minimal bridge semantics for demo:** opt-in sessions/vars/signals marked shareable in config flow A↔B so a **local** face on B can render an **app** on A; ctl on either host drives via **its local** broker.
5. App/face/ctl **stay on UDS** — no client `quic://` multi-host path required for the beat.
6. Lifecycle **20/20 on pure local UDS** still green (bridge off = no behavior change).

**Done when:** two processes (two netns later) : app+facaded A, face+facaded B, peer up over QUIC, tree+var+signal round-trip; local-only config unchanged.

### N3 — Config prefs + deny-by-default auth

| Control | Behavior |
|---------|----------|
| Non-loopback `quic_listen` without peer auth | Refuse or hard warn |
| Wrong PSK | No peer bridge |
| Share/allow lists | Only configured sessions/vars cross |
| Remote admin / ctl `--admin` | Denied unless explicit allowlist |
| Local TAKE policy | Not inherited by unauthenticated peers |

**Done when:** wrong PSK fails; unshared session does not cross; remote admin refused by default.

### N4 — Two-ns then two-host golden path

1. Script: `tools/demo_remote.sh` or `test/quic/` two-netns (fixed IPs).
2. Beats: app+facaded A, face+facaded B, peer QUIC; ctl `sessions`/`take`/`set`/`signal`/`release` **on the host that owns the drive path**; acme load/reload if applicable.
3. Then two real hosts via `deploy.sh` + config (`quic_listen`, certs, PSK, `[peers]`).
4. Record pass/fail in this file.

**Done when:** two-ns green without mid-run debug; two-host result recorded.

### N5 — SSH fallback (parallel, timeboxed)

- Document `ssh -L` peer recipe (S2: optional `tcp://127.0.0.1` behind tunnel, or QUIC-to-localhost).
- Optional: `ssh://` client ops later.
- **Or** record “SSH deferred; QUIC LAN only” as accepted demo limit.

**Done when:** one scripted SSH beat **or** deferral written here.

### N6 — Docs / tooling

- Demo one-pager: topology, ports, PSK, peer config, **non-claims**.
- `install.md` / `config.md`: `quic_listen`, `[peers]`, certs (link `debug_logs.md` for logs only).
- `tools/demo_remote.sh` note in `deploy.sh`.
- **Do not** edit `facade/spec/**`.

### N7 — PLAN tick

- Phase 2: two-ns/two-host peer golden path green.
- Phase 6: security notes = this scaffold + “committee owns identity.”
- Final gate: lifecycle 20/20 on UDS.

---

## Explicit non-goals (this plan)

- Dexterity / NAT relay mesh ([`dexterity.md`](../todo/dexterity.md) left in place)
- WebSocket / VSOCK / Bluetooth transports
- Multi-viewer / multi-user co-drive
- Broker gossip mesh / subscription routing ([`scale.md`](../todo/scale.md))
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
- [ ] N1: facaded listens `quic://` when configured
- [ ] N2: **two brokers** peer over QUIC; local face on B shows app on A
- [ ] N3: wrong PSK fails; share/deny + remote admin deny by default
- [ ] N4: two-ns golden path green; two-host pass/fail recorded
- [ ] N5: SSH peer beat green **or** deferral recorded
- [ ] N6: non-claims in demo doc; config/install updated
- [ ] N7: PLAN Phase 2/6 notes updated; lifecycle still 20/20
- [ ] Final peer identity **not** invented here — open questions handed to committee

---

## Changelog

- **2026-12-16 (N0):** picoquic sibling `git pull` → `b561872` (was 903 behind; stale CMake cache from `/home/masque/...` wiped, fresh configure + build). picotls `WITH_FUSION=OFF` — com/test Makefiles already optional-link fusion. **Bug fixed:** `quic_transport.c` `event_write` wrote event **struct** onto the self-pipe; NNG path writes **`ipc_event_t*`**. Readers treated type/handle bytes as a pointer (`0x100000001` crash). Aligned to pointer protocol. `test/quic` Server/Client **PASS**.
- **2026-12-16:** Consolidated `doc/quic.md` + `todo/{multihost,network,proxy,ssh,transports}.md` into this file; sources deleted (git history). **Topology normative change:** one broker per `user@host`; clients local-only; **remote = configured broker↔broker** over QUIC/SSH; local broker = user control point. **Data path:** after peer auth, brokers *may* hand off direct app↔face like local handoff — **only if possible and safe**; default demo stays broker-mediated. Auth = initial scaffold + committee open questions. Build plan N2 rewritten (peer link, not face dial). Honest status replaces overclaimed “remote face done.”
