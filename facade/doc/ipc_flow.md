# IPC Flow

## Overview

facaded is the central broker. Apps connect via BIND socket, faces connect via FACE socket.
After handshake, apps and faces communicate directly. Wire protocol: 4-byte small header
`[cmd:u8][session:u16][surface:u8]`. Flat command bytes, CMD_COUNT = 0x72 (114 commands).

## Message Types

### BIND socket (App ↔ FACADED)

| Cmd | Name | Dir | Payload |
|-----|------|-----|---------|
| 0x00 | HELLO | App→FACADED | name, flags |
| 0x01 | QUIT | App→FACADED | — |
| 0x02 | SHUTDOWN | App→FACADED | — |
| 0x35 | REGISTER | App→FACADED | blueprint |
| 0x31 | CLOSE | App→FACADED | — |
| 0x12 | OK_HELLO | FACADED→App | session_id |
| 0x13 | OK_SURFACE | FACADED→App | face_uri |
| 0x11 | ERROR | FACADED→App | message |
| 0x33 | LAST_SURFACE | FACADED→App | surface_id, running |
| 0x34 | SURFACE_GONE | FACADED→Face | — |
| 0x25 | FACE_CRASHED | FACADED→App | — |
| 0x70 | SEND_BLUEPRINT | App→FACADED | text |
| 0x71 | USE_BLUEPRINT | App→FACADED | name |

### FACE socket (FACE ↔ FACADED)

| Cmd | Name | Dir | Payload |
|-----|------|-----|---------|
| 0x20 | FACE_HELLO | FACE→FACADED | session_id, listen_uri |
| 0x21 | FACE_READY | FACE→FACADED | surface_id |
| 0x22 | FACE_SIGNAL | FACE→FACADED | name, type, value |
| 0x23 | FACE_VAR | FACE→FACADED | name, type, value |
| 0x24 | FACE_LOG | FACE→FACADED | level, message |
| 0x25 | FACE_CRASHED | FACE→FACADED | — |
| 0x36 | INIT | FACADED→FACE | session_id |
| 0x30 | NEW_SURFACE | FACADED→FACE | surface_id, has_style, [dialect, style], tree |
| 0x31 | CLOSE | FACADED→FACE | surface_id |
| 0x32 | CLOSE_ACK | FACADED→Face | surface_id |
| 0x40 | VAR_SET | FACADED→FACE | name, type, value |
| 0x59 | SIGNAL_SEND | FACADED→FACE | name, type, value |
| 0x60 | CONFIG | FACADED→FACE | dialect, content |

### Data channel (App ↔ FACE, direct)

| Cmd | Name | Dir | Payload |
|-----|------|-----|---------|
| 0x59 | SIGNAL_SEND | App→FACE | name, type, value |
| 0x5A | SIGNAL | FACE→App | name, type, value |
| 0x40 | VAR_SET | App→FACE | name, type, value |
| 0x40 | VAR_SET | FACE→App | name, type, value |
| 0x26 | CAPTURE_REQUEST | App→FACE | — |
| 0x27 | CAPTURE_IMAGE | FACE→App | png_len, png_data |

### Cross-app (0x03–0x06)

| Cmd | Name | Dir | Payload |
|-----|------|-----|---------|
| 0x03 | CROSSAPP_CONNECT | App→App | — |
| 0x04 | CROSSAPP_VAR_GET | App→App | — |
| 0x05 | CROSSAPP_VAR_SET | App→App | name, type, value |
| 0x06 | CROSSAPP_SIGNAL | App→App | name, type, value |

### Admin commands (0x44–0x56, admin-only)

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
11. FACE → FACADED: FACE_READY(surface_id)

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

## Window Close (Three-Body Protocol)

```
1. FACE detects window close → sends CMD_CLOSE to FACADED
2. FACADED enters SURFACE_CLOSING, sends LAST_SURFACE to App
3. App decides: QUIT (exit) or REGISTER (new surface)
4. FACADED sends CLOSE_ACK to FACE
5. FACE exits or renders new surface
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
