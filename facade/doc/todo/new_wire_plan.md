# Wire Protocol Restructure

Flat command bytes. 4-byte small header. Jump table dispatch.

A negative command byte selects the expanded 16-byte header (stubbed
for future/sasquatch use). Positive = small, negative = expanded.

---

## Small Header (current, 4 bytes)

```
[cmd:u8][session:u16][surface:u8] [payload...]
```

| Field | Size | Purpose |
|-------|------|---------|
| cmd | 1 byte | Command (0–126 for small header) |
| session | 2 bytes | Session ID (uint16) |
| surface | 1 byte | Surface ID (uint8) |
| payload | variable | Command-specific data |

**Negative cmd byte** (127–255 as int8_t: −128 to −1) selects
expanded 16-byte header. Stubbed — logs warning and drops message.

---

## Expanded Header (stubbed, 16 bytes)

```
[cmd:i8][session:i32][surface:i16][flags:u8][seq:i32][corr_id:i16] [payload...]
```

| Field | Size | Purpose |
|-------|------|---------|
| cmd | 1 byte | Negative = expanded header |
| session | 4 bytes | Signed. +routable, −local-only |
| surface | 2 bytes | Signed. +forward, −backward |
| flags | 1 byte | Per-message boolean flags |
| seq | 4 bytes | Per-source sequence number |
| corr_id | 2 bytes | Request/response correlation |

---

## Command Map

Flat byte values, 0–126. No family+sub hierarchy. Each command is
one unique byte. Contiguous ranges for easy bounds checking.

```
Set          First   Last    Count
──────────────────────────────────
System       0x00    0x02      3
Cross-app    0x03    0x06      4
OK           0x10    0x1A     11
Face         0x20    0x27      8
Surface      0x30    0x36      7
Var          0x40    0x43      4
Admin        0x44    0x56     19
Signal       0x59    0x5A      2
Config       0x60    0x60      1
State        0x61    0x6B     11
Blueprint    0x70    0x71      2
──────────────────────────────────
Total                     72
CMD_COUNT = 0x73 (115)
```

### System (0x00–0x02)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x00 | HELLO | App→Broker | OK_HELLO |
| 0x01 | QUIT | App→Broker | OK_QUIT or LAST_SURFACE |
| 0x02 | SHUTDOWN | App→Broker | OK_SHUTDOWN |

### Cross-app (0x03–0x06)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x03 | CROSSAPP_CONNECT | App→App | — |
| 0x04 | CROSSAPP_VAR_GET | App→App | CROSSAPP_VAR_SET |
| 0x05 | CROSSAPP_VAR_SET | App→App | — |
| 0x06 | CROSSAPP_SIGNAL | App→App | — |

### OK (0x10–0x1A)

| Cmd | Name | Dir | Purpose |
|-----|------|-----|---------|
| 0x10 | OK | Broker→App | Generic ack |
| 0x11 | ERROR | Broker→App | Generic error |
| 0x12 | OK_HELLO | Broker→App | Ack for HELLO |
| 0x13 | OK_SURFACE | Broker→App | Ack for REGISTER |
| 0x14 | OK_READY | Broker→App | Session ready |
| 0x15 | OK_SHUTDOWN | Broker→App | Ack for SHUTDOWN |
| 0x16 | OK_QUIT | Broker→App | Ack for QUIT |
| 0x17 | OK_BLUEPRINT | Broker→App | Blueprint ack |
| 0x18 | ERROR_DENIED | Broker→App | Permission denied |
| 0x19 | ERROR_PARSE | Broker→App | Blueprint parse error |
| 0x1A | ERROR_SPAWN | Broker→App | Face spawn failed |

### Face (0x20–0x27)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x20 | FACE_HELLO | Face→Broker | OK_HELLO |
| 0x21 | FACE_READY | Face→Broker | — |
| 0x22 | FACE_SIGNAL | Face→Broker | — |
| 0x23 | FACE_VAR | Face→Broker | — |
| 0x24 | FACE_LOG | Face→Broker | — |
| 0x25 | FACE_CRASHED | Face→Broker | — |
| 0x26 | CAPTURE_REQUEST | App→Face | CAPTURE_IMAGE |
| 0x27 | CAPTURE_IMAGE | Face→App | — |

### Surface (0x30–0x36)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x30 | NEW_SURFACE | Broker→Face | FACE_READY |
| 0x31 | CLOSE | Bidirectional | CLOSE_ACK |
| 0x32 | CLOSE_ACK | Bidirectional | — |
| 0x33 | LAST_SURFACE | Broker→App | QUIT or REGISTER |
| 0x34 | SURFACE_GONE | Broker→Face | — |
| 0x35 | REGISTER | App→Broker | OK_SURFACE |
| 0x36 | INIT | Broker→Face | FACE_READY |

### Var (0x40–0x43)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x40 | VAR_SET | Broker→Face | — |
| 0x41 | VAR_GET | App→Broker | VAR_SET |
| 0x42 | VAR_DELETE | Broker→Face | — |
| 0x43 | VAR_LIST | App→Broker | STATE_VARS |

### Admin (0x44–0x56)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x44 | ADD_BLUEPRINT | App→Broker | STATE_ACK |
| 0x45 | REMOVE_BLUEPRINT | App→Broker | STATE_ACK |
| 0x46 | SAVE_BLUEPRINT | App→Broker | STATE_ACK |
| 0x47 | ADD_FACE | App→Broker | STATE_ACK |
| 0x48 | REMOVE_FACE | App→Broker | STATE_ACK |
| 0x49 | SET_DEFAULT_FACE | App→Broker | STATE_ACK |
| 0x4A | SET_PREF | App→Broker | STATE_ACK |
| 0x4B | REGISTER_LOGIC | App→Broker | STATE_ACK |
| 0x4C | REMOVE_LOGIC | App→Broker | STATE_ACK |
| 0x4D | ADD_TRANSLATION | App→Broker | STATE_ACK |
| 0x4E | SET_LANGUAGE | App→Broker | STATE_ACK |
| 0x4F | CLEAR_CACHE | App→Broker | STATE_ACK |
| 0x50 | IMPORT_I18N | App→Broker | STATE_ACK |
| 0x51 | SET_FONT | App→Broker | STATE_ACK |
| 0x52 | SWITCH_FACE | App→Broker | STATE_ACK |
| 0x53 | RELOAD_BLUEPRINT | App→Broker | STATE_ACK |
| 0x54 | ADMIN_CLOSE_SURFACE | App→Broker | STATE_ACK |
| 0x55 | DECLARE_EXPOSED | App→Broker | STATE_ACK |
| 0x56 | DECLARE_ACCEPTED | App→Broker | STATE_ACK |

### Signal (0x59–0x5A)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x59 | SIGNAL_SEND | Broker→Face | — |
| 0x5A | SIGNAL | Face→Broker | — |

### Config (0x60)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x60 | CONFIG | Broker→Face | — |

### State (0x61–0x6B)

| Cmd | Name | Dir | Purpose |
|-----|------|-----|---------|
| 0x61 | STATE_ACK | Broker→App | Command acknowledgement |
| 0x62 | STATE_BLUEPRINTS | Broker→App | List of blueprints |
| 0x63 | STATE_FACES | Broker→App | List of faces |
| 0x64 | STATE_LOGICS | Broker→App | App→face bindings |
| 0x65 | STATE_PREFS | Broker→App | Face preferences |
| 0x66 | STATE_REFRESH | Broker→App | Trigger state refresh |
| 0x67 | STATE_LANGUAGES | Broker→App | Available languages |
| 0x68 | STATE_TRANSLATIONS | Broker→App | Translation entries |
| 0x69 | STATE_FONTS | Broker→App | Installed fonts |
| 0x6A | STATE_SESSIONS | Broker→App | Active sessions |
| 0x6B | STATE_VARS | Broker→App | All vars |

### Blueprint (0x70–0x71)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x70 | SEND_BLUEPRINT | App→Broker | OK_BLUEPRINT |
| 0x71 | USE_BLUEPRINT | App→Broker | OK_BLUEPRINT |

---

## Jump Table Dispatch

```c
typedef int (*cmd_handler_t)(facaded_t *m, int handle,
                             uint16_t session_id, uint8_t surface_id,
                             const uint8_t *payload, uint16_t payload_len);

static cmd_handler_t handlers[CMD_COUNT] = {
    [CMD_HELLO]  = handle_hello,
    [CMD_QUIT]   = handle_quit,
    // ...
};

// Dispatch
int8_t cmd_raw = (int8_t)p[0];
if (cmd_raw < 0) { /* expanded header stub */ break; }
uint8_t cmd = (uint8_t)cmd_raw;
if (cmd >= CMD_COUNT || !handlers[cmd]) { log_warn(...); break; }
handlers[cmd](m, handle, session_id, surface_id, payload, payload_len);
```

---

## Implementation Phases

| Phase | What | Status |
|-------|------|--------|
| 1 | Wire protocol: 4-byte header, flat commands | ✅ DONE |
| 2 | Surface close lifecycle (three-body) | ✅ DONE |
| 3 | Inter-app communication (facaded relay) | 🔄 IN PROGRESS |
| 4 | Remote transport (QUIC, Dexterity) | future |
| 5 | SubSurface widget (embedded sessions) | future |
| 6 | Sasquatch integration (multi-user) | future |
| 7 | Meta-tools and protocol observability | future |

---

## Files Modified (Phase 1 — flat commands)

### Core wire layer
- `facade/src/com/wire.h` — Flat CMD_* constants, CMD_COUNT=114, TAG_* via opcodes.h
- `facade/src/com/message.h` — `msg_buf_t msg_begin(cmd, session, surface)`, 4-byte header
- `facade/src/com/message.c` — Implementation
- `facade/src/com/socket.h/c` — event_pipe_t abstraction
- `facade/src/com/log.c` — Centralized logging

### facaded
- `facade/src/facaded/facaded.c` — Jump tables (bind_handlers, face_handlers), 4-byte parsing
- `facade/src/facaded/session/session.c` — msg_begin calls
- `facade/src/facaded/session/face_handlers.c` — msg_begin calls
- `facade/src/facaded/session/surface.c` — msg_begin calls
- `facade/src/facaded/session/crossapp.c` — Flat CMD_CROSSAPP_* dispatch
- `facade/src/facaded/admin/admin_cmd.c` — admin_handlers jump table, flat CMD_*
- `facade/src/facaded/admin/admin_state.c` — state_handlers jump table, flat CMD_STATE_*

### bind library
- `facade/src/bind/bind.h` — `facade_state_fn(b, cmd, payload, len, ud)`
- `facade/src/bind/bind_internal.h` — `bind_build_msg(cmd, session, surface, ...)`
- `facade/src/bind/bind.c` — 4-byte header in bind_build_msg, flat CMD_FACE_*
- `facade/src/bind/bind_recv.c` — 4-byte header parsing, flat CMD_* dispatch
- `facade/src/bind/bind_admin.c` — send_admin_cmd(cmd, ...), flat CMD_*
- `facade/src/bind/bind_crossapp.c` — Flat CMD_CROSSAPP_*, CMD_DECLARE_*

### face library
- `facade/src/face/face_cmd.c` — 4-byte header parsing, flat CMD_NEW_SURFACE/CLOSE/CLOSE_ACK/VAR_SET/SIGNAL_SEND/CONFIG
- `facade/src/face/face_data.c` — 4-byte header parsing, flat CMD_FACE_SIGNAL/CMD_FACE_VAR
- `facade/src/face/face.c` — Removed unused send_to_facaded

### apps
- `apps/groucho/main.c` — on_state callback: (b, cmd, payload, len, ud)
- `apps/fonzie/main.c` — on_state callback: (b, cmd, payload, len, ud)

### bindings
- `bindings/python/_facade_bind.c` — state_trampoline updated

### parse
- `facade/src/facaded/parse/parser.h` — includes opcodes.h
- `facade/src/facaded/parse/emitter.c` — removed duplicate TAG_* defines

---

## Three-Body Protocol

### Full lifecycle

```
APP                        FACADED                    FACE
  │                          │                          │
  │── HELLO ────────────────→│                          │
  │←── OK_HELLO ─────────────│                          │
  │                          │                          │
  │── USE_BLUEPRINT ────────→│                          │
  │←── OK_BLUEPRINT ─────────│                          │
  │                          │                          │
  │── REGISTER ─────────────→│                          │
  │←── OK_SURFACE ───────────│                          │
  │                          │── (spawns face) ────────→│
  │                          │                          │
  │                          │←── FACE_HELLO ───────────│
  │                          │── OK_FACE_HELLO ────────→│
  │                          │                          │
  │                          │── INIT ─────────────────→│
  │                          │←── FACE_READY ───────────│
  │                          │                          │
  │                          │── NEW_SURFACE ──────────→│
  │                          │←── FACE_READY ───────────│
  │                          │                          │
  │←── OK_SURFACE ───────────│ (app connects to face)   │
  │                          │                          │
  │         (app ↔ face: signals, vars — direct)         │
```

### Close lifecycle

```
FACE                      FACADED                    APP
  │                          │                         │
  │── CLOSE ────────────────→│                         │
  │                          │── LAST_SURFACE ────────→│
  │                          │                         │ (decide:
  │                          │                         │  quit? new surface?)
  │                          │←── QUIT or REGISTER ────│
  │                          │                         │
  │←── CLOSE_ACK ────────────│                         │
  │   or NEW_SURFACE ────────│ (if new surface)        │
  │                          │                         │
  │── FACE_READY ───────────→│ (if new surface)        │
  │── SURFACE_GONE ─────────→│ (if quit)               │
  │   (face exits)           │── OK_QUIT ─────────────→│
  │                          │   (session ends)        │
```

---

## Verification

### Phase 1
- [x] Build all components (facaded, face, bind, apps)
- [x] Flat CMD_* constants, no SUB_*
- [x] 4-byte small header in all message paths
- [x] Jump table dispatch (BIND, FACE, QUIC, admin, state)

### Phase 2
- [x] Close veneer window — does NOT respawn
- [x] groucho receives LAST_SURFACE → sends QUIT → exits
- [x] Face receives SURFACE_GONE → exits cleanly
- [x] No zombie processes

### Phase 3
- [ ] Two apps establish cross-app connection
- [ ] App A reads App B's exposed vars
- [ ] App A writes to App B's accepted vars
- [ ] App A sends signal to App B
- [ ] Crash recovery: App B crashes → App A gets CLOSE notification
