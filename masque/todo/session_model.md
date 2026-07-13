# Session Model — Surfaces, Auth, and Scaling

> Status: Phases 1 & 2 complete
> Date: 2026-07-14
> Enables: `browsing.md`, `threadsafe.md`

## The idea

Split session from surface. Session = authenticated app connection.
Surface = one window, one face, one tree. One session can have many
surfaces. They live and die independently.

This is the data model change that everything else depends on.

## The problem (solved)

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

## The split (implemented)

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

### Multi-window apps (implemented)

An app opens multiple windows, each with its own surface:

```
App → REGISTER("main")      → surface 1, veneer renders
App → REGISTER("info")      → surface 2, veneer renders
App → CLOSE_SURFACE(1)      → surface 1 dies
App → REGISTER("help")      → surface 2, veneer renders
```

Each surface can have a different facade. The app manages its own
window lifecycle.

**Test:** fonzie opens two windows (font selector + info panel).
Selecting a font sends info to the info window via `send_var_to`.

### Light services (one app, many users) (Phase 4)

One app process serves N users, each with their own surface:

```
App connection (one)
├── surface 1 → face A (user alice)
├── surface 2 → face B (user bob)
└── surface N → face N
```

The app tracks per-surface state. Protocol multiplexes via surface_id.

**Users can interact.** Signals carry surface_id. App knows who sent
what. Full bidirectional interaction — same as heavy mode, just scaled
to multiple users per app process.

### Per-window facades

Each surface can render on a different device:

```
Surface 1 (dashboard)  → rapture on laptop
Surface 2 (controls)   → veneer on phone
Surface 3 (monitor)    → waxeye on wall panel
```

Same app, same session, three screens.

## Data model (implemented)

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
    surface_state_t state;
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

## Protocol changes (implemented)

### Multiple REGISTER

App calls REGISTER multiple times, each creates a new surface:

```
App → REGISTER("main")       → OK_SURFACE(surface_id=1)
App → REGISTER("info")       → OK_SURFACE(surface_id=2)
```

### CLOSE_SURFACE (app → broker)

App can close a surface without killing the session:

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

## Broker routing (implemented)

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

## Bind library changes (implemented)

```c
/* Multi-surface tracking */
bind_surface_t surfaces[BIND_MAX_SURFACES];
int surface_count;
int active_surface_idx;

/* Send to specific surface */
masque_bind_send_var_to(b, surface_id, name, type, val);
masque_bind_send_signal_to(b, surface_id, name, type, val);

/* Enumerate surfaces */
uint32_t masque_bind_surface_count(b);
uint16_t masque_bind_surface_at(b, index);

/* Close one surface */
masque_bind_close_surface(b, surface_id);

/* Thread safety (from threadsafe.md) */
pthread_mutex_t send_lock;  /* protects all IPC send */
pthread_mutex_t recv_lock;  /* protects poll/dispatch/registration */
/* Lock order: recv_lock → send_lock (never reversed) */
/* Callbacks can safely call send (recv held → callback → send) */
```

## Phases

### Phase 1: Data model split ✅

Extract surface from session. No behavior change. One REGISTER still
creates one surface. All existing tests pass.

**Commits:** `2ed91ef`, `6a2a328`

### Phase 2: Multiple surfaces ✅

Allow multiple REGISTER calls. App can open/close surfaces. Route
by surface_id. Multi-window works.

**Commits:** `a0ecdf1`, `c12992c`

### Phase 3: Static mode — DROPPED

Broker serves blueprints directly. No app process.

**Reason:** Solves a problem that doesn't exist. A minimal data-fetcher
app is simpler than special-casing the broker. Read-only displays work
fine with a trivial app that sends vars.

### Phase 4: Light mode (next)

One app serves N surfaces. Surface assignment logic. Per-surface
var routing. App manages per-user state.

**What's done:**
- Thread safety in bind library ✅
- Multi-surface tracking ✅
- Per-surface var cache ✅
- surface_id in callbacks ✅
- `send_var_to(b, surface_id, ...)` ✅

**What's needed:**
1. Broker surface assignment — when new facade connects, find existing
   app session and add surface (instead of spawning new app)
2. App manages per-user state — track which surface belongs to which user
3. Multi-user awareness — app knows about all connected users

## What this doesn't change

- Wire protocol (surface_id already in every message)
- Widget tree format
- Facade API (libmasque-face)
- Hot reload (still swaps facades, now per-surface)
- Transport (see `proxy.md` for QUIC)
