# Facade Wire Protocol

Flat command bytes. 4-byte small header. Jump table dispatch.
Source of truth for constants: `facade/src/com/wire.h`.

```
0x00–0xDF   Facade commands (flat catalog below)
0xE0–0xFE   Private — unowned; standard components ERROR on these
0xFF        CMD_EXPANDED — sasquatch expanded header (Committee-owned layout)
0xFE        CMD_RELAY    — dexterity expanded header (Committee-owned layout)
```

The zone line is fixed. Facade must not grow into 0xE0+.
Private means **not Facade's** — unowned space for private groups.
Standard components (broker, face lib) ERROR on unexpected private
commands. They never guess, never forward-and-hope. A private message
works end-to-end only when both endpoints are private-aware.

One rule, three layers: widget opcodes >1,000,000, property opcodes
>1,000,000, and wire commands 0xE0–0xFE.

---

## Small Header (the only header, 4 bytes)

```
[cmd:u8][session:u16][surface:u8] [payload...]
```

| Field | Size | Purpose |
|-------|------|---------|
| cmd | 1 byte | Command (unsigned u8; 255 = CMD_EXPANDED, 254 = CMD_RELAY) |
| session | 2 bytes | Session ID (uint16 LE) |
| surface | 1 byte | Surface ID (uint8, session-local) |
| payload | variable | Command-specific data |

The cmd byte is unsigned, always.
255 selects the sasquatch expanded header — CMD_EXPANDED.
254 selects the dexterity expanded header — CMD_RELAY.
Neither is a real command; both select a specialized framing.

Payload strings are `[uint16 len][char[] data]`.
Integers are little-endian.

**Surface identity (Topology A).** `surface:u8` is the app's window
index (1..255 per session). There is no global surface id. A window
is named by the pair `(session, surface)`. Face-side maps MUST key on
the pair, never surface alone.

---

## CMD_EXPANDED (0xFF) and CMD_RELAY (0xFE) — specialized framing

Two reserved dispatch values, two named consumers:

| Value | Name | Consumer | Purpose |
|-------|------|----------|---------|
| 0xFF | CMD_EXPANDED | sasquatch | Remote worker/session framing (multi-client, cross-machine) |
| 0xFE | CMD_RELAY | dexterity | Relay/hop framing (NAT traversal, multi-hop, link healing) |

Both are **not commands** — they select a specialized header type whose
layout is Committee-owned. Stock components log "expanded/relay frame"
and drop; they never interpret the payload.

Why two values instead of one shared 255: sasquatch and dexterity operate
on isolated specialized networks. If they ever need to interoperate (dexterity
relaying a sasquatch session, sasquatch-to-sasquatch federation), the shared
dispatch byte is the handshake — no translation layer needed. The distinction
*is* the namespace. Adjacent values (254/255), neither claims precedence.

A future third specialized network would propose its own value to Committee.
Two consumers is the right threshold: not speculative infrastructure, but two
named needs with real constraints that genuinely don't fit the 4-byte small
header.

---

## Command Map

Flat unsigned byte values. No family+sub hierarchy. Each command is
one unique byte. Contiguous ranges for easy bounds checking.

```
Set          First   Last    Count
──────────────────────────────────
System       0x00    0x02      3
OK           0x10    0x1A     11
Face         0x20    0x2A     11
Surface      0x30    0x3B     12
Var          0x40    0x43      4
Admin        0x44    0x58     19
Signal       0x59    0x5A      2
Config       0x60    0x60      1
State        0x61    0x6B     11
Blueprint    0x70    0x71      2
──────────────────────────────────
Total                     76
CMD_COUNT = 0x73 (115)
```

Admin spans 0x44–0x58 with 0x55–0x56 unassigned (19 defined).

### Unassigned history

Values left open on purpose. No renumbering.

| Range | Was | Status |
|-------|-----|--------|
| 0x03–0x06 | CROSSAPP_* | Removed. Stay unassigned. |
| 0x55–0x56 | DECLARE_* | Removed. Stay unassigned. |

### System (0x00–0x02)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x00 | HELLO | App→Broker | OK_HELLO |
| 0x01 | QUIT | App→Broker | OK_QUIT |
| 0x02 | SHUTDOWN | App→Broker | OK_SHUTDOWN |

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

### Face (0x20–0x2A)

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
| 0x28 | FACE_SESSIONS | Face→Broker | FACE_SESSIONS |
| 0x29 | FACE_ATTACH | Face→Broker | FACE_ATTACH |
| 0x2A | FACE_RELEASE | Face→Broker | FACE_RELEASE |

### Surface (0x30–0x3B)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x30 | NEW_SURFACE | Broker→Face | FACE_READY |
| 0x31 | CLOSE | Bidirectional | CLOSE_ACK |
| 0x32 | CLOSE_ACK | Bidirectional | — |
| 0x33 | LAST_SURFACE | Broker→App | QUIT or REGISTER (deprecated) |
| 0x34 | SURFACE_GONE | Broker→Face | — |
| 0x35 | REGISTER | App→Broker | OK_SURFACE |
| 0x36 | INIT | Broker→Face | FACE_READY |
| 0x37 | SURFACE_CLOSED | Broker→App | — |
| 0x38 | REOPEN_REQUEST | App→Broker | PROMPT_REOPEN |
| 0x39 | PROMPT_REOPEN | Broker→Face | REOPEN_RESULT |
| 0x3A | REOPEN_RESULT | Face→Broker | — |
| 0x3B | HIDE_SURFACE | Broker→Face | — |

LAST_SURFACE is deprecated-but-present.
SURFACE_CLOSED + REOPEN_* are its shipping replacement.

### Var (0x40–0x43)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x40 | VAR_SET | Broker→Face | — |
| 0x41 | VAR_GET | App→Broker | VAR_SET |
| 0x42 | VAR_DELETE | Broker→Face | — |
| 0x43 | VAR_LIST | App→Broker | STATE_VARS |

### Admin (0x44–0x58)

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
| 0x55 | — | unassigned (was DECLARE_EXPOSED) | — |
| 0x56 | — | unassigned (was DECLARE_ACCEPTED) | — |
| 0x57 | SET_STYLE | App→Broker | STATE_ACK |
| 0x58 | SET_I18N | App→Broker | STATE_ACK |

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
uint8_t cmd = p[0];
if (cmd == CMD_EXPANDED) {
    /* reserved forever — no expanded header exists */
    log_warn("CMD_EXPANDED reserved, no expanded header");
    break;
}
if (cmd >= CMD_COUNT || !handlers[cmd]) { log_warn(...); break; }
handlers[cmd](m, handle, session_id, surface_id, payload, payload_len);
```

Golden bytes for the lifecycle path: `test/golden/test_wire_trace.c`.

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

### Close lifecycle (shipping)

```
FACE                      FACADED                    APP
  │                          │                         │
  │── CLOSE ────────────────→│                         │
  │                          │── SURFACE_CLOSED ──────→│ (reason, remaining,
  │                          │                         │  Because text)
  │                          │                         │ (decide:
  │                          │                         │  quit? reopen?)
  │                          │←── QUIT or REGISTER ────│
  │                          │←── REOPEN_REQUEST ──────│ (if reopen)
  │                          │── PROMPT_REOPEN ───────→│ (to face)
  │                          │←── REOPEN_RESULT ───────│
  │←── CLOSE_ACK ────────────│                         │
  │   or NEW_SURFACE ────────│ (if reopen)             │
  │                          │                         │
  │── FACE_READY ───────────→│ (if reopen)             │
  │── SURFACE_GONE ─────────→│ (if quit)               │
  │   (face exits)           │── OK_QUIT ─────────────→│
  │                          │   (session ends)        │
```

LAST_SURFACE is the deprecated predecessor of SURFACE_CLOSED.
