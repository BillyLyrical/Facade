# Session Model — Surfaces, Auth, and Scaling

> Status: Proposal
> Date: 2026-07-13
> Enables: `browsing.md`, `threadsafe.md`

## The idea

Split session from surface. Session = authenticated app connection.
Surface = one window, one face, one tree. One session can have many
surfaces. They live and die independently.

This is the data model change that everything else depends on.

## The problem

Right now session = surface = face = everything. One blob:

```c
struct masque_session {
    int app_handle;          // app connection
    char *app_name;
    int face_handle;         // face connection
    char *face_type;
    uint16_t surface_id;     // surface
    char *bp_name;           // blueprint
    char *bp_text;
    session_state_t state;   // lifecycle
    char *switch_face_type;  // hot reload
};
```

One session, one surface, one window. App can't open a second window.
Can't serve multiple users from one app connection. Can't serve a
blueprint without spawning an app process.

## The split

```
Session (auth boundary)
├── App connection (one socket)
├── Identity (who, permissions)
│
├── Surface 1 (window)
│   ├── Face connection (one facade)
│   ├── Widget tree
│   ├── Blueprint
│   └── Lifecycle state
│
├── Surface 2 (window)
│   └── ...
│
└── Surface N
    └── ...
```

### Session owns

- App identity (from HELLO + SO_PEERCRED or QUIC auth)
- App socket (one connection)
- Surface array (children come and go)
- Admin flag

### Surface owns

- Face connection (one facade renders this surface)
- Surface ID (wire protocol multiplexing key)
- Face type, face URI, face handle
- Blueprint (name, text, path)
- Switch state (hot reload)
- Lifecycle state (WAITING_FACE → WAITING_READY → RUNNING → DEAD)

### Lifecycle independence

```
Session:  auth ─────────────────────────────────────── disconnect
               │           │            │           │
Surface 1:     ├─ open ─── close        │           │
Surface 2:     │       ├─ open ───────── close      │
Surface 3:     │       │            ├─ open ─────── close
```

Sessions live as long as the app is connected. Surfaces come and go.
App opens a window → surface created. User closes it → surface dies.
Session never breaks.

## What this enables

### Multi-window apps

An app opens multiple windows, each with its own surface:

```
App → REGISTER("main")      → surface 1, rapture renders
App → REGISTER("settings")  → surface 2, veneer renders
App → CLOSE_SURFACE(1)      → surface 1 dies
App → REGISTER("help")      → surface 3, veneer renders
```

Each surface can have a different facade. The app manages its own
window lifecycle.

### Static services

Broker serves the blueprint directly. No app process.

```
User connects → broker checks service mode
  mode = static → broker sends tree directly
  mode = light  → broker assigns surface to existing app
  mode = heavy  → broker spawns new app per user
```

Static scales to thousands. Read-only UI. The broker IS the app.

### Light services (one app, many users)

One app process serves N users, each with their own surface:

```
App connection (one)
├── surface 1 → face A (user alice)
├── surface 2 → face B (user bob)
└── surface N → face N
```

The app tracks per-surface state. Protocol multiplexes via surface_id.

### Per-window facades

Each surface can render on a different device:

```
Surface 1 (dashboard)  → rapture on laptop
Surface 2 (controls)   → veneer on phone
Surface 3 (monitor)    → waxeye on wall panel
```

Same app, same session, three screens.

## Data model

```c
struct masque_surface {
    uint32_t        id;
    uint16_t        surface_id;
    int             face_handle;
    char           *face_type;
    char           *face_uri;
    uint32_t        face_idx;
    char           *bp_name;
    char           *bp_text;
    char           *bp_path;
    char           *switch_face_type;
    session_state_t state;
};

struct masque_session {
    uint32_t        id;
    int             app_handle;
    char           *app_name;
    char           *app_identity;
    pid_t           app_pid;
    int             is_admin;

    masque_surface *surfaces;
    uint32_t        surface_count;
    uint32_t        surface_cap;
};
```

## Protocol changes

### Multiple REGISTER

Currently REGISTER returns one surface. Allow multiple:

```
App → REGISTER("main")       → OK_SURFACE(surface_id=1)
App → REGISTER("settings")   → OK_SURFACE(surface_id=2)
```

### CLOSE_SURFACE (app → broker)

Already exists (opcode 32). Allow app to send it:

```
App → CLOSE_SURFACE(surface_id=1)
Broker → CLOSE_SURFACE(surface_id=1) to face
Surface dies. Session continues.
```

### QUIT stays

QUIT kills the session and all surfaces.

### Surface-scoped messages

Already done. Every message has `[uint8 type][uint16 surface_id][payload]`.
No protocol change needed.

## Broker routing

```
Message from app:
  → find session by app_handle
  → read surface_id from header
  → find surface within session
  → route to surface's face_handle

Message from face:
  → find surface by face_handle
  → find parent session
  → route to session's app_handle
```

Needs a face_handle → surface lookup table.

## Service modes

```ini
[service:weather]
mode = static
blueprint = weather.masque

[service:dashboard]
mode = light
app = /usr/bin/dashboard

[service:editor]
mode = heavy
app = /usr/bin/editor
```

| Mode | App process | Surfaces | Scales to |
|------|------------|----------|-----------|
| static | None | Broker serves tree | Thousands |
| light | One | N per user | Hundreds |
| heavy | One per session | One | Current behavior |

## What changes in the code

| File | Change |
|------|--------|
| `masqued.h` | Extract `masque_surface_t` from `masque_session_t` |
| `session.c` | Surface operations go through `surface_find()` |
| `face_handlers.c` | Face lookup becomes surface lookup |
| `bind.h` | `masque_bind_register()` repeatable, callbacks get surface_id |
| `bind.c` | `send_var(b, surface_id, ...)`, `close_surface(b, surface_id)` |
| `admin_cmd.c` | `session_switch_facade()` operates on surfaces |

## Phases

### Phase 1: Data model split

Extract surface from session. No behavior change. One REGISTER still
creates one surface. All existing tests pass.

### Phase 2: Multiple surfaces

Allow multiple REGISTER calls. App can open/close surfaces. Route
by surface_id. Multi-window works.

### Phase 3: Static mode

Broker serves blueprints directly. No app process. Parser + tree
caching in broker.

### Phase 4: Light mode

One app serves N surfaces. Surface assignment logic. Per-surface
var routing. Requires `threadsafe.md` for the bind library.

## What this doesn't change

- Wire protocol (surface_id already in every message)
- Widget tree format
- Facade API (libmasque-face)
- Hot reload (still swaps facades, now per-surface)
- Transport (see `proxy.md` for QUIC)
