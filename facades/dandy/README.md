# dandy

HTML facade for masque. Renders widget trees as HTML in a web browser via WebSocket.

## Architecture

A single C binary that:

1. Connects to masqued via the face API (same as veneer/rapture)
2. Runs an HTTP server serving `index.html`, `style.css`, `client.js`
3. Bridges widget trees to the browser over WebSocket

```
masqued ←→ dandy (C server) ←→ WebSocket ←→ browser
```

## Build

```sh
make
```

Requires the masque libraries built in `../../masque/lib/`.

## Usage

```sh
./dandy --masqued-socket <uri> --session-id <id> [--port <port>] [--no-browser]
```

- `--masqued-socket <uri>` — masqued IPC socket (required)
- `--session-id <id>` — session ID from masqued (required)
- `--port <port>` — HTTP/WebSocket server port (default: 8080)
- `--no-browser` — don't auto-open browser

### With squiz (single-app preview)

```sh
squiz -f ./dandy -b app.masque -l app_logic
```

### Auto-open

By default, dandy opens `http://localhost:8080` in your browser using
`$BROWSER` or `xdg-open`. Use `--no-browser` to suppress.

## Widget mapping

| Masque widget  | HTML element                         |
|----------------|--------------------------------------|
| Window         | div.mw-window                        |
| Box            | div.mw-box (flexbox)                 |
| Label          | span.mw-label                        |
| Button         | button.mw-button                     |
| Entry          | input.mw-entry                       |
| TextArea       | textarea.mw-textarea                 |
| Separator      | hr.mw-separator                      |
| Checkbox       | label.mw-checkbox                    |
| Radio          | label.mw-checkbox                    |
| Slider         | input[type=range]                    |
| Stepper        | input[type=number]                   |
| Image          | img.mw-image                         |
| Link           | a.mw-link                            |
| ComboBox       | select.mw-combobox                   |
| ProgressBar    | div.mw-progressbar                   |
| ScrolledView   | div.mw-scrolled                      |
| Notebook       | div.mw-notebook                      |
| Grid           | div.mw-grid                          |
| StatusBar      | div.mw-statusbar                     |
| MenuBar        | div.mw-menubar                       |
| Menu           | div.mw-menu                          |
| MenuItem       | button.mw-menuitem                   |
| Toolbar        | div.mw-toolbar                       |
| ToolItem       | button.mw-toolitem                   |
| FilePicker     | input[type=file]                     |
| Dialog         | div.mw-dialog                        |
| Emoji          | span.mw-emoji                        |
| Title          | div.mw-title                         |
| Expander       | div.mw-expander (collapsible)        |
| Markdown       | div.mw-markdown (rendered HTML)      |

## WebSocket protocol

Server sends JSON messages:

```json
{"type":"tree","widgets":[...],"root":1}
{"type":"var","id":5,"key":"text","value":"New text"}
{"type":"css","value":"body { font-size: 16px; }"}
```

Client sends JSON messages:

```json
{"type":"signal","name":"on_click","value":"button text"}
{"type":"var","key":"checked","value":true}
```

## CSS override

Stylesheets from masqued (CSS dialect) are forwarded to the browser
via the `css` WebSocket message. The client injects them as a `<style>`
element, overriding the default widget styles.

## Dependencies

- libmasque-face.so
- libipc.a
- libnng
- No external HTTP/WebSocket libraries — all self-contained
