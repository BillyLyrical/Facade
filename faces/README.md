# faces/ — Facade renderers

A **face** draws the widget tree an app declares. Apps never draw.

| Face | Toolkit | Notes |
|------|---------|--------|
| [veneer](veneer/) | GTK3 | Default reference face |
| [flint](flint/) | FLTK 1.4 | C++; veneer parity target |
| [dandy](dandy/) | HTML + WebSocket | Browser UI |
| [facade-ctl](facade-ctl/) | headless CLI | JSON-lines seat/observer |

Writing a new face (dispatch tables, props, lifecycle): [`plan.md`](plan.md)

C SDK for faces: [`../bindings/c/README.md`](../bindings/c/README.md)
