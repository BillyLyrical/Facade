# Next — Dev Plan

> Updated 2026-07-13
> Integrates: `session_model.md`, `../doc/network.md`, `browsing.md`, `threadsafe.md`

## What's done

- QUIC transport (picoquic, transport abstraction) — `../doc/network.md` (broker peers)
- PSK auth — `../doc/network.md` (peer scaffold)
- Hot reload (var cache, MSG_RECONNECT, face swap) — `session_model.md` per-surface
- Crash recovery (FACE_DISCONNECT → auto-restart) — `session_model.md` per-surface
- Groucho "Switch Face" button
- All pre-existing test failures fixed (parse, i18n, Makefiles)

## What's next

Build order respects dependencies. Each phase is self-contained.

---

### Phase 1: Session/surface data model split

**Goal:** Extract `facade_surface_t` from `facade_session_t`. No behavior
change. One REGISTER still creates one surface. All existing tests pass.

**Files:**

| File | Change |
|------|--------|
| `facaded.h` | New `facade_surface_t` struct. Session gets `surfaces[]` array. |
| `session.c` | Surface operations go through `surface_find(session, surface_id)`. |
| `face_handlers.c` | Face lookup becomes surface lookup. |
| `session.h` | `surface_find()` declaration. |

**Test:** All existing tests pass unchanged.

**Depends on:** Nothing.

---

### Phase 2: Multiple surfaces per session

**Goal:** Allow multiple REGISTER calls. App can open/close windows.
Route by surface_id. Multi-window works.

**Files:**

| File | Change |
|------|--------|
| `session.c` | REGISTER creates new surface in session's array. |
| `facaded.c` | Route messages by surface_id within session. |
| `bind.h` | `facade_bind_register()` repeatable, returns surface_id. |
| `bind.c` | Callbacks receive surface_id. `close_surface()`. |
| `bind_recv.c` | Surface-scoped dispatch. |
| `admin_cmd.c` | `session_switch_face()` operates on surfaces. |

**Test:** New test: app opens two surfaces, sends vars to each, closes one.

**Depends on:** Phase 1.

---

### Phase 3: Static services

**Goal:** Broker serves blueprints directly. No app process. Scales to
thousands.

**Files:**

| File | Change |
|------|--------|
| `config.c` | `[service:xxx]` section parsing. `mode = static`. |
| `session.c` | Static mode: skip app spawn, parse blueprint, send tree. |
| `facaded.c` | Service registry lookup on CONNECT. |
| `store/` | New table: `services(name, mode, blueprint, app, auth)`. |

**Test:** Connect to static service, receive tree, render. No app process.

**Depends on:** Phase 1.

---

### Phase 4: Light services (one app, many users)

**Goal:** One app process serves N users, each with their own surface.
Requires thread-safe bind library.

**Files:**

| File | Change |
|------|--------|
| `bind_internal.h` | Add `send_lock`, `recv_lock` (pthread_mutex). |
| `bind.c` | Lock/unlock around sends, receives, lifecycle. |
| `bind_recv.c` | Dispatch under recv_lock. Callbacks acquire send_lock. |
| `bind_admin.c` | Admin commands under send_lock. |
| `config.c` | `mode = light` for services. |
| `session.c` | Light mode: assign surface to existing app session. |

**Test:**
- Thread stress test (4 threads × 10000 sends, Helgrind clean).
- Light mode: one app, 3 users, each gets own surface.

**Depends on:** Phase 1, Phase 2. Thread safety (`threadsafe.md`) is
implemented as part of this phase.

---

### Phase 5: URI parser + service registry

**Goal:** `face://user@host:port/service` works. Face connects to
remote broker via URI.

**Files:**

| File | Change |
|------|--------|
| `com/uri.h` | `facade_uri_parse()` — new file. |
| `config.c` | `[service:xxx]` full config (mode, app, blueprint, auth). |
| `store/` | Service CRUD (add, remove, list, get). |
| `session.c` | `HELLO(flags=REMOTE)` path — external face, don't spawn. |
| `com/wire.h` | `HELLO_FLAG_REMOTE` constant. |
| Face `main.c` | `--connect face://` flag on veneer/rapture/waxeye. |

**Test:** Local test — face connects to local facaded via QUIC URI.

**Depends on:** Phase 1, Phase 3.

---

### Phase 6: Cached blueprints + user overrides

**Goal:** Face caches blueprints locally. User can override remote
styles and blueprints.

**Files:**

| File | Change |
|------|--------|
| `face/face.c` | Cache received trees by checksum. Send checksum on reconnect. |
| `session.c` | Compare checksums, skip tree transfer if unchanged. |
| Face config | `~/.facade/overrides/` for per-service overrides. |
| `com/wire.h` | `MSG_TREE_CHECKSUM` or extend FACE_HELLO. |

**Test:** Connect twice, second connect skips tree transfer.

**Depends on:** Phase 5.

---

### Phase 7: Access control

**Goal:** Per-service allow/deny rules. Groucho panel for managing
remote access.

**Files:**

| File | Change |
|------|--------|
| `config.c` | `[remote]` section: `allow = quic://alice@phone:*`. |
| `session.c` | Check allow/deny on HELLO with REMOTE flag. |
| `store/` | Access control table. |
| Groucho blueprint | New tab: Remote access management. |
| `admin_cmd.c` | `CMD_ADD_REMOTE_USER`, `CMD_REMOVE_REMOTE_USER`. |

**Test:** Allowed user connects. Denied user gets ERROR.

**Depends on:** Phase 5.

---

### Phase 8: Connection migration

**Goal:** QUIC connections survive network changes (WiFi → 4G, roaming).
Face or app reconnects transparently — no MSG_RECONNECT needed, no
var cache replay, the QUIC session itself survives.

QUIC connection ID is independent of IP address. picoquic handles the
protocol-level migration. The work is making sure our transport layer
doesn't interfere, and testing real network transitions.

**Files:**

| File | Change |
|------|--------|
| `com/quic_transport.c` | Verify picoquic migration callbacks work. Ensure self-pipe event dispatch survives migration. |
| `com/transport.h` | Migration event callback (optional — for UI feedback). |

**Test:** Two network interfaces (WiFi + wired). Drop WiFi, verify
connection continues over wired. Same for WiFi → mobile hotspot.

**Depends on:** Phase 5 (QUIC connections exist to migrate).

---

### Phase 9: SSH transport

**Goal:** `ssh://user@host:port/service` works. Faces tunnel through
SSH to reach remote facaded instances. No QUIC needed — SSH handles
encryption, auth, and firewall traversal. Works through corporate
firewalls, bastion hosts, containers. See `../doc/network.md` (SSH).

**Files:**

| File | Change |
|------|--------|
| `com/ssh_transport.h` | SSH client ops declaration. |
| `com/ssh_transport.c` | New file. Spawn `ssh -L` subprocess, connect to forwarded port. Client-only — no SSH server in facaded. |
| `com/transport.c` | Add `ssh_client_ops` to dispatch table. `ssh://` scheme. |
| `com/Makefile` | Conditional: `HAVE_SSH` if `ssh` binary exists. |

**Test:** Local test — face connects to local facaded via SSH tunnel.
Remote test — face connects through bastion host via ProxyJump.

**Depends on:** Phase 5.

---

### Phase 10: Relay and fallbacks

**Goal:** Relay mode for firewalls. WebSocket fallback for
UDP-blocking networks.

**Files:**

| File | Change |
|------|--------|
| `com/relay.c` | New file. Relay mode: forward encrypted QUIC packets. |
| `config.c` | `[relay]` section. |
| `com/transport.h` | WebSocket transport adapter. |

**Test:** Relay test — client → relay → server, no direct path.

**Depends on:** Phase 5.

---

### Phase 10: Production security

**Goal:** mTLS, cert management, key rotation, audit logging.

**Files:**

| File | Change |
|------|--------|
| `com/quic_transport.c` | mTLS handshake (picoquic supports it). |
| `config.c` | `[cert]` section: cert path, key path, CA path. |
| `store/` | Certificate table. |
| `session.c` | Cert-based identity extraction. |
| `facaded.c` | Audit log (connect, disconnect, auth failure). |

**Test:** mTLS handshake. Cert revocation. Audit log entries.

**Depends on:** Phase 7.

---

## Existing items (not blocked by above)

These can be done any time:

- [ ] Stylesheet hot reload: read on change, send MSG_CONFIG to face
- [ ] Groucho App Config tab: per-app font/language/fallback
- [ ] Groucho cleanup: uninstall button, orphan detection
- [ ] Multi-client test (two apps sharing one FACE)
- [ ] Disconnect/cleanup tests
- [ ] i18n/Translate design — resolve open questions:
  - **Inline vs DB priority:** Blueprint `Translate[@key("value")]` defines local strings. DB `i18n` table holds cross-language translations. Current fix: TransMap first, DB fallback. Is this right? What if a DB entry shadows a blueprint @key?
  - **Should Translate blocks exist?** They're really "inline string constants" — not translation in the i18n sense. A `[strings]` section or `define(@name, "value")` might be clearer. Translate implies i18n but these are author-intent.
  - **When does the translate pass run?** Currently between validate and emit. Should it run before validate (so @key refs don't fail validation)? Or after emit (translate the wire)?
  - **App-scoped vs global:** DB translations are scoped by app identity. Blueprint translations are inherently local. Should `i18n_lookup()` ever consult blueprint TransMaps across apps?
  - **Local .i18n files:** Apps ship `en.i18n` files. These are imported to DB via `i18n.sh`. But fonzie's `en.i18n` keys match its `Translate` block keys. Duplication? Should apps read `.i18n` files directly instead of requiring DB import?
  - **Cleanup:** After Translate block is resolved, the `WIDGET_TRANSLATE` nodes should be stripped from the tree before emit. Currently the emitter skips them (opcode < 0), but they're still in the props array taking memory.

## Future transport candidates

See `../doc/network.md` for the full decision framework.

- [ ] WebSocket (`ws://`, `wss://`) — NNG has it, works through HTTP proxies, browser faces
- [ ] VSOCK (`vsock://`) — VM ↔ host, standard socket API, no network stack

## Phase summary

```
Phase 1:  Session/surface split          ← foundation, no behavior change
Phase 2:  Multiple surfaces              ← multi-window
Phase 3:  Static services                ← broker serves blueprints
Phase 4:  Light services + thread safety ← one app, many users
Phase 5:  URI parser + service registry  ← face:// works
Phase 6:  Cached blueprints + overrides  ← fast reconnects, user control
Phase 7:  Access control                 ← per-service auth rules
Phase 8:  Connection migration           ← WiFi → 4G, transparent
Phase 9:  SSH transport                  ← ssh:// tunnels, auth, remote mgmt
Phase 10: Relay + fallbacks              ← firewall traversal
Phase 11: Production security            ← mTLS, audit logging
```

Phases 1–4 are the internal architecture (session_model.md).
Phase 5–7 are the user-facing layer (browsing.md).
Phase 8 is QUIC-native (`../doc/network.md`, no application-level changes).
Phase 9 is SSH (`../doc/network.md`).
Phase 10–11 are transport hardening (`../doc/network.md`).
Thread safety is part of Phase 4 (threadsafe.md).
