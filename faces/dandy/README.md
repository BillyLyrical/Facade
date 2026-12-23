# dandy

HTML face for Facade. One GtkWindow hosts one WebKitWebView; widget trees
render as HTML in-process. No HTTP server, no WebSocket, no external browser.

## Architecture

```
facaded ←→ dandy (C, GMainLoop) ←→ WebKitWebView (same process)
```

- Page assets load from a private `dandy://` scheme (docroot beside the binary).
- JS bridge: `window.webkit.messageHandlers.dandy.postMessage` / `window.__dandy_recv`.
- FilePicker uses a GTK chooser (starts in cwd) and sends the absolute path.

## Build

```sh
make
```

Needs `webkit2gtk-4.1` and `../../facade/lib/`.

## Usage

```sh
./dandy --facaded-socket <uri> --session-id <id> [--theme NAME]
```

With squiz (single-app preview):

```sh
squiz -f ./dandy -b app.face -l app_logic
```

`--theme NAME` loads `styles/NAME.css` as the page theme.

## Install layout

`tools/update.sh` copies the binary + assets to `~/.facade/lib/dandy/` and
symlinks `~/bin/dandy` there. Assets must live beside the real executable —
a bare binary in `~/bin` gives a blank page.

## Widget mapping

| Facade widget  | HTML element                         |
|----------------|--------------------------------------|
| Window         | div.mw-window                        |
| Box            | div.mw-box (flexbox)                 |
| MenuBar/Menu   | div.mw-menubar / dropdown popup      |
| MenuItem       | button or hr (hint "separator")      |
| Label          | span.mw-label                        |
| Button         | button.mw-button                     |
| Entry          | input.mw-entry                       |
| TextArea       | textarea.mw-textarea                 |
| Markdown       | div.mw-markdown (simple_markdown)    |
| ComboBox       | select                               |
| FilePicker     | input[type=file] (+ GTK chooser)     |

Design notes for agents: [`plan.md`](plan.md)
