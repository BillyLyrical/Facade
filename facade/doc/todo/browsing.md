# Browsing — face:// Like http://

> Status: PARKED — Committee / remote-future. No named consumer today.
> Depends on: sasquatch (parked), QUIC peer path (shipped but minimal),
> expanded header decisions (CMD_EXPANDED, Committee-owned).
> Date: 2026-07-13 (trimmed 2026-12; local-truth sections marked)

## The idea

`face://user@host:port/service` is a URI. You use it like `http://`.
You don't own the remote server. You don't have shell. You show up
with a face, the server serves you a UI.

The user isn't a passive viewer (unlike a web browser): they cache
blueprints locally, override styles, control language, choose which
face renders. The remote server serves the service; the local user
controls the presentation.

## What's already true locally (not proposals)

These are descriptions of existing facade behavior, generalized here
for the remote context. They require no new work — they're why face://
is different from the web:

| Property | Local status | Remote implication |
|----------|-------------|-------------------|
| Tree is declarative structure | **True** — blueprints are data, not code | Server sends tree; face interprets. No JS equivalent. |
| i18n is local, user controls language | **True** — i18n module, @keys in tree | Server sends raw @keys + .i18n data; face translates locally |
| Styles are local preferences | **True** — style_prefs, dialect negotiation | Server sends tree; user applies own CSS/QSS/facade-kv |
| Validation is local | **True** — face knows widget types | Face rejects invalid input before signal travels |
| Accessibility is local | **True** — face adapts to toolkit/user needs | Same tree, different rendering per user |
| Device adaptation is local | **True** — face knows screen size/capabilities | Phone/desktop/TV render same tree differently |
| Recording/replay is local | **True** (journal design exists) | Face records var/signal stream; replay without server |

The principle: **the server is a data provider, the face is the presenter.**
The tree says what widgets exist and what data they bind to. Everything else
is interpretation, and interpretation is local. This is what makes face://
different from the web (which mixes data + presentation in HTML+CSS+JS).

## The novel parts (what would need building)

### 1. URI connect flow

```bash
flintlock --connect face://alice@server.example.com:54321/lights
```

Replaces "connect to local facaded, wait for spawn" with:

1. Parse URI → host, port, user, service
2. Open QUIC to `server:54321` (peer path exists in facaded)
3. Auth as `alice` (PSK / token / mTLS — server decides per service)
4. Request service `lights`
5. Receive widget tree (+ i18n data + stylesheet if provided)
6. Render

The face doesn't know it's remote. Same API, same callbacks.

**Needs:** URI parser (`com/uri.h`), `HELLO(flags=REMOTE)` wire path,
`--connect` flag on faces. Depends on QUIC peer path (shipped) and
sasquatch or equivalent server (parked).

### 2. Blueprint cache negotiation

```
Face → "I have blueprint lights=v3.2, checksum abc123"
Server → same? skip transfer : send new tree
```

Blueprints change rarely; vars change constantly. Cache the tree, stream
the vars. Pattern exists in `blueprint/cache.c` (checksum-keyed). Remote
version adds a wire negotiation step.

**Needs:** checksum field on FACE_HELLO or NEW_SURFACE ack. Small wire
extension. Depends on URI connect flow.

### 3. User overrides of remote blueprints

```ini
; ~/.facade/overrides/server.example.com/lights.ini
[blueprint]
override = Label[ text("My Custom Label") ]

[style]
dialect = CSS
file = ~/.facade/faces/<face>/styles/dark.css
```

Face applies overrides after receiving the remote tree. Server never knows.
Same principle as local style_prefs — user controls presentation.

**Needs:** override resolution path in face or facaded proxy. Medium effort.
Depends on URI connect flow.

### 4. Service modes (sasquatch territory)

| Mode | What happens | Use case |
|------|-------------|----------|
| static | Server serves blueprint directly, no app process | Weather, status boards |
| light | One app, many users, each gets a surface | Dashboards, shared tools |
| heavy | One app per user, full isolation | Personal editors, games |

User doesn't choose the mode. Service config does. User connects to a URI
and gets a UI. This is sasquatch's domain — see `sasquatch.md` (parked).

### 5. The URI is stateful identity

```
face://alice@server:54321/lights
  → connect, authenticate
  → service running? yes → replay state, show current UI
  → service running? no  → start service, show initial UI
  → alice disconnects, service keeps running
  → alice reconnects later, same state
```

Like a URL but stateful. Reconnect picks up where you left off. Depends on
sasquatch session management (parked).

### 6. URIs in blueprints (composition)

Services link to other services:

```
Link[ text("Open lights") target_url("face://alice@server:54321/lights") ]
```

Dashboards compose widgets from multiple remote services. Depends on URI
connect flow + SubSurface composition model (`subsurface.md`, parked).

## Auth (pointer)

Server decides per service. URI carries identity hints. Transport-level
auth is `../doc/network.md` territory:

| Scenario | Auth |
|----------|------|
| Public service | None |
| Home network | PSK in config |
| Shared service | Token |
| Production | mTLS cert |

Auth failure → server sends ERROR → face shows error screen. Same as any
other error; UI protocol doesn't change.

## Use cases (when built)

- **Home automation:** `flintlock face://user@hub.local:54321/lights` — one hub, many services
- **Remote build monitor:** close laptop, go home, reconnect — same state
- **Shared dashboard:** no auth, team sees same screen
- **Hardware as a service:** `face://synth.local:54321/panel` — the synth IS the server
- **Third-party services:** flight company runs sasquatch; users connect natively, no browser

## What needs to be built (summary)

| Piece | Effort | Depends on |
|-------|--------|-----------|
| URI parser (`com/uri.h`) | Small | — |
| `HELLO(flags=REMOTE)` wire path | Small | QUIC peer (shipped) |
| `--connect face://` on faces | Medium | URI parser + REMOTE flag |
| Blueprint cache negotiation | Medium | Cache infra (exists) + wire step |
| User blueprint overrides | Medium | URI connect flow |
| Service registry / modes | Large | Sasquatch (parked) |
| Access control per-service | Medium | Sasquatch (parked) |
| Direct handoff (app ↔ face after tree) | Large | network.md data-path gates |

## Why parked

- No named consumer has asked for remote face:// access today
- Depends on sasquatch (parked, Committee) for the server side
- QUIC peer path exists but is minimal (broker↔broker only, no service routing)
- The "already true locally" properties mean this doc's value is mostly in the
  *novel* parts — and those all chain behind sasquatch or Committee decisions
- When a consumer appears (home automation hub? music system remote panel?),
  the URI parser + REMOTE flag are small; the rest follows from there

The ace stays up the sleeve: facade's declarative tree + local presentation
model makes remote access *architecturally trivial* compared to the web.
That's the advantage — it just needs a reason to be exercised.