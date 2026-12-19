# IPC Flow

## Overview

facaded is the central broker. Apps connect via BIND socket, faces connect via FACE socket.
After handshake, apps and faces communicate directly. Wire protocol: 4-byte small header
`[cmd:u8][session:u16][surface:u8]`. See `com/wire.h` for `REASON_*` and `reason_name()`.

**Surface identity:** `surface` is **session-local** (that app’s window
index), never a global id. Face messages must use both `session` and
`surface` — a shared face hosts many sessions. See “Surface identity
(Topology A)” in `actual_command_flow.md` and `spec/plan.md`.

## Message Types

### BIND socket (App ↔ FACADED)

| Cmd | Name | Dir | Payload |
|-----|------|-----|---------|
| 0x00 | HELLO | App→FACADED | name, flags |
| 0x01 | QUIT | App→FACADED | — |
| 0x02 | SHUTDOWN | App→FACADED | — |
| 0x35 | REGISTER | App→FACADED | blueprint |
| 0x31 | CLOSE | App→FACADED | (app close_surface) |
| 0x38 | REOPEN_REQUEST | App→FACADED | u16 text_len, text[] |
| 0x12 | OK_HELLO | FACADED→App | session_id |
| 0x13 | OK_SURFACE | FACADED→App | face_uri, u8 reason |
| 0x11 | ERROR | FACADED→App | message |
| 0x37 | SURFACE_CLOSED | FACADED→App | u8 reason, u8 remaining, u16 text_len, text[] |
| 0x33 | LAST_SURFACE | FACADED→App | **deprecated** (u32 running) |
| 0x25 | FACE_CRASHED | FACADED→App | — |
| 0x70 | SEND_BLUEPRINT | App→FACADED | text |
| 0x71 | USE_BLUEPRINT | App→FACADED | name |

### FACE socket (FACE ↔ FACADED)

| Cmd | Name | Dir | Payload |
|-----|------|-----|---------|
| 0x20 | FACE_HELLO | FACE→FACADED | session_id, listen_uri |
| 0x21 | FACE_READY | FACE→FACADED | (session, surface) — both in header |
| 0x22 | FACE_SIGNAL | FACE→FACADED | name, type, value |
| 0x23 | FACE_VAR | FACE→FACADED | name, type, value |
| 0x24 | FACE_LOG | FACE→FACADED | level, message |
| 0x25 | FACE_CRASHED | FACE→FACADED | — |
| 0x36 | INIT | FACADED→FACE | session_id |
| 0x30 | NEW_SURFACE | FACADED→FACE | (session, surface), has_style, [dialect, style], tree |
| 0x31 | CLOSE | face→FACADED: u8 reason; FACADED→face: u8 reason (drop tree) |
| 0x32 | CLOSE_ACK | FACADED→Face | surface_id |
| 0x34 | SURFACE_GONE | FACADED→Face | u8 reason (destroy hidden/replaced) |
| 0x39 | PROMPT_REOPEN | FACADED→Face | u8 reason, u8 remaining, text[] |
| 0x3A | REOPEN_RESULT | FACE→FACADED | u8 result (REOPEN_OK \| FORCE_CLOSE) |
| 0x3B | HIDE_SURFACE | FACADED→Face | u8 reason (reload/swap) |
| 0x40 | VAR_SET | FACADED→FACE | name, type, value |
| 0x59 | SIGNAL_SEND | FACADED→FACE | name, type, value |
| 0x60 | CONFIG | FACADED→FACE | dialect, content |

### Data channel (App ↔ FACE, direct)

| Cmd | Name | Dir | Payload |
|-----|------|-----|---------|
| 0x22 | FACE_SIGNAL | App→FACE | name, type, value |
| 0x23 | FACE_VAR | App→FACE | name, type, value |
| 0x23 | FACE_VAR | FACE→App | name, type, value |
| 0x22 | FACE_SIGNAL | FACE→App | name, type, value |
| 0x26 | CAPTURE_REQUEST | App→FACE | — |
| 0x27 | CAPTURE_IMAGE | FACE→App | png_len, png_data |

Same opcodes as the facaded channel (CMD_FACE_VAR/CMD_FACE_SIGNAL); `bind_recv.c` dispatches identically regardless of source. The old SIGNAL_SEND(0x59)/VAR_SET(0x40) split is used only for facaded→face forwarding (peer sessions).

### Cross-app (0x03–0x06)

| Cmd | Name | Dir | Payload |
|-----|------|-----|---------|
| 0x03 | CROSSAPP_CONNECT | App→App | — |
| 0x04 | CROSSAPP_VAR_GET | App→App | — |
| 0x05 | CROSSAPP_VAR_SET | App→App | name, type, value |
| 0x06 | CROSSAPP_SIGNAL | App→App | name, type, value |

### Admin commands (0x44–0x58, admin-only)

| Cmd | Name |
|-----|------|
| 0x44 | ADD_BLUEPRINT |
| 0x45 | REMOVE_BLUEPRINT |
| 0x46 | SAVE_BLUEPRINT |
| 0x47 | ADD_FACE |
| 0x48 | REMOVE_FACE |
| 0x49 | SET_DEFAULT_FACE |
| 0x4A | SET_PREF |
| 0x4B | REGISTER_LOGIC |
| 0x4C | REMOVE_LOGIC |
| 0x4D | ADD_TRANSLATION |
| 0x4E | SET_LANGUAGE |
| 0x4F | CLEAR_CACHE |
| 0x50 | IMPORT_I18N |
| 0x51 | SET_FONT |
| 0x52 | SWITCH_FACE |
| 0x53 | RELOAD_BLUEPRINT |
| 0x54 | ADMIN_CLOSE_SURFACE |
| 0x55 | DECLARE_EXPOSED |
| 0x56 | DECLARE_ACCEPTED |
| 0x57 | SET_STYLE |
| 0x58 | SET_I18N |

### State queries (0x61–0x6B)

| Cmd | Name |
|-----|------|
| 0x61 | STATE_ACK |
| 0x62 | STATE_BLUEPRINTS |
| 0x63 | STATE_FACES |
| 0x64 | STATE_LOGICS |
| 0x65 | STATE_PREFS |
| 0x66 | STATE_REFRESH |
| 0x67 | STATE_LANGUAGES |
| 0x68 | STATE_TRANSLATIONS |
| 0x69 | STATE_FONTS |
| 0x6A | STATE_SESSIONS |
| 0x6B | STATE_VARS |

### Value types

| Tag | Type | Format |
|-----|------|--------|
| 1 | TAG_STRING | `const char *` |
| 2 | TAG_INT | `int32_t` (8 bytes) |
| 3 | TAG_FLOAT | `double` (8 bytes) |
| 4 | TAG_BOOL | `uint8_t` (1 byte) |

### Stylesheet Dialects

| Value | Name | Description |
|-------|------|-------------|
| 0 | STYLE_DIALECT_NONE | No stylesheet |
| 1 | STYLE_DIALECT_FACADE_KV | Default key=value format |
| 2 | STYLE_DIALECT_CSS | GTK CSS |
| 3 | STYLE_DIALECT_QSS | Qt QSS |

## Flow

```
1. App starts, given FACADED socket path
2. App → FACADED: HELLO(app_name, flags)
3. FACADED → App: OK_HELLO(session_id)

4. FACADED spawns FACE if needed
5. FACE → FACADED: FACE_HELLO(session_id, listen_uri)
6. FACADED stores FACE info

7. App → FACADED: REGISTER(blueprint)
8. FACADED parses blueprint, validates, emits tree

9. FACADED → FACE: NEW_SURFACE(session_id, surface_id,
       [has_style, dialect, style_len, style_content,]
       tree_len, tree_data)
   - Stylesheet is bundled when config has [face] section
   - Widget tree is the emitted binary format

10. FACE parses tree, builds widget hierarchy
11. FACE → FACADED: FACE_READY(session, surface)

12. FACADED → App: OK_SURFACE(face_uri)
13. App connects directly to FACE's listen socket

14. App ↔ FACE: signals and vars (direct, no FACADED)
```

## Shutdown

```
1. App → FACADED: QUIT
2. FACADED → FACE: CLOSE(surface_id)
3. FACE cleans up surface
4. FACADED kills FACE if no more sessions (20s deadline)
```

## Window Close (Three-Body Protocol, V4)

Hide-first, destroy on command. facaded is sole teardown authority.

```
1. User clicks X
   → FACE hides window immediately
   → FACE sends CMD_CLOSE(reason=USER_CLOSED)
2. FACADED → App: CMD_SURFACE_CLOSED(reason, remaining, text)
   (grace timer starts; default close_grace_ms=5000)
3. Default: app silent or accepts
   → grace expires → FACADED → FACE: CLOSE_ACK → destroy
4. Reopen: app calls facade_bind_reopen_surface(id, "Because...")
   → FACADED → FACE: CMD_PROMPT_REOPEN
   → user OK: FACE unhides, REOPEN_OK → RUNNING (no rebuild)
   → user Force Close: FACE destroys, FORCE_CLOSE → DEAD
```

**Silence = accept close** (amateur apps keep running).
See `states.md` and `lifecycle/About.md`.

## Hot Reload / Face Swap (REPLACING)

```
1. CMD_RELOAD_BLUEPRINT or CMD_SWITCH_FACE
2. FACADED → FACE: CMD_HIDE_SURFACE(HOT_RELOAD|FACE_SWAP)
3. FACADED builds tree on target face (NEW_SURFACE)
4. FACE_READY → FACADED → App: OK_SURFACE(uri, reason)
   (if face changed: SURFACE_GONE to old face)
```

## Window Capture (direct app↔FACE)

```
1. App → FACE: CAPTURE_REQUEST (cmd=0x26, surface in header, no payload)
2. FACE captures window natively, encodes to PNG
3. FACE → APP: CAPTURE_IMAGE (cmd=0x27, u32 png_len, u8[] png_data)
   - png_len=0 means unsupported or error
```

No facaded relay. Same channel as signals and vars.

## Stylesheet Delivery

### Bundled in NEW_SURFACE (initial)

```
NEW_SURFACE payload:
  [uint8  has_style]           — 0 or 1
  [if has_style:
    [uint8  dialect]           — STYLE_DIALECT_*
    [uint32 style_len]
    [char[] style_content]
  ]
  [uint32 tree_len]
  [uint8[] tree_data]
```

### Runtime CONFIG (hot-reload)

```
CONFIG payload:
  [uint8  dialect]
  [uint32 content_len]
  [char[] content]
```

Faces that don't support hot-reload simply don't register `on_config`.

### Facade-kv Format

```
font = /usr/share/fonts/truetype/noto/NotoSans-Bold.ttf
font_size = 18
```

Parsed by `facade_parse_stylesheet()` in libfacade-face.

## Wire protocol serendipities

See `doc/serendipities/wire-protocol.md`.

## State/variable system serendipities

See `doc/serendipities/vars.md`.
