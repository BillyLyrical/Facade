# apps/brochure — the Go markdown companion

One window, a doc tree, a Markdown pane. The human picks; the app only
moves text. Built for the demonstrator **network** beat: app on broker
A, window via broker B (QUIC + PSK). Never takes a seat. Never drives
anyone else's UI.

## Files

| Path | Role |
|------|------|
| `main.go` | catalog scan (pure) → load (pure) → bind wire |
| `brochure.face` | Top bar: MenuBar · HSpacer · Combo · FilePicker; Markdown pane + title |
| `landing.md` | compelling preloaded doc (index 0) |
| `Makefile` | `go build` + `install` → `~/bin/brochure`; rpath `~/.facade/lib` then in-tree (deploy-safe) |
| `go.mod` | module + `replace` → `../../bindings/go` |

## Shape

```
scanDocs(root, landing) → []Doc{key,title,path}
loadDoc(Doc)            → (title, body)
indexOfKey(docs, pick)  → i          # pick is combo index or key
```

`pick` signal (ComboBox onchange) carries the **index as a decimal
string** (veneer `on_combo_changed`). We accept index or key.
`open` (FilePicker onchange) carries an absolute path.

Var bindings (default PROP_TEXT / PROP_OPTIONS):

| Var | Direction | Widget |
|-----|-----------|--------|
| `docs` | app → face | ComboBox `options` (comma-separated keys) |
| `title` | app → face | Label text |
| `body` | app → face | Markdown `text` |

## Layout / fill (no spec change)

There is **no** `width("100%")` / `sizing("grow")` in the live language.
`P0006`/`P0007` are integer pixels; `expandable` (`P0039`) is only legal
on **HSpacer/VSpacer**. Real proportional fill is SqueezeBox
(`facade/doc/todo/window_sizing.md`) — committee/spec season.

What brochure relies on instead (veneer face policy):

- `pack_child` treats **Markdown** and **ScrolledViewport** as content
  panes and packs them `expand+fill` by default.
- `fill` follows `expand` (it used to be tied to `margin>0`, which left
  expanded panes natural-size and centred — the “tiny Markdown” bug).
- Do **not** wrap Markdown in another ScrolledViewport; it already has
  an internal scroller.

veneer `md_render` fixes that came out of this (worth knowing):

- cmark nodes are **not** GObjects — `g_object_set_data` on them was the
  208 `G_IS_OBJECT` criticals and why tags never stuck.
- Start marks need **left_gravity** or they slide to the end as text is
  inserted (empty tag range → no bold headings).
- Softbreaks must insert a space or words glue (`againstthe`).

## Build / run

```sh
make -C apps/brochure

# against a broker (local UDS)
FACADE_BROKER_URI=unix://$FACADE_HOME/sock/facaded.sock \
  apps/brochure/brochure --docs facade/doc

# or via squiz (single-app harness)
squiz -f faces/veneer/veneer \
      -b apps/brochure/brochure.face \
      -l apps/brochure/brochure
```

Flags: `--uri`, `--docs`, `--landing`, `--blueprint`.
Env: `FACADE_BROKER_URI`, `FACADE_DOC_DIR`.

## Network beat (one box)

Two brokers, real QUIC + PSK. See `apps/demonstrator/script.md` Phase C
and `facade/doc/demo_peer.md`. The human starts broker A (face listener)
from printed commands; brochure runs on B the same way. The window appears on A's
face. Honest non-claim: co-located, same desktop, two brokers.

## Design rule

The demonstrator does **not** control brochure. It prints commands and
narrates. The human picks docs. The guide never takes the seat.
