# Wire Protocol Command Tree

## Header Format

```
[type:u8][session:u32][surface:u16][sub:u8][flags:u8][seq:u32][corr_id:i16]
```

16 bytes. See `new_wire_plan.md` for field semantics.

## Naming

- **TYPE** — Command family (256 families, byte position in header)
- **SUB** — Command variant (256 per family, byte position in header)

## Dispatch

Two-level indexed jump table. O(1). 2KB per table. L1 cache.

```c
typedef void (*cmd_handler_t)(session_t *s, uint8_t sub,
                              uint8_t *payload, size_t len);

static cmd_handler_t cmd_handlers[256] = {
    [CMD_SYSTEM]    = handle_system,
    [CMD_FACE]      = handle_face,
    [CMD_SURFACE]   = handle_surface,
    [CMD_VAR]       = handle_var,
    [CMD_SIGNAL]    = handle_signal,
    [CMD_CONFIG]    = handle_config,
    [CMD_CROSSAPP]  = handle_crossapp,
    [CMD_ADMIN]     = handle_admin,
    [CMD_STATE]     = handle_state,
    [CMD_PRIVATE_0] = handle_private_0,
    // ... etc
};
```

---

## Command Families

### CMD_SYSTEM (0x01) — Handshake, lifecycle, session-level

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | HELLO | App→Broker | OK(sub=HELLO) | Identify app, get session |
| 0x01 | QUIT | App→Broker | OK(sub=QUIT) or CLOSE(sub=LAST) | Close session |
| 0x02 | SHUTDOWN | App→Broker | OK(sub=SHUTDOWN) | Shut down masqued |

### CMD_OK (0x10) — Acknowledgements and errors

| SUB | Name | Dir | Purpose |
|-----|------|-----|---------|
| 0x00 | OK | Broker→App | Generic ack |
| 0x01 | ERROR | Broker→App | Generic error |
| 0x10 | OK_HELLO | Broker→App | Ack for HELLO |
| 0x11 | OK_SURFACE | Broker→App | Ack for REGISTER |
| 0x12 | OK_READY | Broker→App | Session ready |
| 0x13 | OK_SHUTDOWN | Broker→App | Ack for SHUTDOWN |
| 0x14 | OK_QUIT | Broker→App | Ack for QUIT |
| 0x20 | ERROR_DENIED | Broker→App | Permission denied |
| 0x21 | ERROR_PARSE | Broker→App | Blueprint parse error |
| 0x22 | ERROR_SPAWN | Broker→App | Face spawn failed |

### CMD_FACE (0x20) — Face ↔ broker messages

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | FACE_HELLO | Face→Broker | OK(sub=FACE_HELLO) | Identify session, provide listen URI |
| 0x01 | FACE_READY | Face→Broker | — | Tree rendered, ready for signals |
| 0x02 | FACE_SIGNAL | Face→Broker | — | User interaction (fire-and-forget) |
| 0x03 | FACE_VAR | Face→Broker | — | Widget state update (fire-and-forget) |
| 0x04 | FACE_LOG | Face→Broker | — | Log message (fire-and-forget) |

### CMD_SURFACE (0x31) — Surface lifecycle

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | NEW_SURFACE | Broker→Face | FACE_READY | Send widget tree |
| 0x01 | CLOSE | Bidirectional | CLOSE(sub=ACK) | Close request |
| 0x02 | CLOSE_ACK | Bidirectional | — | Close confirmed |
| 0x03 | LAST_SURFACE | Broker→App | QUIT or REGISTER | Last surface in session |
| 0x04 | SURFACE_GONE | Broker→Face | — | All surfaces gone, exit |
| 0x05 | REGISTER | App→Broker | OK(sub=REGISTER) | Register blueprint |

### CMD_VAR (0x32) — Variable operations

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | VAR_SET | Broker→Face | — | Update var (fire-and-forget) |
| 0x01 | VAR_GET | App→Broker | VAR_SET (with value) | Query var |
| 0x02 | VAR_DELETE | Broker→Face | — | Remove var (fire-and-forget) |
| 0x03 | VAR_LIST | App→Broker | STATE(sub=VARS) | List all vars |

### CMD_SIGNAL (0x33) — Signal operations

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | SIGNAL_SEND | Broker→Face | — | Inject signal (fire-and-forget) |
| 0x01 | SIGNAL | Face→Broker | — | User interaction (routes to app) |

### CMD_CONFIG (0x34) — Configuration

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | CONFIG | Broker→Face | — | Stylesheet/config update (fire-and-forget) |

### CMD_CROSSAPP (0x40) — Inter-app communication

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | CROSSAPP_CONNECT | App→App | OK(sub=CROSSAPP) | Initial handshake |
| 0x01 | CROSSAPP_VAR_GET | App→App | VAR_SET (with value) | Read var from other app |
| 0x02 | CROSSAPP_VAR_SET | App→App | OK(sub=CROSSAPP) | Write var to other app |
| 0x03 | CROSSAPP_SIGNAL | App→App | — | Send signal to other app |

### CMD_ADMIN (0x50) — Admin commands

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | ADD_BLUEPRINT | App→Broker | STATE(sub=ACK) | Register blueprint |
| 0x01 | REMOVE_BLUEPRINT | App→Broker | STATE(sub=ACK) | Remove blueprint |
| 0x02 | SAVE_BLUEPRINT | App→Broker | STATE(sub=ACK) | Save blueprint to file |
| 0x03 | ADD_FACADE | App→Broker | STATE(sub=ACK) | Register facade binary |
| 0x04 | REMOVE_FACADE | App→Broker | STATE(sub=ACK) | Remove facade |
| 0x05 | SET_DEFAULT_FACADE | App→Broker | STATE(sub=ACK) | Set default facade |
| 0x06 | SET_PREF | App→Broker | STATE(sub=ACK) | Set facade preference |
| 0x07 | REGISTER_LOGIC | App→Broker | STATE(sub=ACK) | Bind app to blueprint+facade |
| 0x08 | REMOVE_LOGIC | App→Broker | STATE(sub=ACK) | Remove app binding |
| 0x09 | ADD_TRANSLATION | App→Broker | STATE(sub=ACK) | Add i18n entry |
| 0x0A | SET_LANGUAGE | App→Broker | STATE(sub=ACK) | Set default language |
| 0x0B | CLEAR_CACHE | App→Broker | STATE(sub=ACK) | Clear cached blueprints |
| 0x0C | IMPORT_I18N | App→Broker | STATE(sub=ACK) | Import translations |
| 0x0D | SET_FONT | App→Broker | STATE(sub=ACK) | Set font preference |
| 0x0E | SWITCH_FACADE | App→Broker | STATE(sub=ACK) | Swap all sessions to new facade |
| 0x0F | RELOAD_BLUEPRINT | App→Broker | STATE(sub=ACK) | Re-parse and re-send tree |
| 0x10 | CLOSE_SURFACE | App→Broker | STATE(sub=ACK) | Forcibly close surface |

### CMD_STATE (0x51) — State responses

| SUB | Name | Dir | Purpose |
|-----|------|-----|---------|
| 0x00 | ACK | Broker→App | Command acknowledgement |
| 0x01 | BLUEPRINTS | Broker→App | List of registered blueprints |
| 0x02 | FACADES | Broker→App | List of registered facades |
| 0x03 | LOGICS | Broker→App | List of app-to-facade bindings |
| 0x04 | PREFS | Broker→App | Facade preferences |
| 0x05 | REFRESH | Broker→App | Trigger refresh of all state |
| 0x06 | LANGUAGES | Broker→App | List of available languages |
| 0x07 | TRANSLATIONS | Broker→App | List of translation entries |
| 0x08 | FONTS | Broker→App | List of installed fonts |
| 0x09 | SESSIONS | Broker→App | List of active sessions |
| 0x0A | VARS | Broker→App | List of all vars |

### CMD_PRIVATE (0xF8-0xFF) — App-defined, opaque to masqued

| TYPE | SUB | Purpose |
|------|-----|---------|
| 0xF8 | 0-255 | Private family 0 (app-defined) |
| 0xF9 | 0-255 | Private family 1 (app-defined) |
| 0xFA | 0-255 | Private family 2 (app-defined) |
| 0xFB | 0-255 | Private family 3 (app-defined) |
| 0xFC | 0-255 | Private family 4 (app-defined) |
| 0xFD | 0-255 | Private family 5 (app-defined) |
| 0xFE | 0-255 | Private family 6 (app-defined) |
| 0xFF | 0-255 | Private family 7 (app-defined) |

We define nothing about what these mean. Private apps define their own sub-commands.

---

## Three-Body Protocol (Close Lifecycle)

The RESPAWN BUG happened because the three bodies (APP, MASQUED, FACE) were not all in the conversation. The fix is an explicit three-body dance:

```
FACE                      MASQUED                    APP
  │                          │                         │
  │── CLOSE(sub=REQ) ───────→│                         │
  │                          │── LAST_SURFACE ────────→│
  │                          │                         │ (decide:
  │                          │                         │  quit? new surface?)
  │                          │←── QUIT or REGISTER ────│
  │                          │                         │
  │←── CLOSE(sub=ACK) ───────│                         │
  │   or NEW_SURFACE ────────│ (if new surface)        │
  │                          │                         │
  │── FACE_READY ───────────→│ (if new surface)        │
  │── SURFACE_GONE ─────────→│ (if quit)               │
  │   (face exits)           │── OK_QUIT ─────────────→│
  │                          │   (session ends)        │
```

### State machines

**APP state:**
```
RUNNING → (receives LAST_SURFACE) → DECIDING
DECIDING → (sends QUIT) → DONE
DECIDING → (sends REGISTER) → RUNNING (new surface)
```

**FACE state:**
```
RUNNING → (sends CLOSE REQ) → CLOSING
CLOSING → (receives ACK) → DYING
CLOSING → (receives NEW_SURFACE) → RUNNING (new tree)
DYING → (sends SURFACE_GONE) → DEAD
```

**MASQUED state:**
```
RUNNING → (receives CLOSE from FACE) → CLOSING
CLOSING → (sends LAST_SURFACE to APP) → WAITING
WAITING → (receives QUIT from APP) → CLEANUP
WAITING → (receives REGISTER from APP) → RUNNING (new surface)
CLEANUP → (sends CLOSE ACK to FACE) → DEAD
```

### Key principles

- **Every body is in the conversation.** FACE can't die without MASQUED knowing. APP can't be bypassed. MASQUED doesn't just respawn.
- **Every transition has a message.** No implicit state changes. No "face died, must be a crash."
- **Every message has a handler.** No fire-and-forget for lifecycle commands.
- **Every handler has a state check.** "Am I in the right state to handle this?" Prevents invalid transitions.

---

## Ack Semantics

**Pattern:** Every state-changing command gets an ack. Every informational command is fire-and-forget.

| Command | Ack | Why |
|---------|-----|-----|
| HELLO | OK_HELLO | Session creation must succeed |
| REGISTER | OK_SURFACE | Surface creation must succeed |
| QUIT | OK_QUIT or LAST_SURFACE | Session end must be confirmed |
| SHUTDOWN | OK_SHUTDOWN | Shutdown must be confirmed |
| FACE_HELLO | OK_FACE_HELLO | Face registration must succeed |
| CLOSE | CLOSE_ACK | Close must be confirmed |
| ADMIN_* | STATE_ACK | Admin operations must be confirmed |
| FACE_SIGNAL | (none) | Fire-and-forget, user interaction |
| FACE_VAR | (none) | Fire-and-forget, state update |
| VAR_SET | (none) | Fire-and-forget, var update |
| SIGNAL_SEND | (none) | Fire-and-forget, signal injection |
| CONFIG | (none) | Fire-and-forget, config update |

**Exception:** LAST_SURFACE is a notification, not an ack. It tells the app "your last surface is gone" — the app responds with QUIT or REGISTER, which gets its own ack.
