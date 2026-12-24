# faces/ — Facade renderers

A **face** draws the widget tree an app declares. Apps never draw.

| Face | Toolkit | Notes |
|------|---------|--------|
| [veneer](veneer/) | GTK3 | Default reference face |
| [flintlock](flintlock/) | FLTK 1.4 | C++; bluesteel look; veneer parity target |
| [dandy](dandy/) | WebKitGTK | HTML face, embedded in-process |
| [trinket](trinket/) | Tk 8.6 | facade-kv → ttk themes; XGetImage capture |
| [pewter](pewter/) | newt/slang | TUI face; text + PNG capture |
| [facade-ctl](facade-ctl/) | headless CLI | JSON-lines seat/observer |

Out-of-tree (sibling `../faces/`, not in this repo): rapture, cockpit.

Writing a new face (dispatch tables, props, lifecycle): [`plan.md`](plan.md)

C SDK for faces: [`../bindings/c/README.md`](../bindings/c/README.md)
