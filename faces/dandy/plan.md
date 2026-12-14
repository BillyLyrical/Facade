# dandy — HTML/WebSocket Face

## Overview

Renders Facade widget trees as HTML in a web browser via WebSocket.
Connects to facaded via the face API, serves a static HTML page,
and bridges widget trees to the browser in real time.

```
facaded ←→ dandy (C server) ←→ WebSocket ←→ browser
```

## Files

| File | Purpose |
|------|---------|
| `plan.md` | This file |
| `Makefile` | Build against libfacade-face + libipc + libnng |
| `dandy.c` | C server: face API client, HTTP server, WebSocket bridge |
| `index.html` | Entry page — loads style.css + client.js |
| `style.css` | Widget styles (mw-* classes) |
| `client.js` | Browser-side widget renderer, signal/var handlers |

## Architecture

### Server (dandy.c)

Pure C, no external HTTP library. Self-contained WebSocket implementation
(SHA-1, base64, frame encode/decode). Same approach as the v1 dandy.

**Startup:**
1. Parse args: `--facaded-socket`, `--session-id`, `--port`, `--no-browser`
2. Default port = `8079 + session_id` (session 1 → 8080) — one origin per
   app instance so tabs/locks never clobber across instances
3. `facade_face_connect()` → register callbacks → `facade_face_hello()`
4. Start HTTP server on derived/explicit `--port`
5. Auto-open browser only if no WS viewer attached within ~1.2s (restart
   reuses the open tab; `DANDY_NO_BROWSER=1` / `--no-browser` skips)
6. Enter `poll()` loop: face fd + app-channel fd + HTTP listen + WebSocket

**Callbacks (v2 face API):**
- `on_widget` → build HtmlWidget tree from flat callback stream
- `on_prop` → store properties on each widget
- `on_done` → serialize tree as JSON, broadcast to all WebSocket clients
- `on_var` → serialize var update as JSON, broadcast
- `on_config` → forward CSS stylesheet to browser
- `on_close` → clear tree, send empty tree to browser (hot reload)

**WebSocket protocol:**

Server → Client:
```json
{"type":"tree","widgets":[...],"root":1}
{"type":"var","id":5,"key":"text","value":"New text"}
{"type":"css","value":"body { font-size: 16px; }"}
```

Client → Server:
```json
{"type":"signal","name":"on_click","value":"button text"}
{"type":"var","key":"checked","value":true}
```

### Client (client.js)

Browser-side widget renderer. Maintains a `widgets` map (id → DOM element).
On `tree` message: clear and rebuild DOM. On `var` message: update individual
widget properties in place.

**Widget creation:** Factory pattern — `creators[type](props)` returns a DOM
element with event listeners wired to `send_signal`/`send_var`.

**Var updates:** Switch on widget type, apply property to DOM element.

### CSS (style.css)

All widgets use `.mw-*` prefix. Flexbox layout for boxes, CSS grid for grids.
Minimal, clean design. Stylesheet from facade can override via WebSocket CSS message.

## Widget Mapping

| Widget | HTML | Notes |
|--------|------|-------|
| App(2) | div.mw-app | Container |
| Window(3) | div.mw-window | Card-style container |
| Box(5) | div.mw-box | Flexbox, orientation prop |
| Label(6) | span.mw-label | Text display |
| Button(18) | button.mw-button | Click → signal |
| Entry(14) | input.mw-entry | Text/password input |
| TextArea(15) | textarea.mw-textarea | Multiline input |
| CheckBox(19) | label.mw-checkbox | Toggle → var |
| Radio(20) | label.mw-checkbox | Radio input |
| ComboBox(21) | select.mw-combobox | Dropdown → var |
| Slider(17) | input[type=range] | Range → var |
| Stepper(16) | input[type=number] | Number → var |
| Image(11) | img.mw-image | URI prop |
| Link(13) | a.mw-link | External link |
| Separator(12) | hr.mw-separator | Divider |
| ProgressBar(22) | div.mw-progressbar | Fill bar |
| StatusBar(28) | div | Bottom status |
| ScrolledViewport(7) | div (overflow:auto) | Scrollable |
| Notebook(8) | div.mw-notebook | Tab container |
| Grid(29) | div.mw-grid | CSS grid |
| HSpacer(9) | div (flex:1) | Horizontal fill |
| VSpacer(10) | div (flex:1) | Vertical fill |
| MenuBar(23) | div (flex) | Horizontal menu |
| Menu(24) | div (flex) | Dropdown menu |
| MenuItem(25) | button | Menu action |
| Toolbar(26) | div | Top toolbar |
| ToolItem(27) | div | Toolbar item |
| FilePicker(30) | input[type=file] | File select |
| Dialog(31) | div.mw-dialog | Modal-like panel |
| Emoji(32) | span.mw-emoji | Unicode glyph |
| Title(33) | div.mw-title | Styled text |
| Expander(34) | div.mw-expander | Collapsible section |
| Markdown(35) | div.mw-markdown | Rendered markdown |

## Build Dependencies

- libfacade-face.so (build from `facade/src/face/`)
- libipc.a (build from `facade/src/com/`)
- libnng (build from `~/dev/nng/build/`)
- No additional libraries — HTTP/WS is self-contained

## Usage

```bash
# With facaded
dandy --facaded-socket unix:///path/to/face.sock --session-id 1

# With squiz (single-app preview)
squiz -f dandy -b app.face -l app_logic

# Options
--port <port>      HTTP server port (default 8080)
--no-browser       Don't auto-open browser
```

## Hot Reload

When facaded re-sends a tree (blueprint change), dandy receives:
1. `on_close` → clears tree, sends empty tree to browser
2. `on_widget`/`on_prop`/`on_done` → rebuilds tree, sends new JSON

Browser rebuilds DOM on next `tree` message.

## Implementation Notes

- Ported from v1 dandy (facehand API) to v2 face API
- Raw socket HTTP server — no civetweb/libmicrohttpd dependency
- SHA-1 + base64 implemented inline for WebSocket handshake
- poll() event loop integrates face drain + HTTP accept + WS read
- Docroot determined from `/proc/self/exe` path
- CSS forwarded to browser via `on_config` callback
