# brochure

Go markdown reader/display for the Facade doc tree: one window with a
`ComboBox` of docs, a `FilePicker` for opening any `.md` file, a title
`Label`, and a `Markdown` pane.

Built as the companion app for the demonstrator's network beat (Phase C):
app on broker B, window via broker A over QUIC + PSK.

## Build / run

```sh
# needs Go and libfacade-bind (make -C facade/src/bind or tools/update.sh)
make -C apps/brochure
make -C apps/brochure install   # ~/bin/brochure + brochure.face + landing.md

# against a broker (local UDS):
FACADE_BROKER_URI=unix://$FACADE_HOME/sock/facaded.sock \
  apps/brochure/brochure --docs facade/doc

# or via squiz (single-app harness):
squiz -f faces/veneer/veneer \
      -b apps/brochure/brochure.face \
      -l apps/brochure/brochure
```

Flags: `--uri`, `--docs`, `--landing`, `--blueprint`.
Env: `FACADE_BROKER_URI` (or `FACADE_BIND_URI`), `FACADE_DOC_DIR`.

## Signals / vars

| Direction | Name | Role |
|-----------|------|------|
| face → app | `pick` | ComboBox selection (decimal index or doc key) |
| face → app | `open` | FilePicker path (`.md` outside the catalog) |
| app → face | `docs` | ComboBox options (comma-separated keys) |
| app → face | `title` | Title label text (first `# ` heading or basename) |
| app → face | `body` | Markdown pane text |

`landing.md` (index 0) is preloaded before the rest of the doc tree.

## Network beat

In [`../demonstrator/`](../demonstrator/) Phase C, the guide prints
commands to start broker A (face listener) and `brochure` on B (or runs
`test/demonstrator/tmp/start_peer.sh`). The guide never starts or drives
`brochure` — you pick the docs.

- Tour script: [`../demonstrator/script.md`](../demonstrator/script.md) (Phase C)
- Peer demo one-pager: [`../../facade/doc/demo_peer.md`](../../facade/doc/demo_peer.md)
- Design notes for agents: [`plan.md`](plan.md)
