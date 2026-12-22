# facade-acme — LLM-puppetable Blueprint host

## Purpose

Normal Facade **bind/app** whose blueprint is supplied at runtime (stdio
JSON-lines). The human picks the Face; acme never switches faces.
See `../../facade/doc/facade_acme.md` for product scope.

## Seat

Bind only (`libfacade-bind`). Not a face. Not admin.

## Control (v0.9)

One JSON object per stdin line; one reply object on stdout.

| cmd | fields | effect |
|-----|--------|--------|
| `load` / `reload` | `bp` or `path` | First = `register`; later = `reload`. Scrape `onclick`/`onchange` and register signal handlers. |
| `set` | `var`, `value`, optional `surface` | `send_var_*` to one surface or all; cache value (`from_app=1`, re-published on `on_surface_ready`) |
| `get` | `var` | cached value |
| `state` | — | surfaces, vars, bp bytes, last error |
| `signals` | optional `clear` | drain event ring `{t,seq,type,name,surface,payload}`; `seq` is monotonic (survives clear) |
| `wait` | `until`, `silence_ms`, `timeout_ms`/`ms`, `tail` | blocking sink: `why=match\|silence\|deadline` + matching `event` + `tail[]`. `until`: `{surface}` `{next}` `{signal}` `{var,eq}` `{event_after}` (string sugar ok) |
| `screenshot` | optional `path`, `surface`, `all`, `timeout_ms` | face-toolkit capture → `png_b64` (+ file if `path`) |
| `surfaces` | — | surface id list |
| `quit` | — | disconnect, exit 0 |

Errors: `{"ok":false,"cmd":"…","err":"…"}`.

## Signal names

Same rule as every app: names live in the blueprint. On each load/reload,
parse the bp text for `onclick("…")` / `onchange("…")` and
`facade_bind_on_signal` each unique name. No bind catch-all API.

## Files

- `facade-acme.c` — CLI + bind loop + JSON-lines (**jansson**)
- `acme.face` — sample bp (install / `--bp`)
- `Makefile` — same pattern as countdown/hello; links `-ljansson` only here
- `plan.md` — this file

## Build dep

`libjansson-dev` — **app-local**, not required for bind/face/facaded.

## Non-goals

Admin, face switch, unix socket, HTML, multi-user, remote QUIC.
