# IPC Flow

## Overview

masqued is the central broker. Apps connect via BIND socket, facades connect via FACE socket.
After handshake, apps and facades communicate directly.

## Message Types

### BIND socket (App ↔ MASQUED)

| Type | Name | Dir | Payload |
|------|------|-----|---------|
| 1 | HELLO | App→MASQUED | name, flags |
| 2 | REGISTER | App→MASQUED | blueprint, facade_pref |
| 3 | BLUEPRINT_TEXT | App→MASQUED | text |
| 4 | QUIT | App→MASQUED | — |
| 5 | SHUTDOWN | App→MASQUED | — |
| 10 | OK_GET_READY | MASQUED→App | session_id |
| 11 | OK_SURFACE | MASQUED→App | surface_id, face_uri |
| 12 | ERROR | MASQUED→App | message |
| 13 | FACE_CRASHED | MASQUED→App | — |

### FACE socket (FACE ↔ MASQUED)

| Type | Name | Dir | Payload |
|------|------|-----|---------|
| 20 | FACE_HELLO | FACE→MASQUED | session_id, listen_uri |
| 21 | FACE_READY | FACE→MASQUED | surface_id |
| 22 | FACE_SIGNAL | FACE→MASQUED | name, type, value |
| 23 | FACE_VAR | FACE→MASQUED | name, type, value |
| 24 | FACE_LOG | FACE→MASQUED | level, message |
| 25 | FACE_DIED | FACE→MASQUED | — |
| 30 | INIT | MASQUED→FACE | session_id |
| 31 | NEW_SURFACE | MASQUED→FACE | surface_id, has_style, [dialect, style_len, style_content], tree_len, tree_data |
| 32 | CLOSE_SURFACE | MASQUED→FACE | surface_id |
| 33 | FACE_VAR_SET | MASQUED→FACE | name, type, value |
| 34 | FACE_SIGNAL_SEND | MASQUED→FACE | name, type, value |
| 35 | CONFIG | MASQUED→FACE | surface_id, dialect, content_len, content |

### Stylesheet Dialects

| Value | Name | Description |
|-------|------|-------------|
| 0 | STYLE_DIALECT_NONE | No stylesheet |
| 1 | STYLE_DIALECT_MASQUE_KV | Default key=value format |
| 2 | STYLE_DIALECT_CSS | GTK CSS |
| 3 | STYLE_DIALECT_QSS | Qt QSS |

### Admin commands (BIND socket, admin-only)

| Type | Name |
|------|------|
| 50 | CMD_ADD_BLUEPRINT |
| 51 | CMD_REMOVE_BLUEPRINT |
| 52 | CMD_SAVE_BLUEPRINT |
| 53 | CMD_ADD_FACADE |
| 54 | CMD_REMOVE_FACADE |
| 55 | CMD_SET_DEFAULT_FACADE |
| 56 | CMD_SET_PREF |
| 57 | CMD_REGISTER_LOGIC |
| 58 | CMD_REMOVE_LOGIC |
| 59 | CMD_ADD_TRANSLATION |
| 60 | CMD_SET_LANGUAGE |

### Admin responses (BIND socket)

| Type | Name |
|------|------|
| 70 | STATE_BLUEPRINTS |
| 71 | STATE_FACADES |
| 72 | STATE_LOGICS |
| 73 | STATE_PREFS |
| 74 | CMD_ACK |
| 75 | STATE_REFRESH |

## Flow

```
1. App starts, given MASQUED socket path
2. App → MASQUED: HELLO(app_name, flags)
3. MASQUED → App: OK_GET_READY(session_id)

4. MASQUED spawns FACE if needed
5. FACE → MASQUED: FACE_HELLO(session_id, listen_uri)
6. MASQUED stores FACE info

7. App → MASQUED: REGISTER(blueprint, facade_pref)
8. MASQUED parses blueprint, validates, emits tree

9. MASQUED → FACE: NEW_SURFACE(session_id, surface_id,
       [has_style, dialect, style_len, style_content,]
       tree_len, tree_data)
   - Stylesheet is bundled when config has [facade] section
   - Widget tree is the emitted binary format

10. FACE parses tree, builds widget hierarchy
11. FACE → MASQUED: FACE_READY(surface_id)

12. MASQUED → App: OK_SURFACE(surface_id, face_uri)
13. App connects directly to FACE's listen socket

14. App ↔ FACE: signals and vars (direct, no MASQUED)
```

## Shutdown

```
1. App → MASQUED: QUIT
2. MASQUED → FACE: CLOSE_SURFACE(surface_id)
3. FACE cleans up surface
4. MASQUED kills FACE if no more sessions
```

## Window Capture (direct app↔FACE)

```
1. App → FACE: CAPTURE_REQUEST (cmd=0x26, surface in header, no payload)
2. FACE captures window natively, encodes to PNG
3. FACE → APP: CAPTURE_IMAGE (cmd=0x27, u32 png_len, u8[] png_data)
   - png_len=0 means unsupported or error
```

Capture goes directly between app and face — no masqued relay.
Same channel as signals and vars (established in step 13 above).

## Stylesheet Delivery

Stylesheets are delivered in two ways:

### 1. Bundled in NEW_SURFACE (initial)

When masqued creates a surface, it bundles the stylesheet from config:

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

The facade applies the stylesheet before parsing the widget tree.

### 2. Runtime MSG_CONFIG (hot-reload)

For facades that support stylesheet changes (e.g., GTK), masqued can send:

```
MSG_CONFIG payload:
  [uint8  dialect]
  [uint32 content_len]
  [char[] content]
```

Facades that don't support hot-reload simply don't register `on_config` — the message is silently dropped.

### Masque-kv Format

The default stylesheet format is simple key=value:

```
font = /usr/share/fonts/truetype/noto/NotoSans-Bold.ttf
font_size = 18
```

Parsed by `masque_parse_stylesheet()` in libmasque-face.

## Wire protocol serendipities

See `doc/serendipities/wire-protocol.md`.

## State/variable system serendipities

See `doc/serendipities/vars.md`.
