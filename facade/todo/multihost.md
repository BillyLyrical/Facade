# Multi-host — QUIC spine + simple auth for multi-user

> Status: Proposal
> Date: 2026-12-15
> Related: `proxy.md`, `ssh.md`, `dexterity.md`, `transports.md`, `../PLAN.md` (demo track)

## Why

Multi-user multi-host implies two things that are easy to conflate:

1. **Transport** — get the wire protocol across machines
2. **Auth** — know *who* connected, and what they may do

QUIC transport is largely already in tree (`proxy.md` phases 1–4, `com/quic_transport.c`,
sibling `../picoquic/` built). Auth is not: today is one shared `quic_psk` string in
FACE_HELLO. That is enough for a one-operator, two-machine demo and wrong for a second user.

## What we already have

| Piece | Where | Status |
|-------|--------|--------|
| picoquic + picotls + OpenSSL | `../picoquic/` (built) | Ready |
| QUIC transport (ALPN `facade`, self-pipe → poll) | `facade/src/com/quic_transport.c` | Implemented |
| Broker QUIC listener / CLI | `main.c` `HAVE_QUIC`, `--quic-*` | Optional link (not PIC) |
| FACE_HELLO PSK check | `session/face_handlers.c` | Shared secret only |
| Local identity | `SO_PEERCRED` → `/proc/pid/exe` | UDS only |
| Deny-by-default admin intent | `PLAN.md` Phase 6 | Not fully demoed over QUIC |

## Principles

- **Channel security ≠ principal identity.** picoquic/picotls give TLS 1.3. Who the peer *is*
  stays app-layer (PSK now; keys later).
- **Demo does not need multi-user auth.** Ship QUIC + locked-down PSK first.
- **When multi-user is real: boring keys, not PKI.** Prefer `authorized_keys`-style list or
  SSH fingerprint over inventing mTLS CA ops for v1. mTLS stays the QUIC-native upgrade path
  (certs already work in picoquic).
- **Dexterity is out of scope** until both ends are NAT’d/UDP-blocked (`dexterity.md`).
  Direct QUIC + good auth is enough when IPs are routable.
- **SSH is transport + fallback identity**, not a second protocol (`ssh.md`): `ssh -L` tunnel
  to the existing listener; optional key fingerprint allowlist.

## Layers (do not complect)

```
Transport   unix:// (local)  |  quic:// (demo LAN)  |  ssh:// tunnel (firewall fallback)
Identity    SO_PEERCRED (local)  |  key/token/SSH fp (remote)  |  PSK (demo scaffold)
Authz       session boundary; admin allowlist in config only; deny-by-default on QUIC
Relay       dexterity — later, only if NAT forces it
```

## Phases

| Phase | What | Depends |
|-------|------|---------|
| 0 | **Demo spine:** enable `HAVE_QUIC`, certs + PSK from config, A=app / B=face golden path, deny-by-default ctl/admin over QUIC | picoquic build (done) |
| 1 | **Harden demo auth:** no bind admin / no ctl `--admin` on remote without PSK; log peer on FACE_HELLO fail | Phase 0 |
| 2 | **Key/token identity** when second user is real: replace PSK with per-principal list (or SSH fp); revoke one key without breaking everyone | Phase 1 |
| 3 | **SSH transport** client-only (`ssh -L`, `ssh://` URI); optional key auth path from `ssh.md` | Phase 0 (parallel OK) |
| 4 | **mTLS** on QUIC if keys feel insufficient (picotls certs) | Phase 2 |
| 5 | **Dexterity / mesh** only if demo or users hit NAT/UDP wall | Phase 0–2 |

## Demo bar (from PLAN)

- Two machines (or two netns), LAN direct QUIC only
- Same wire as local; ctl `take`/`set`/`signal`/`release` + acme load/reload across the wire
- PSK + deny-by-default; local TAKE policy must not leak onto QUIC unauthenticated

## Non-goals (this todo)

- Multi-user co-drive / multi-viewer (v2 productization)
- Dexterity relay mesh, WebSocket fallback
- Full PKI / certbot ops for a demo-sized team
- Changing wire opcodes for auth (auth stays in HELLO payload / config)

## Open questions

1. **Key home:** file next to config (`authorized_keys` format) vs DB table? Config file
   matches admin allowlist philosophy (never DB for authz policy).
2. **PSK sunset:** keep PSK as “single-operator shortcut” forever, or drop after Phase 2?
3. **App vs face auth:** same principal list both ways, or face-only for demo?
4. **test/quic Makefile** defaults `PICOQUIC_DIR` to `~/dev/picoquic` — align with
   `config.mk`’s `../picoquic` discovery when next touching that test.

## Done when

- [ ] Phase 0 golden path green on two hosts without mid-demo debugging
- [ ] Phase 1: remote admin/ctl paths fail closed without credentials
- [ ] Phase 2 decision recorded (keys vs SSH vs mTLS) before second user onboarded
- [ ] This doc updated with pass/fail notes as phases land
