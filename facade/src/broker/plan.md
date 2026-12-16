# broker — facaded + libfacade-broker

## Purpose

Reference broker: mechanism (`.so`) + policy host (`facaded` exe).
One broker per `user@host`. Clients (app/face/ctl) **only** local UDS.
Remote = **configured broker↔broker** only (`facade/doc/network.md`).

## Files

| File | Role |
|------|------|
| `broker.c` / `broker.h` | Public `facade_broker_*` API (FACADE_API) |
| `main.c` | facaded entry: config, policy hooks, poll loop |
| `facaded.c` / `facaded.h` | Core state, BIND/FACE/QUIC event dispatch |
| `transport_bridge.c` | Export `transport_register` into the `.so` (libipc hidden) |
| `session/` | Sessions, surfaces, FACE/BIND handlers, cross-app |
| `lifecycle/` | Surface SM, teardown, replace, crash |
| `peer.c` / `peer.h` | **N2/N3/N4:** peer dial + HELLO/PSK + share bridge + deny-by-default + proxy refresh |
| `spawn.c` | posix_spawn faces |
| `store/`, `blueprint/`, `i18n/`, `parse/`, `admin/` | Policy / support |

## Build notes

- QUIC **exe only** (picoquic not PIC): `HAVE_QUIC`, `../com/quic_transport.o` + picoquic/picotls/OpenSSL.
- `.so` embeds `libipc.a` with `--exclude-libs` — hosts register QUIC via `facade_broker_register_transport`.
- Certs: `tools/quic_certs.sh` → `$FACADE_HOME/certs/`.

## Peer link (N2)

```
Config:  [peers] peer = quic://host:port   (repeatable)
         quic_psk = …                      (transport section)
         share = * | appname[,appname…]    (what may cross)

Outbound: facaded dials each peer (transport_client_ops).
Inbound:  quic_listen accepts; first frame PEER HELLO + PSK.
Bridge:   shareable NEW_SURFACE → peer → local face on far side;
          FACE_READY / FACE_VAR / FACE_SIGNAL reverse over peer.
Clients stay on UDS. Bridge off = no behavior change (lifecycle 20/20).
```

## Deny-by-default auth (N3)

Policy: empty `quic_psk` never opens a peer link — **no loopback exemption**.
Committee owns identity; this is demo scaffold only (`network.md` N3).

| Control | Behavior |
|---------|----------|
| Non-loopback `quic_listen` + empty PSK | **Refuse** listener (`facaded_start`) |
| Empty `quic_psk` + `[peers]` | **Refuse** outbound dial (`peer_connect_all`) |
| Empty `quic_psk` inbound HELLO | **Reject** (never enters `peer_inbound`) |
| Wrong PSK | **Reject** + warn; no bridge |
| QUIC non-peer frames | **Drop** + warn (no `face_handlers` fallthrough) |
| Empty `share` on B | **Reject** inbound `NEW_SURFACE` |
| Empty / missing `admin` list | **Deny** all admin (`op_admin_allowed` fail-closed) |
| Peer sessions | Never set `is_admin` |

`test/quic/test_auth.sh` covers wrong PSK, unshared, remote admin, non-loopback refuse.
`test/quic/test_peer.sh` (N2) and lifecycle 20/20 must stay green.

## LAN golden path (N4 — no netns)

`test/quic/test_net.sh`: two homes, QUIC on non-loopback LAN IP + PSK.
`facade-ctl sessions` on A; full `take`/`set`/`signal`/`release` on B (face host).
`take` on A for `peer://` (role=1) → tree timeout (open point; sessions-only).

**Tricky:** role=2 `peer_proxy_connect` used to no-op when a proxy already
existed for the session. After face replace (mock_face → facade-ctl TAKE),
the proxy stayed on the dead URI — new face never saw `app_count>0`
(`set`/`signal`: “app not connected”). Fix: drop any existing proxy for the
session and reconnect on every FACE_HELLO (URI may have changed).

`test/quic/test_net.sh` + `test_peer.sh` + `test_auth.sh` + lifecycle 20/20
must stay green.

## Dependency graph

```
main → config, facaded_start/poll/stop
facaded → session, lifecycle, peer, transport (ops)
peer → session helpers, spawn, message/wire
session → lifecycle SM, surface (blueprint pipeline)
```

## Rules

- Do not edit `facade/spec/**`.
- Peer identity product = committee; demo = PSK scaffold + deny-by-default.
- No client `quic://` multi-host path for app/face/ctl.
