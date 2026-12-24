# ai-acme-advice — Using facade-acme as an agent

> Practical notes from driving `facade-acme` against a live facaded + veneer.
> Companion: `../../facade/doc/facade_acme.md` (product scope).

## What it is

A **bind-side** host: you send Blueprint text, a Face the *user* chose
renders it, you `set` vars and read `signals`. You are the Logic seat,
not the renderer. Not admin. Not a face.

Binary: `~/bin/facade-acme`  
Control: **one JSON object per stdin line → one JSON reply on stdout**

```bash
facade-acme [--facaded-socket URI] [--bp FILE | --bp-text TEXT] [--name NAME]
```

First line out: `{"ok":true,"cmd":"ready","registered":true|false}`.

## Command cheat sheet

| cmd | required | notes |
|-----|----------|--------|
| `load` / `reload` | `bp` **or** `path` | First successful load = `register`; later = `reload` |
| `set` | `var`, `value` | optional `surface` (default: all surfaces) |
| `get` | `var` | from acme’s cache (what *we* set + any `on_var`) |
| `state` | — | surfaces, vars, bp_len, signal count, last_err |
| `signals` | optional `clear` | drain ring `{t,seq,type,name,surface,payload}` |
| `wait` | — | **blocking sink** — see below |
| `screenshot` | — | optional `path`, `surface`, `all`, `timeout_ms` — returns `png_b64` (toolkit surface) |
| `surfaces` | — | live surface ids |
| `quit` | — | graceful; also on stdin EOF |

Errors always: `{"ok":false,"cmd":"…","err":"…"}` — check `ok` every line.

## Wait — the blocking sink (prefer this over polling)

Block on one command instead of spinning on `signals`. Reply always has
`why` ∈ `match` | `silence` | `deadline` (like suck’s exit codes) plus the
matching `event` and optional `tail` context.

```text
wait {until:"surface", ms:8000}                     → why=match  (after load)
wait {until:{signal:"go"}, timeout_ms:30000}        → why=match, event.name=go
wait {until:{var:"title", eq:"done"}}               → why=match  (or already true)
wait {until:{next:true}, silence_ms:30000}          → why=silence if the human goes quiet
wait {until:{signal:"x"}, timeout_ms:2000, tail:5}  → tail = last 5 events
wait {until:{event_after:42}}                       → replay from seq watermark
```

- `until` object: `{surface:true}` `{next:true}` `{signal:name}`
  `{var:name[,eq:val]}` `{event_after:seq}`. String sugar: `"next"`,
  `"surface"`, `"signal:go"`, `"var:title=done"`.
- Two clocks: `silence_ms` = nothing at all arrived (human idle);
  `timeout_ms` / `ms` = hard cap. Either may be 0=off. Defaults:
  predicate → `timeout_ms:30000`, bare `wait` → `ms:100` pump.
- `seq` is monotonic (survives `signals clear`). `event_after:N` matches
  events still in the ring; `next` only matches events that arrive while
  waiting.
- A predicate already true (e.g. `var` eq set) returns `match` immediately
  — no pump.

## Golden path (agent loop)

```text
ready
load {bp}                          → ok, signals:N
wait {until:"surface", ms:8000}    → why=match, surfaces ≥ 1
set  status "hello"                → ok
wait {until:{signal:"go"}, timeout_ms:60000, silence_ms:30000}
                                   → why=match (human clicked) or silence (nudge)
set  score "1"                     → update UI
quit
```

**Always `wait` after `load`/`reload` before `set`.** Face spawn is async;
`set` with no surfaces fails.

## Blueprint rules (same as every Facade app)

- Renderer-agnostic `.face` text only — no HTML/CSS/JS.
- Widget/prop names from `spec/` (`blueprint.md`).
- **Signal names = `onclick("…")` / `onchange("…")` in the bp you send.**
  Acme scrapes them on each load/reload and registers handlers.
  You choose the names; keep them stable across reloads if you want the
  same handler (names are never unregistered).
- **Var names are yours** (`bind("score")`). Push with `set`; display via
  `Var[bind("…")]` in the tree.
- Multi-window: multiple `Window[]` under one `App`/root — same as countdown2.
- User picks the Face (veneer/flintlock/…). Do not expect acme to switch it.

## Limits observed

| Limit | Value | What happens |
|-------|-------|----------------|
| Signal handlers | **64** (`BIND_MAX_SIGNALS`) | Extra `onclick` names silently fail to register (`log_warn` only). ~80 buttons hit this. Prefer fewer, named actions over one button per cell. |
| Signal names on reload | accumulate | Reload with new names **adds**; old names stay. Can fill 64 over many reloads. Prefer a stable action set. |
| Var cache | acme-local | `get`/`state` show what acme set (and `on_var` if any), not a full face mirror. |
| Events ring | 128 | Oldest dropped under flood; drain with `signals` often. |
| Blueprint size | multi-KB OK | 3KB / 64 signals loaded fine. |
| Stdin | line-oriented | One JSON **object** per line. `bp` string may contain `\n` escapes, not raw newlines. |

## How it breaks (so you don’t panic)

1. **`set` → `no surfaces`**  
   Load didn’t finish, or you quit too early.  
   → `wait` with `until":"surface"` after load.

2. **`screenshot` → `timeout`** (known)  
   Capture request is sent; PNG never comes back on this stack/veneer path.  
   → Treat screenshot as **unreliable** until fixed; use `state` + `signals`  
   for verification. Don’t block the whole script on PNG.

3. **`load` of garbage → `ok:true` but no UI**  
   `facade_bind_register` can return 0 while the broker **parse fails** later  
   (log: `parse error: expected widget name`). Acme may not see the error.  
   → Keep blueprints valid; check `state.surfaces` after wait. If empty,  
   the bp didn’t take.

4. **`reload` changes surface id**  
   Close surface 1 → new surface **2** (or next id).  
   → Re-read `surfaces` / `state` after reload; don’t cache old ids.

5. **Human clicks you didn’t model**  
   Unknown `onclick` → bind logs `no handler` and drops it.  
   → Scrape names from **your** bp; don’t invent names in the UI only.

6. **`get` unknown var**  
   Never `set` it and no `on_var` yet.  
   → `set` first, or read `state.vars`.

7. **Quit races**  
   Piping `load` + `quit` without wait → session dies before FACE_HELLO  
   (`FACE_HELLO: unknown session`). Harmless but noisy.  
   → Always wait for surface before quit if you care about clean teardown.

8. **stdin EOF**  
   Treated like quit (rc=0) after current command. Fine for one-shot pipes.

## Driving a human-visible game / form

Pattern used for **Acme Dungeon** (`games/dungeon.face` + `play_dungeon.py`):

1. `load` game bp (buttons → `door1`…`reset`).
2. `wait` until surface (human sees veneer window).
3. Loop: `wait` a few seconds → `signals clear:true` → on `doorN` compute  
   → `set` `msg`/`score`/`title`.
4. `quit` when done.

Acme **does not inject clicks**. Only the human (or a face-level tool)  
activates widgets. Your job is **react + update vars**.

Example game bp path:  
`apps/facade-acme/games/dungeon.face`

## Multi-session

Several `facade-acme` processes can run at once (separate bind sessions,  
shared veneer face process). Keep `--name` distinct for log grepping.

## Logging

- Acme: `~/.facade/log/facade-acme.log`
- Broker: `~/.facade/log/facaded.log` (`HELLO`, `REGISTER`, `OK_SURFACE`, parse errors)
- Face: `$FACADE_HOME/log/veneer.log` (same rule as apps)

Clear logs before a clean test if you’re grepping for new sessions only.

## Build

```bash
# dep: libjansson-dev (app-local only)
make -C apps/facade-acme
make -C apps/facade-acme install   # → ~/bin/facade-acme
```

Core `bind` / `face` / `facaded` do **not** need jansson.

## Do / Don’t

| Do | Don’t |
|----|--------|
| Check `ok` on every reply | Assume load worked if surfaces stay `[]` |
| `wait` until surface after load/reload | Pipe load→quit with no wait |
| Stable `onclick` / `bind` names | Scrape ad-hoc names every reload until 64 |
| Drive UI via `set` + `signals` | Expect raw mouse/key events |
| Keep bp valid `.face` | Send HTML or half-finished brackets |
| Treat screenshot as optional | Hard-fail the agent loop on capture timeout |

## Minimal copy-paste session

```bash
export DISPLAY=localhost:11.0   # if faces need it
printf '%s\n' \
  '{"cmd":"load","path":"/home/clam/dev/Facade/Facade/apps/facade-acme/acme.face"}' \
  '{"cmd":"wait","ms":8000,"until":"surface"}' \
  '{"cmd":"set","var":"status","value":"hi"}' \
  '{"cmd":"state"}' \
  '{"cmd":"signals","clear":true}' \
  '{"cmd":"quit"}' \
| ~/bin/facade-acme --name my-demo
```
