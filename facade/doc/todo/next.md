# Next — Dev Plan

> Updated 2026-12 (post wire-rethink, post demo)
> Previous phases 1–4 (session/surface split, multi-surface, thread safety)
> are shipped. Remote/scaling phases removed to parked-future section below.

## Shipped (do not re-plan)

- Session/surface data model split (`facade_surface_t`, `surfaces[]`, `surface_find`)
- Multiple surfaces per session (multi-window, REGISTER repeatable)
- Thread-safe bind library (send_lock / recv_lock, concurrency.md contracts)
- QUIC transport + PSK auth (broker peers, deny-by-default)
- Hot reload (var cache, face swap, MSG_RECONNECT path)
- Crash recovery (FACE_DISCONNECT → auto-restart, kill_deadline)
- Surface lifecycle SM (`lifecycle/surface_sm.c`, three-body close protocol)
- Stylesheet hot reload (mtime watch → CMD_CONFIG push)
- Switch Face (CMD_SWITCH_FACE, per-surface face_swap)
- Groucho "Switch Face" button
- Golden wire-trace test (Stage 5 of wire rethink)
- All 13 test suites green

## What's next — local work, post-demo

These are things a named consumer needs or obvious gaps that block daily use.
No remote/scaling work here — that's parked-future below.

### i18n / Translate design (open questions)

Still unresolved from the original plan:

- **Inline vs DB priority:** Blueprint `Translate[@key("value")]` defines local
  strings. DB `i18n` table holds cross-language translations. Current fix:
  TransMap first, DB fallback. Is this right? What if a DB entry shadows a
  blueprint @key?
- **Should Translate blocks exist?** They're really "inline string constants" —
  not translation in the i18n sense. A `[strings]` section or
  `define(@name, "value")` might be clearer.
- **When does the translate pass run?** Currently between validate and emit.
  Should it run before validate (so @key refs don't fail validation)? Or after
  emit (translate the wire)?
- **App-scoped vs global:** DB translations are scoped by app identity.
  Blueprint translations are inherently local. Should `i18n_lookup()` ever
  consult blueprint TransMaps across apps?
- **Local .i18n files:** Apps ship `en.i18n` files imported to DB via
  `i18n.sh`. Fonzie's keys match its Translate block keys — duplication?
  Should apps read `.i18n` files directly instead of requiring DB import?
- **Cleanup:** After Translate block is resolved, WIDGET_TRANSLATE nodes should
  be stripped from the tree before emit. Currently the emitter skips them but
  they still occupy memory in the props array.

## Traffic throttle policy (groucho-configurable)

facaded should rate-limit var updates and message sizes per-app.
Policy table in DB: max_var_updates/sec, max_payload_bytes, burst_limit.
Groucho admin UI to configure per-app. Prevents any single app from
flooding the IPC pipe (especially over ssh -X where X11 compounds it).
Fonzie's 128/type cap is the first instance of this pattern.


### Groucho / admin gaps

- [ ] Groucho App Config tab: per-app font/language/fallback face
- [ ] Groucho cleanup: uninstall button, orphan detection
- [ ] Multi-client test (two apps sharing one FACE)
- [ ] Disconnect/cleanup tests

### Font assignment (see `fonts.md`)

- [ ] NULL-PK normalization in `store_font_set`
- [ ] CMD_SET_FONT scope fields (face/theme/app in wire payload)
- [ ] Wire `store_font_get` into stylesheet build (resolution read path)
- [ ] libfacade_font: scan, fallback, load/cache, preview
- [ ] fonzie Fonts tab

### Capabilities registration (see `capabilities.md`)

- [ ] Wire format for year + bitmap at face registration time
- [ ] Broker stores to existing DB BLOB columns
- [ ] Spec pipeline: propagate "introduced in" year to widget/prop metadata

## Parked future — remote / scaling / Committee

These phases from the original plan have no named consumer today. They are
remote-multi-machine work that waits for a real deployment need or Committee
decision. Listed here so the ideas aren't lost, not as a build order.

| Phase | Goal | Blocked by |
|-------|------|-----------|
| Static services | Broker serves blueprints directly, no app process | Named consumer |
| Light services | One app process, many users/surfaces | Thread safety (done) + named consumer |
| URI parser + service registry | `face://user@host:port/service` works | Named consumer |
| Cached blueprints + overrides | Fast reconnects, user style control | URI parser |
| Access control | Per-service allow/deny, groucho panel | URI parser |
| Connection migration | QUIC survives WiFi→4G (picoquic handles it) | Testing infrastructure |
| SSH transport | `ssh://` tunnels through firewalls/bastions | Named consumer |
| Relay + fallbacks | Firewall traversal, WebSocket for UDP-blocked | Dexterity (parked) |
| Production security | mTLS, cert management, audit logging | Named consumer |

### Future transport candidates

- [ ] WebSocket (`ws://`, `wss://`) — NNG has it, browser faces
- [ ] VSOCK (`vsock://`) — VM ↔ host, no network stack

See `../doc/network.md` for the full decision framework.
