# dandy — HTML Face (embedded WebKit)

## Overview

Renders Facade widget trees as HTML/JS **inside an in-process WebKitGTK
view** — no external browser, no HTTP port, no WebSocket server.

```
facaded ←→ dandy (C, GMainLoop) ←→ WebKitWebView (same process)
```

dandy is one of the standard-debian-package faces:
veneer (GTK3), flintlock (FLTK), dandy (WebKitGTK), tk (soon), newt TUI (soon).

## Why embedded WebKit (decision record)

v1/v2 dandy served HTTP+WS on `8079+session_id` and `fork()`ed
`$BROWSER`/`xdg-open` after a 1.2s wait. That was dropped:

- **Slow** — browser cold-start + attach-race heuristic
- **Insecure** — steered the user's default browser (profile, cookies,
  extensions) onto a localhost origin we serve; the open port was itself
  surface
- **Fragile** — tab/port/localStorage collisions across sessions

WebKitGTK (`libwebkit2gtk-4.1-dev`) is the same engine as Safari,
GObject/C like the rest of the house, apt-maintained. The view is the
face window; content loads over a private `dandy://` scheme; the bridge
is in-process script message handlers. Nothing listens.

## Files

| File | Purpose |
|------|---------|
| `plan.md` | This file |
| `Makefile` | pkg-config `webkit2gtk-4.1` + `facade-face` |
| `dandy.c` | face API client, WebKit window, scheme + JS bridge |
| `index.html` | Entry page — loads style.css + client.js |
| `style.css` | Widget styles (mw-* classes) |
| `client.js` | Browser-side widget renderer; transport shim |

## Architecture

### Container (dandy.c)

`GtkWindow` + `WebKitWebView`, ephemeral website data manager (no
persistent cookies/cache — each face instance is disposable). Window
title tracks `document.title` (`notify::title`).

**Docroot** — unchanged: derived from `/proc/self/exe` (so the
`~/bin/dandy` symlink → `~/.facade/lib/dandy` layout keeps working).
Served to the view by a `WebKitURISchemeRequest` handler for the custom
`scheme "dandy"`:

```
dandy:///index.html   → <docroot>/index.html   (text/html)
dandy:///style.css    → <docroot>/style.css    (text/css)
dandy:///client.js    → <docroot>/client.js    (application/javascript)
```

Custom scheme instead of `file://`: clean single origin, no
file-access settings, no directory escape — the handler only ever maps
the three fixed names.

**Bridge (replaces WebSocket):**

- JS → C: `webkit_user_content_manager_register_script_message_handler
  ("dandy")`; client.js calls
  `window.webkit.messageHandlers.dandy.postMessage(json)`;
  `script-message-received` → existing `handle_client_msg()` untouched.
- C → JS: `webkit_web_view_run_javascript(view,
  "window.__dandy_recv(<json>)")` — the JSON is emitted as an object
  literal (already valid JS). Replaces `ws_broadcast()`; the call sites
  (`on_done`, `on_var`, `on_config`, `on_close`, `on_hide`) keep their
  payloads byte-for-byte.
- **Late join**: page load finishes after `on_done` can fire — cache
  `last_json` (already there) **and** the last css message; on
  `notify::load-changed` → `FINISHED`, replay both. Replaces the
  WS late-join cache.

**Event loop** — `poll()` over face/app/listen/ws fds is gone.
`GMainLoop` with `g_timeout_add(10, …)` → `facade_face_drain()` — the
same house pattern veneer uses (`g_timeout_add`); the 100ms poll in v1
already drained unconditionally for the same reason (app accepts arrive
with no broker traffic).

**Removed wholesale** (~450 lines): HTTP server, WebSocket handshake /
SHA-1 / base64 / frame codec, `open_browser()`, the 1.2s attach-wait,
`--port`, `--no-browser`.

### Client (client.js)

Unchanged widget creators (`creators[type](props)`), vars map, signal
wiring. Only the transport changes:

```js
// send: C-bound postMessage (no WebSocket)
function send(obj) {
  window.webkit.messageHandlers.dandy.postMessage(JSON.stringify(obj));
}
// recv: injected by dandy.c
window.__dandy_recv = function (msg) { … existing switch on type … };
```

### Security policy

- `decide-policy`: allow navigation only to `dandy://` (our own
  docroot). `http(s)` allowed **only** when `navigation-type` is
  `LINK_CLICKED` (Link widget / markdown href are deliberate user
  clicks — hand to `g_app_info_launch_default_for_uri`, then cancel);
  redirects and script-initiated navigations to `http(s)` → deny.
- `create` (new window/tab) → NULL, always.
- `permission-request` (mic/camera/geolocation/notifications) → deny.
- `WebKitSettings`: `javascript-can-open-windows` FALSE,
  `allow-file-access-from-file-urls` FALSE, developer extras only under
  `DANDY_DEBUG`.

## Widget mapping

Unchanged from v1 — client.js creators are transport-agnostic:

| Facade widget | HTML element |
|---------------|--------------|
| App(2) | div.mw-app |
| Window(3) | div.mw-window (card-style container) |
| Box(5) | div.mw-box (flexbox, orientation prop) |
| Label(6) | span.mw-label |
| Button(18) | button.mw-button (click → signal) |
| Entry(14) | input.mw-entry (password mode supported) |
| TextArea(15) | textarea.mw-textarea |
| CheckBox(19) | label.mw-checkbox |
| Radio(20) | label.mw-checkbox |
| ComboBox(21) | select.mw-combobox |
| Slider(17) | input[type=range] |
| Stepper(16) | input[type=number] |
| Image(11) | img.mw-image (URI prop; dandy:// handler for local) |
| Link(13) | a.mw-link (external → decide-policy → xdg-open) |
| Separator(12) | hr.mw-separator |
| ProgressBar(22) | div.mw-progressbar |
| StatusBar(28) | div (bottom) |
| ScrolledViewport(7) | div (overflow:auto) |
| Notebook(8) | div.mw-notebook (tabs) |
| Grid(29) | div.mw-grid (CSS grid) |
| HSpacer(9) / VSpacer(10) | div (flex:1) |
| MenuBar(23) / Menu(24) / MenuItem(25) | div (flex) / dropdown / button |
| Toolbar(26) / ToolItem(27) | div / button |
| FilePicker(30) | input[type=file] |
| Dialog(31) | div.mw-dialog (modal-like) |
| Emoji(32) | span.mw-emoji |
| Title(33) | div.mw-title |
| Expander(34) | div.mw-expander (collapsible) |
| Markdown(35) | div.mw-markdown (rendered HTML) |

## Protocol (JSON, unchanged shapes)

C → JS (`window.__dandy_recv`):

```json
{"type":"tree","widgets":[...],"root":1}
{"type":"var","id":5,"key":"text","value":"New text"}
{"type":"css","value":"body { font-size: 16px; }"}
{"type":"hide"}
```

JS → C (`postMessage`):

```json
{"type":"signal","name":"on_click","value":"button text"}
{"type":"var","key":"checked","value":true}
```

## Close / hide lifecycle

v1 had no window — a closed tab only dropped the WS client. Embedded
means a real window, so follow the veneer/flintlock table:

| Event | Behavior |
|-------|----------|
| User X (last window) | hide → `CMD_CLOSE` → wait `CLOSE_ACK` |
| User X (not last) | hide only (v1 had one surface per process — likely moot) |
| Broker `CMD_CLOSE` | destroy window, clear tree |
| `HIDE_SURFACE` | hide only — process stays (swap) |
| PROMPT_REOPEN | re-show window ( GTK `gtk_widget_show`) |

## Build deps

| Dep | Discovery |
|-----|-----------|
| webkit2gtk-4.1 | pkg-config `webkit2gtk-4.1` (apt `libwebkit2gtk-4.1-dev`) |
| libfacade-face + libipc + libnng | pkg-config `facade-face` or in-tree `FACADE_ROOT` |

Makefile joins the in-tree face pattern: `FACADE_ROOT ?= $(abspath ../..)`
+ `include config.mk` (drop the out-of-tree sibling probing).

## Usage

```bash
dandy --facaded-socket <uri> --session-id <id>
# with squiz:
squiz -f ./dandy -b app.face -l app_logic
```

`--port` / `--no-browser` / `DANDY_NO_BROWSER` are gone — there is no
port and no browser to open.

## Integration TODO (outside this directory)

- `tools/update.sh`, `tools/clean.sh`: retarget `$FACES_EXT/dandy` →
  `faces/dandy` (in-tree); asset copy to `~/.facade/lib/dandy` stays
- `test/face_swap`: dandy smoke is HTTP 200 on port — replace with
  process-alive check (no port exists)
- Out-of-tree mentions to flip: `README.md`, `faces/README.md`,
  `faces/plan.md`, `facade/doc/ai_intro.md`, `facade/doc/install.md`
- `facaded.service` ExecStop `pkill -x dandy` — still correct

## Implementation steps

1. Makefile: `webkit2gtk-4.1` pkg-config, in-tree `FACADE_ROOT`
2. dandy.c: strip HTTP/WS/SHA-1/base64/`open_browser` + flags
3. dandy.c: GtkWindow + WebKitWebView, ephemeral manager, `dandy://`
   scheme handler, script-message handler, `__dandy_recv` sender
4. dandy.c: GMainLoop + 10ms drain; replay tree+css on load-finish
5. client.js: transport shim (postMessage send / `__dandy_recv` recv)
6. decide-policy + permission lockdown (Security policy section)
7. close-request lifecycle (veneer/flintlock table above)
8. Integration TODO: update.sh/clean.sh/face_swap/docs
9. Build + smoke: `squiz -f faces/dandy/dandy …` hello window,
   Greet updates label, Quit tears down

## User Zoom (Ctrl+Wheel)

`on_scroll` on the WebView: Ctrl+wheel steps `g_zoom` (0.5..3.0, ×1.1)
and calls `webkit_web_view_set_zoom_level`. That scales all type —
the WebKit face's own type size. In-process only; no Var, no spec.

JS does **not** handle zoom (Shift+wheel / `:root` font-size was a
dead path — WebKit never delivered a useful gesture). One mechanism:
C-side zoom level.

## Surface capture

`CMD_CAPTURE_REQUEST` → `on_capture` → `gdk_pixbuf_get_from_window` on
the surface's GtkWindow → PNG → `facade_face_send_capture_image`.
Same shape as veneer. Failures (no window / no GdkWindow / empty
drawable / encode error) reply `len = 0`.

AI trap (copied from veneer): GTK 3.24.49 rejects `-1` full-window size
in `gdk_pixbuf_get_from_surface` — always resolve `gdk_window_get_width/
height` explicitly first.

Text capture is unsupported; the face lib auto-replies empty when
`on_capture_text` is unregistered. No capture test gate (user asked
implement-only).

## Live `muted` (Var push)

One look, one mechanism: the `muted` class, owned by `style.css`.
`apply_muted` is shared by the builders and live `apply_var` so build and
update cannot drift. Label/combobox dim via `.muted` rules; the MenuItem
inline colour became `.mw-menuitem.muted` to keep the same single route.

`truthy()` exists because vars arrive both as JSON bools
(`default(false)`, `send_var_bool`) and as the strings "true"/"false" — a
non-empty `"false"` is truthy in JS, so `!!val` would mute on an unmute.
`muted` is cross-cutting (any widget), so `apply_var` handles it before the
per-type switch. The C side needs no change: `on_var` already forwards any
prop by name.
