# masqued Implementation Plan

## Overview

masqued is the reference broker daemon. It has 2 UDS sockets (BIND + FACE),
manages sessions, spawns FACE processes, parses blueprints, and routes messages.
Admin logics (Chieftan/Groucho) connect via BIND to manage the DB.

## Architecture

```
                        ┌──────────────────────────────┐
                        │         masqued               │
                        │                               │
  App A ──BIND────────▶│  Session Manager              │
  App B ──BIND────────▶│  Blueprint Parser (store+parse)│
  Admin ──BIND────────▶│  FACE Spawner                 │
                        │  DB/Config Owner (sole owner) │
                        │                               │
                        └──────────┬───────────────────┘
                                   │
                    ┌──────────────┼──────────────┐
                    ▼              ▼              ▼
              ┌─────────┐   ┌─────────┐   ┌─────────┐
              │ FACE 1  │   │ FACE 2  │   │ FACE 3  │
              │ (veneer)│   │(kaleido)│   │(veneer) │
              │ :12345  │   │ :12346  │   │ :12347  │
              └────┬────┘   └────┬────┘   └────┬─────┘
                   │             │             │
              App A connects  App B connects  App C connects
              directly to     directly to     directly to
              FACE 1          FACE 2          FACE 3

  NOTE: One FACE can serve multiple apps (multiple surfaces).
  e.g. FACE 1 (veneer) could serve both App A and App C.

  Admin connects via BIND like any app. The only difference is masqued
  recognizes it as admin (via config whitelist). This grants permission
  to send CMD_* messages that modify DB state. Regular apps cannot send
  CMD_* — masqued rejects them.
```

## IPC Flow (from doc/ipc_flow.md)

```
1. masqued starts
   MASQUED bind(~/.masque/sock/masqued.sock)  [BIND socket]

2. App starts
   App → MASQUED : HELLO(App name, flags)
   App → MASQUED : REGISTER(Blueprint name/text)
   MASQUED → App : OK_GET_READY(Session id)

3. FACE not spawned yet for this face type
   MASQUED spawns FACE : INIT(Session id, MASQUED Socket)
   FACE → MASQUED : FACE_HELLO(Session id, FACE Socket URI)

4. New surface
   MASQUED → FACE : NEW_SURFACE(Surface_id, Widget tree)
   FACE → MASQUED : FACE_READY(Surface_id)

5. Handoff
   MASQUED → App : OK_SURFACE(Surface id, FACE Socket URI)
   App → FACE : (Surface id, vars etc) — direct connection
   App ↔ FACE communicate directly (masqued steps aside)
```

## Files

```
src/masqued/
├── masqued.h          # Public types and API
├── masqued.c          # Main daemon: listen, BIND/FACE sockets, event dispatch
├── main.c             # Entry point: config, log file, signal handling, event loop
├── internal.h         # Shared utilities: pack/unpack, msg builder, session/face mgmt
├── session.c          # Session lifecycle, FACE management, calls into blueprint module
├── admin.c            # CMD_* handlers (admin-only)
├── spawn.h            # FACE spawning API
├── spawn.c            # posix_spawn FACE process, resolve binary path per session
├── blueprint/
│   ├── blueprint.h    # Blueprint resolution API (bp_resolve, bp_compute_identity)
│   ├── blueprint.c    # Identity computation, DB/filesystem pipeline, file I/O
│   ├── Makefile
│   └── plan.md
├── i18n/
│   ├── i18n.h         # i18n module API
│   ├── i18n.c         # Store-backed translation lookup
│   └── Makefile
├── parse/             # (already built) Blueprint parser + macro expansion
│   ├── parser.h       # Types: MasqueTree, MacroDef, MacroRegistry
│   ├── parser.c       # Recursive descent parser
│   ├── validate.c     # Schema validation
│   ├── emitter.c      # Binary wire format emission
│   ├── translate.c    # i18n translation pass
│   ├── macro_serialize.c  # AST fragment serialization for DB
│   ├── macro_registry.c   # Macro definition lookup
│   ├── macro_expand.c     # Clone + substitute + splice
│   └── Makefile
├── store/             # (already built) SQLite store
├── Makefile
└── plan.md

src/bind/
├── bind.h             # Public API for apps (callbacks, drain)
├── bind.c             # MASQUED/FACE communication (BIND socket)
├── bind_internal.h    # Struct internals
├── Makefile

src/face/
├── face.h             # Public API for facades (callbacks, drain)
├── face.c             # MASQUED/BIND communication (FACE socket)
├── face_cmd.c         # MASQUED channel: dispatch, drain_cmd
├── face_data.c        # App channel: accept, dispatch, drain_data
├── face_tree.c        # Widget tree parser (binary → staged callbacks)
├── face_internal.h    # Struct internals, surface hash, binding table
├── Makefile

src/com/              # (already built) IPC library — libipc.a
src/config/           # (already built) INI config parser

tests/facebind/       # Integration test
├── test_bind_face.c  # Driver: starts masqued, trades traffic
├── mock_face.c       # Minimal face process (spawned by masqued)
└── Makefile
```

## Shared Libraries

### libmasque-bind.so (app-facing)

App links against this. Handles all MASQUED/FACE communication.
Links against libipc.a (src/com/).

**C API:**
```c
/* Connection */
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);

/* Session setup */
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text);

/* After handoff — direct to FACE */
int masque_bind_send_signal(masque_bind_t *b, const char *name,
                             uint8_t val_type, const void *val);
int masque_bind_send_var(masque_bind_t *b, const char *name,
                          uint8_t val_type, const void *val);

/* Receive from FACE */
int masque_bind_recv(masque_bind_t *b, uint8_t *out_type,
                      uint16_t *out_surface_id,
                      uint8_t **out_payload, uint16_t *out_payload_len);

/* Event loop */
int masque_bind_fd(const masque_bind_t *b);
int masque_bind_poll(masque_bind_t *b, int timeout_ms);
```

**Perl bindings:**
```perl
my $bind = Masque::Bind->connect($uri);
$bind->hello("myapp", 0);
$bind->register("main.masque");
$bind->send_signal("clicked", "string", "ok");
my ($type, $surface, $payload) = $bind->recv();
```

### libmasque-face.so (facade-facing)

Facade links against this. Handles MASQUED/BIND communication.
Links against libipc.a (src/com/).

**C API:**
```c
/* Connection */
masque_face_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
void           masque_face_disconnect(masque_face_t *f);

/* Lifecycle */
int masque_face_hello(masque_face_t *f, const char *listen_uri);
int masque_face_ready(masque_face_t *f, uint16_t surface_id);
int masque_face_close(masque_face_t *f, uint16_t surface_id);

/* Send to app */
int masque_face_send_signal(masque_face_t *f, uint16_t surface_id,
                             const char *name, uint8_t val_type, const void *val);
int masque_face_send_var(masque_face_t *f, uint16_t surface_id,
                          const char *name, uint8_t val_type, const void *val);
int masque_face_send_log(masque_face_t *f, int level, const char *msg);

/* Receive from MASQUED */
int masque_face_recv(masque_face_t *f, uint8_t *out_type,
                      uint16_t *out_surface_id,
                      uint8_t **out_payload, uint16_t *out_payload_len);

/* App connections (after handoff) */
int masque_face_accept_app(masque_face_t *f);
int masque_face_app_fd(masque_face_t *f, int idx);

/* Event loop */
int masque_face_fd(const masque_face_t *f);
int masque_face_poll(masque_face_t *f, int timeout_ms);
```

**Perl bindings:**
```perl
my $face = Masque::Face->connect($masqued_uri, $session_id);
$face->hello($listen_uri);
$face->ready($surface_id);
my ($type, $surface, $payload) = $face->recv();
```

## Data Structures

### Session

```c
typedef struct masque_session masque_session_t;
struct masque_session {
    uint32_t        id;            // unique session ID
    int             app_fd;        // connected app socket fd
    char           *app_name;      // from SO_PEERCRED /proc/pid/exe
    pid_t           app_pid;       // from SO_PEERCRED

    // FACE info (populated after face spawns)
    pid_t           face_pid;
    int             face_fd;       // connection to FACE's listener
    char           *face_uri;      // FACE's UDS path (e.g. /tmp/masque-face-XXXXX)

    // Blueprint
    char           *bp_name;
    char           *bp_text;       // raw .masque text (if app sent it)
    char           *bp_path;       // resolved file path (if in DB)

    // Surface (1 session = 1 surface)
    uint16_t        surface_id;

    // State
    enum { SESSION_INIT, SESSION_READY, SESSION_RUNNING, SESSION_DEAD } state;
};
```

### Masqued (daemon state)

```c
typedef struct masque_face masque_face_t;
struct masque_face {
    char           *face_type;     // e.g. "veneer", "kaleidoscope"
    pid_t           face_pid;
    int             face_fd;       // connection to this FACE
    char           *face_uri;      // FACE's UDS path
    uint32_t        ref_count;     // number of sessions using this FACE
};

struct masqued {
    ipc_server_t   *bind_srv;       // BIND socket server
    ipc_server_t   *face_srv;       // FACE socket server
    char           *face_uri;       // FACE socket URI for spawn
    char           *default_facade; // resolved facade path for all sessions

    masque_store_t *store;          // SQLite store
    masque_config_t *config;        // from ~/.masque/config

    masque_session_t *sessions;
    uint32_t        session_count;
    uint32_t        session_cap;

    masque_face_t  *faces;          // running FACE processes
    uint32_t        face_count;
    uint32_t        face_cap;

    uint32_t        next_session_id;
    uint16_t        next_surface_id;
};
```

## Message Protocol (BIND socket)

All messages use a simple TLV format:
```
[uint16 msg_len] [uint8 msg_type] [uint16 surface_id] [payload...]
```

### App → masqued (BIND)

| Type | Name | Payload | Notes |
|------|------|---------|-------|
| 1 | HELLO | `uint16 name_len, char[] name, uint8 flags` | App identifies itself. Flags: bit0 = admin |
| 2 | REGISTER | `uint16 bp_len, char[] bp` | App registers blueprint (facade chosen by masqued) |
| 3 | BLUEPRINT_TEXT | `uint16 bp_name_len, char[] bp_name, uint16 bp_text_len, char[] bp_text` | App sends full blueprint text (alternative to name lookup) |
| 4 | QUIT | (none) | App disconnecting |

### Admin commands (CMD_* — same BIND connection, admin-only)

Admin sessions (identified by config whitelist) may send these additional message types.
Regular apps attempting CMD_* get rejected by masqued.

| Type | Name | Payload | Notes |
|------|------|---------|-------|
| 50 | CMD_ADD_BLUEPRINT | `uint16 logic_len, char[] logic, uint16 name_len, char[] name, uint16 path_len, char[] path` | Register blueprint |
| 51 | CMD_REMOVE_BLUEPRINT | `uint16 logic_len, char[] logic, uint16 name_len, char[] name` | Remove blueprint |
| 52 | CMD_SAVE_BLUEPRINT | `uint16 logic_len, char[] logic, uint16 name_len, char[] name, uint16 text_len, char[] text` | Save blueprint text to disk + DB |
| 53 | CMD_ADD_FACADE | `uint16 id_len, char[] id, uint16 path_len, char[] path, uint16 name_len, char[] name` | Register facade |
| 54 | CMD_REMOVE_FACADE | `uint16 id_len, char[] id` | Remove facade |
| 55 | CMD_SET_DEFAULT_FACADE | `uint16 id_len, char[] id` | Set default facade |
| 56 | CMD_SET_PREF | `uint16 facade_len, char[] facade, uint16 key_len, char[] key, uint16 val_len, char[] val` | Set user preference |
| 57 | CMD_REGISTER_LOGIC | `uint16 logic_len, char[] logic, uint16 bp_len, char[] bp, uint16 facade_len, char[] facade, uint8 auto_launch` | Register logic→blueprint→facade mapping |
| 58 | CMD_REMOVE_LOGIC | `uint16 logic_len, char[] logic` | Remove logic registration |
| 59 | CMD_ADD_TRANSLATION | `uint16 src_lang_len, char[] src_lang, uint16 dst_lang_len, char[] dst_lang, uint16 src_len, char[] src, uint16 dst_len, char[] dst` | Add translation |
| 60 | CMD_SET_LANGUAGE | `uint16 facade_len, char[] facade, uint16 lang_len, char[] lang` | Set facade language |

### masqued → Admin responses (STATE_* — same BIND connection)

Responses to CMD_* commands. Only sent to admin sessions.

| Type | Name | Payload | Notes |
|------|------|---------|-------|
| 70 | STATE_BLUEPRINTS | `uint16 count, [uint16 logic_len, char[] logic, uint16 name_len, char[] name, uint16 path_len, char[] path]...` | Current blueprint list |
| 71 | STATE_FACADES | `uint16 count, [uint16 id_len, char[] id, uint16 path_len, char[] path, uint16 name_len, char[] name, uint8 is_default]...` | Current facade list |
| 72 | STATE_LOGICS | `uint16 count, [uint16 logic_len, char[] logic, uint16 bp_len, char[] bp, uint16 facade_len, char[] facade, uint8 auto_launch]...` | Current logic registrations |
| 73 | STATE_PREFS | `uint16 count, [uint16 facade_len, char[] facade, uint16 key_len, char[] key, uint16 val_len, char[] val]...` | Current preferences |
| 74 | CMD_ACK | `uint8 ok, uint16 msg_len, char[] msg` | Command result (ok/error) |
| 75 | STATE_REFRESH | (none) | Trigger admin to re-request state |

### masqued → App (BIND)

| Type | Name | Payload | Notes |
|------|------|---------|-------|
| 10 | OK_GET_READY | `uint32 session_id` | Ack, waiting for face |
| 11 | OK_SURFACE | `uint16 surface_id, uint16 uri_len, char[] face_uri` | Face ready, connect here |
| 12 | ERROR | `uint16 msg_len, char[] msg` | Error message |
| 13 | FACE_CRASHED | `uint16 surface_id` | FACE process died, session over |

### FACE → masqued (FACE socket)

| Type | Name | Payload | Notes |
|------|------|---------|-------|
| 20 | FACE_HELLO | `uint32 session_id, uint16 uri_len, char[] uri` | Face reports ready + its URI |
| 21 | FACE_READY | `uint16 surface_id` | Surface built, ready for app |
| 22 | FACE_SIGNAL | `uint16 surface_id, uint16 name_len, char[] name, uint8 val_type, ...` | Signal from face → forward to app |
| 23 | FACE_VAR | `uint16 surface_id, uint16 name_len, char[] name, uint8 val_type, ...` | Variable update from face → forward to app |
| 24 | FACE_LOG | `uint8 level, uint16 msg_len, char[] msg` | Diagnostic log from face |
| 25 | FACE_DIED | (none) | Face process exited |

### masqued → FACE (FACE socket)

| Type | Name | Payload | Notes |
|------|------|---------|-------|
| 30 | INIT | `uint32 session_id, uint16 masqued_uri_len, char[] masqued_uri` | Start up, here's masqued's URI |
| 31 | NEW_SURFACE | `uint16 surface_id, uint32 tree_len, uint8[] widget_tree` | Create surface with widget tree |
| 32 | CLOSE_SURFACE | `uint16 surface_id` | Tear down surface |
| 33 | VAR_SET | `uint16 surface_id, uint16 name_len, char[] name, uint8 val_type, ...` | Variable update from app |
| 34 | SIGNAL | `uint16 surface_id, uint16 name_len, char[] name, uint8 val_type, ...` | Signal from app |

## FACE Spawning

```c
// spawn.c

// FACE listens on its own UDS. Masqued spawns it, waits for FACE_HELLO.
int masque_spawn_face(masqued_t *m, masque_session_t *session);

// Uses m->default_facade (resolved from --facade CLI or [facade] config).
// Validates the path exists before spawning (security: no arbitrary exec).

// FACE binary receives:
//   --masqued-socket <uri>   (masqued's FACE socket URI)
//   --session-id <id>        (session ID)
//
// FACE process:
//   1. Connect to masqued's FACE socket
//   2. Send FACE_HELLO(session_id, my_listen_uri)
//   3. Wait for NEW_SURFACE messages
//   4. Listen on own URI for app connections
```

## Session Lifecycle

```
State machine per session (non-blocking, driven by IPC events):

1. App connects to BIND socket
   → IPC_EVENT_CONNECT on bind_fd
   → Create session, state = INIT

2. App sends HELLO + REGISTER
   → IPC_EVENT_MSG on bind_fd
   → session->state = WAITING_FACE

3. Spawn FACE (if not already running for this face type)
   → posix_spawn FACE process
   → Start timeout timer for FACE_HELLO

4. FACE connects to FACE socket, sends FACE_HELLO
   → IPC_EVENT_CONNECT + IPC_EVENT_MSG on face_fd
   → Store face_uri, face_pid
   → session->state = WAITING_READY
   → Cancel FACE_HELLO timeout

5. Parse blueprint (from text or DB path)
   → Validate, emit widget tree

6. Send NEW_SURFACE(surface_id, widget_tree) to FACE
   → Start timeout timer for FACE_READY

7. FACE builds surface, sends FACE_READY
   → IPC_EVENT_MSG on face_fd
   → Send OK_SURFACE(surface_id, face_uri) to app
   → session->state = RUNNING
   → Cancel FACE_READY timeout

8. App connects directly to FACE's URI
   → App ↔ FACE communicate directly (masqued steps aside)

9. On FACE crash:
   → IPC_EVENT_DISCONNECT on face_fd
   → For all sessions using this FACE: send FACE_CRASHED, state = DEAD
   → Clean up FACE process

10. On app disconnect:
    → IPC_EVENT_DISCONNECT on bind_fd
    → session->state = DEAD
    → If last app using this FACE: kill FACE process
    → If other apps still using FACE: leave it running

Timeouts:
- FACE_HELLO timeout: 5s (configurable). On timeout: send ERROR to app, kill FACE, state = DEAD
- FACE_READY timeout: 5s (configurable). On timeout: send ERROR to app, close FACE, state = DEAD
```

## Shutdown Sequence

Complete sequence for app disconnect and FACE lifecycle management.

### App Disconnect (Graceful)

```
1. App sends QUIT message to masqued (or closes BIND connection cleanly)
   → IPC_EVENT_DISCONNECT on bind_fd

2. Masqued updates session records:
   → session->state = DEAD
   → Remove session from sessions array
   → Decrement face->ref_count for this FACE

3. Masqued checks FACE client count:
   → If face->ref_count > 0: leave FACE running (other apps still connected)
   → If face->ref_count == 0: initiate FACE shutdown (see below)

4. Masqued sends CLOSE_SURFACE to FACE (if face still running):
   → FACE destroys surface, releases resources
   → FACE acknowledges or simply closes app connections
```

### App Crash (Ungraceful)

```
1. Masqued detects broken connection on bind_fd:
   → IPC_EVENT_DISCONNECT or failed write/read
   → No QUIT message received

2. Masqued updates session records (same as graceful):
   → session->state = DEAD
   → Remove session from sessions array
   → Decrement face->ref_count

3. Masqued cleans up orphaned app state:
   → Close any pending timeouts for this session
   → Release session resources (bp_text, bp_path, etc.)

4. Masqued checks FACE client count (same as graceful):
   → If face->ref_count > 0: leave FACE running
   → If face->ref_count == 0: initiate FACE shutdown
```

### FACE Shutdown (Last Client Disconnected)

```
1. Masqued sends CLOSE_SURFACE to FACE:
   → FACE receives CLOSE_SURFACE(surface_id)
   → FACE destroys surface, releases widget tree
   → FACE closes app connection for this surface

2. Masqued waits briefly for FACE acknowledgment:
   → Timeout: 2 seconds (configurable)
   → If FACE acknowledges: proceed to cleanup
   → If timeout: assume FACE is hung, proceed to forced cleanup

3. Masqued updates FACE records:
   → Remove face from faces array
   → Close face->face_fd (connection to FACE)
   → Free face_uri

4. Masqued sends SIGTERM to FACE process:
   → FACE receives signal, begins graceful shutdown
   → FACE closes its IPC server, releases all resources
   → FACE exits

5. Masqued reaps FACE process:
   → waitpid(face_pid, &status, WNOHANG) in event loop
   → If not reaped within 5 seconds: send SIGKILL
   → Clean up zombie process

6. Masqued removes FACE socket file:
   → unlink(face_uri) to clean up UDS file
```

### FACE Crash Detection

```
1. Masqued detects broken connection on face_fd:
   → IPC_EVENT_DISCONNECT or failed write/read

2. Masqued updates all sessions using this FACE:
   → For each session where session->face_pid == face_pid:
     - Send FACE_CRASHED(13) to app (if app still connected)
     - session->state = DEAD
     - Remove session from sessions array

3. Masqued cleans up FACE records (same as shutdown steps 3-6):
   → Remove face from faces array
   → Close face_fd, free face_uri
   → Wait for FACE process (SIGTERM → SIGKILL)
   → Remove FACE socket file

4. Masqued logs FACE crash:
   → Log face_pid, face_type, reason for debugging
```

### Daemon Shutdown (SIGTERM/SIGINT)

```
1. Masqued receives SIGTERM or SIGINT signal
   → Signal handler sets shutdown_flag = 1

2. Masqued stops accepting new connections:
   → Close bind_srv listener
   → Close face_srv listener
   → No new apps or FACEs can connect

3. Masqued notifies all connected apps:
   → For each session: send ERROR(12) with "masqued shutting down"
   → Close BIND connections to apps

4. Masqued shuts down all FACEs:
   → For each face in faces[]:
     - Send CLOSE_SURFACE for all surfaces using this FACE
     - Send SIGTERM to FACE process
     - Wait briefly for graceful exit
     - Send SIGKILL if needed

5. Masqued reaps all FACE processes:
   → waitpid() loop until all faces reaped
   → Timeout: 10 seconds total, then exit

6. Masqued cleans up resources:
   → Close store (SQLite database)
   → Free config
   → Close log file
   → Remove socket files (bind_uri, face_uri)
   → Exit(0)
```

### Timeout Handling

```
FACE_HELLO timeout (5 seconds):
  → If FACE doesn't send FACE_HELLO after spawn:
    - Send ERROR(12) to app: "FACE failed to initialize"
    - Kill FACE process (SIGTERM → SIGKILL)
    - session->state = DEAD
    - Remove session

FACE_READY timeout (5 seconds):
  → If FACE doesn't send FACE_READY after NEW_SURFACE:
    - Send ERROR(12) to app: "FACE failed to build surface"
    - Send CLOSE_SURFACE to FACE
    - Kill FACE if no other clients
    - session->state = DEAD
    - Remove session

FACE_SHUTDOWN timeout (2 seconds):
  → If FACE doesn't acknowledge CLOSE_SURFACE:
    - Proceed to forced cleanup
    - Send SIGTERM to FACE process
```

## Key Design Decisions

### Handoff: masqued steps aside
After app connects to FACE, masqued is NOT in the data path. App ↔ FACE communicate directly.
Masqued handles: setup, lifecycle, cleanup. Not message forwarding.

**Signals and vars between FACE and BIND do NOT go to masqued.** After handoff, the face library sends signals/vars directly to connected apps via its `app_srv` (IPC server). Masqued only sees setup traffic (HELLO, REGISTER, FACE_HELLO, FACE_READY, OK_SURFACE). All signal/var traffic goes through the direct face connection after handoff.

### Shared libraries, not raw sockets
libmasque-bind.so (apps) and libmasque-face.so (facades) own the protocol.
Apps and facades never touch raw sockets. We provide C API + Perl bindings.

### Widget tree exposure (TBD)
How libmasque-face.so exposes the Blueprint widget tree to facades is TBD.
Options: parse + callbacks, raw opcodes, widget tree API. Discuss later.

### Surfaces: 1 session = 1 surface
Each app session gets exactly one surface (one window). One FACE process can serve multiple app sessions (multiple surfaces).

### FACE type selection
Masqued owns facade selection. `--facade` CLI flag or `[facade] default` config.
Apps send only their blueprint — masqued spawns the configured facade for all sessions.

### Blueprint resolution
App sends blueprint in HELLO. Masqued resolves:
1. If app sent text → use directly (save to DB if admin configured)
2. If app sent name → look up in DB by (app_name, bp_name)
3. If not in DB → ask admin, or fail

## Implementation Order

### Phase 1: Core daemon ✅
1. masqued.h — types and API
2. masqued.c — main loop, BIND socket, accept
3. session.c — session create/track/destroy
4. main.c — entry point, config, log file, signal handling

### Phase 2: Shared libraries ✅
5. libmasque-bind.so — bind.h, bind.c (callbacks, drain)
6. libmasque-face.so — face.h, face.c, face_cmd.c, face_data.c, face_tree.c

### Phase 3: FACE spawning ✅
7. spawn.c — posix_spawn FACE process, resolve binary path
8. FACE socket — accept FACE connections
9. FACE_HELLO/FACE_READY handling

### Phase 4: Blueprint pipeline ✅
10. Blueprint resolution (from REGISTER or DB)
11. Parse → validate → i18n translate → emit
12. Send widget tree to FACE

### Phase 5: App handoff ✅
13. Send FACE URI to app via OK_SURFACE
14. Session cleanup on disconnect
15. FACE lifecycle (ref_count, kill when last app disconnects)

### Phase 6: Admin commands ✅
16. Admin flag check on HELLO (config whitelist)
17. CMD_* message handling
18. STATE_* responses

### Phase 7: Integration test ✅
19. tests/facebind/ — masqued + mock_face + app trading traffic

### Phase 8: Still TODO
20. Perl XS bindings for bind/face
21. Multi-client test
22. Broadcast test
23. Disconnect/cleanup tests

## Existing Code Reuse

- `src/com/` — IPC library (libipc.a): `ipc_server_t`, `ipc_client_t`, `ipc_event_t`
- `src/masqued/parse/` — parser, validator, emitter, translate (already built)
- `src/masqued/store/` — SQLite store (already built)
- `src/config/` — INI config parser (already built)
- `src/log.h` — logging (already built)

### IPC usage

| Component | Role | Uses |
|-----------|------|------|
| masqued | BIND socket server | `ipc_server_t` |
| masqued | FACE socket server | `ipc_server_t` |
| libmasque-bind.so | Connect to masqued | `ipc_client_t` |
| libmasque-bind.so | Connect to FACE | `ipc_client_t` |
| libmasque-face.so | Connect to masqued | `ipc_client_t` |
| libmasque-face.so | Accept app connections | `ipc_server_t` |

## Test Strategy

- Unit tests for session management
- Unit tests for message serialization/deserialization
- Integration test: masqued + mock face + mock app (`tests/facebind/`)
  - Driver starts masqued, connects as app via raw IPC
  - App sends HELLO → OK_GET_READY → REGISTER
  - masqued spawns mock_face via posix_spawn
  - mock_face sends FACE_HELLO, receives NEW_SURFACE, sends FACE_READY
  - App receives OK_SURFACE — full handshake verified
