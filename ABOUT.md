# Facade

Facade is a UI framework in C99. Apps declare interface as blueprint trees; a broker daemon (`facaded`) resolves, validates, and emits those trees to viewer processes (faces). After handoff the app talks to the face directly. Bindings ship for C, Go, Perl, and Python. Faces currently include GTK3 (veneer), Clay/Raylib (rapture), wxWidgets (waxeye), and a WebSocket viewer (dandy).

The tree is on the V4 lifecycle: one teardown funnel, reason codes on every close, hide-first then destroy, REPLACING cutover for reload and face swap, and crash recovery that keeps the app alive. `test/lifecycle` covers those paths and is green. Specs under `facade/spec/` are the source of truth for widgets and properties.
