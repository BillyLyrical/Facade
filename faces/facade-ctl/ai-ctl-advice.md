# ai-ctl-advice — Using facade-ctl as an agent

> Practical notes for LLMs/scripts driving `facade-ctl`.
> Companion: `../../facade/doc/facade_ctl.md` (product scope),
> `plan.md` (implementation map), sibling `apps/facade-acme/ai-acme-advice.md`.

## What it is

A **face-seat** inspector/driver: you connect to facaded’s **FACE** socket,
optionally **take** a live session’s seat, read the real widget tree, then
`set` vars / fire `signal`s like a button would. Then **release** so the
previous face comes back.

| | **facade-ctl** | **facade-acme** |
|---|---|---|
| Seat | Face (renderer peer) | Bind (app/logic) |
| Job | Inspect / drive sessions you don’t own as logic | Host your own blueprint as an app |
| Link | `libfacade-face` only | `libfacade-bind` only |
| Admin | **No** | No (unless you add it) |

**Not:** pixel xdotool, multi-viewer observe, co-drive (two writers), QUIC.

Binary: `~/bin/facade-ctl`  
Control: **one JSON object per stdin line → one JSON reply on stdout**

```bash
facade-ctl [--facaded-socket FACE_URI] [--face-type NAME]
facade-ctl sessions          # one-shot FACE_SESSIONS dump
```

FACE socket default: `unix://$FACADE_HOME/sock/face.sock`  
(`--facaded-socket` is the same flag spawned faces get — it is the **FACE**
socket, not bind.)

First line out: `{"ok":true,"cmd":"ready","face_uri":"…","face_type":"facade-ctl"}`.

## What you can use it for

| Use | How |
|-----|-----|
| Discover what’s running | `sessions` (or one-shot `facade-ctl sessions`) |
| Read a live UI without a mouse | `take` → `tree` (widgets, props, binds) |
| Drive an existing app (countdown, games…) | `take` → `set` / `signal` → app reacts |
| Headless GUI tests | take, assert tree/vars, signal, release |
| Hand the window back | `release` (restores previous face, no app restart) |
| Check seat state | `state` |

**Not for:** authoring blueprints (use facade-acme), stealing seats without
take, observe-only live trees (v1.5), screenshots (headless → unsupported).

## Command cheat sheet

| cmd | required | notes |
|-----|----------|--------|
| `sessions` | — | list sessions + surfaces + face_type + sm state |
| `take` | `session` (int) | optional `surface` (0/omit = first live) |
| `release` | seated | FACE_RELEASE then disconnect |
| `tree` | seated + tree | DFS flat list of widgets |
| `vars` | — | cached var values from binds / `on_var` |
| `var` | `name` | one cached value |
| `set` | `var`, `value` | seat only; type inferred (int/float/bool/string) |
| `signal` | `name` | optional `payload`; seat only |
| `screenshot` | — | always `unsupported` (headless) |
| `wait` | optional `ms` (def 100) | pump face I/O |
| `state` | — | connected, seated, session, surface, nodes, vars |
| `quit` | — | also on stdin EOF |

Errors: `{"ok":false,"cmd":"…","err":"…"}` — **check `ok` every line.**

Common `err` values on take/release: `busy`, `denied`, `no_session`,
`not seated`, `already seated`, `tree timeout`, `recv failed` (FACE socket
down / no reply).

## Golden path (agent loop)

```text
ready
sessions                              → pick session id
take {session: N}                     → ok, nodes ≥ 1, listen uri
tree                                  → inspect widgets / binds / text
set  {var:"count", value:"5"}         → ok  (app must be reconnected)
signal {name:"onclick", payload:"…"}  → ok  (name from the UI / bp)
wait {ms:500}                         → let app react
state / vars / tree                   → verify
release                               → ok; previous face respawns
quit
```

**Always `wait` (or rely on take’s built-in tree wait) before `set`.**
Take already waits up to 5s for the tree and pumps ~400ms for the app to
reconnect to the listen URI. If `set` says *app not connected*, `wait`
a bit longer and retry — do not take again.

## Rules that will bite you

1. **One seat per surface.** Second `take` while seated → `already seated`
   on the same process; another process → `busy`.
2. **`set` / `signal` only when seated.** After `release` (or never taken)
   they refuse. That is intentional (no global write key).
3. **`release` is the clean hand-back.** Dropping the process without
   release is crash recovery: broker may respawn **current** `face_type`
   (`facade-ctl`), not the previous renderer. Prefer explicit `release`.
4. **Order:** reply `release` first, then the broker restores the old face.
   You can `quit` immediately after a successful `release`.
5. **Tree is rebuilt on each NEW_SURFACE.** Don’t cache node ids across
   take/release or hot-reload; re-issue `tree`.
6. **Var names come from the app’s blueprint** (`bind("…")`), not from ctl.
   Signal names come from the UI (`onclick("…")` etc.). Don’t invent names
   the app never registered.
7. **No admin, no bind.** Don’t look for `STATE_SESSIONS` or `--admin` here.
8. **Observe without take:** only `sessions` / `state`. Live `tree` needs
   a seat (multi-viewer is v1.5).

## How it breaks (so you don’t panic)

1. **`sessions` → `recv failed` / `connect failed`**  
   facaded not running, or FACE socket path wrong.  
   → `systemctl --user status facaded`; check `$FACADE_HOME/sock/face.sock`;
   or pass `--facaded-socket unix://…/face.sock`.

2. **`take` → `busy`**  
   Another ctl (or pending external hello) holds the seat; or replace in
   flight.  
   → `release` the other holder; wait; retry. Don’t stack takes.

3. **`take` → `no_session`**  
   Bad id, or app already gone.  
   → Re-`sessions`; pick an active session (app_handle live, surface not DEAD).

4. **`take` → `tree timeout`**  
   REPLACE armed but no NEW_SURFACE in 5s (spawn/face issue).  
   → Check `~/.facade/log/facaded.log` and `facade-ctl.log`. Retry take
   after a short wait; if stuck, restart facaded.

5. **`set` → `send failed (app not connected?)`**  
   App hasn’t reconnected to ctl’s listen URI yet.  
   → `{"cmd":"wait","ms":1000}` then retry `set`. Still failing: app may
   have QUIT during replace.

6. **`tree` → `not seated — take first`**  
   Expected before take / after release.  
   → `take` again if you still need the UI.

7. **`release` → `not seated`**  
   Already released, or never took, or process restarted.  
   → `state` to confirm; only release if `seated:true`.

8. **Human still has the old window**  
   After release, previous face (veneer/flintlock) is spawned again — that’s
   correct. During take, the old face got HIDE; the user sees ctl’s
   “window” only if something renders (ctl is headless — the *app* talks
   to ctl’s listen URI; there may be **no visible window** while seated).

9. **stdin EOF**  
   Treated like quit. Fine for one-shot pipes.  
   → If you EOF without `release`, seat drops via disconnect (crash path).

## Seated vs not (mental model)

```
disconnected ──connect──► connected (sessions/state only)
     │
     │ take
     ▼
  seated ── tree / set / signal / vars
     │
     │ release
     ▼
  disconnected (prev face restored by broker)
```

`state.seated` is the source of truth.

## vs facade-acme (when to use which)

| Goal | Tool |
|------|------|
| Ship a new LLM-authored UI as an app | **facade-acme** (`load` bp) |
| Read/drive an **existing** session (countdown, game, …) | **facade-ctl** (`take`) |
| React to clicks on *your* blueprint | acme `signals` |
| Fire the same signal a button would on *someone else’s* UI | ctl `signal` |
| List what’s running without taking a seat | ctl `sessions` |

You can run both: acme hosts a blueprint; ctl takes a *different* session
to inspect/drive it. Don’t take the session acme just registered unless
you intend to steal its face.

## Logging

- ctl: `~/.facade/log/facade-ctl.log`
- broker: `~/.facade/log/facaded.log` (`FACE_ATTACH`, `FACE_RELEASE`,
  `REPLACE`, `FACE_HELLO`, `OK_SURFACE`)
- listen sockets: `$FACADE_HOME/sock/facade-ctl-<session>-<nonce>.sock`

Clear `~/.facade/log` before a clean test if grepping for one run.

## Build / install

```bash
# dep: libjansson-dev (same as facade-acme)
make -C faces/facade-ctl
make -C faces/facade-ctl install   # → ~/bin/facade-ctl
# or: tools/update.sh  (builds + installs libs + bins)
```

## Do / Don’t

| Do | Don’t |
|----|--------|
| Check `ok` on every reply | Assume take worked if `tree` is empty |
| `sessions` → pick id → `take` → `tree` | `set` before seated |
| `release` before `quit` when you took | Rely on disconnect as “clean” hand-back |
| Use real var/signal names from `tree`/`app` | Invent `onclick` names the app never bound |
| One take at a time | Parallel ctl processes on one session |
| Treat screenshot as N/A | Block the loop on PNG |
| Keep ctl short-lived per task | Leave a seat held overnight |

## Minimal copy-paste session

```bash
export FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
export DISPLAY="${DISPLAY:-localhost:11.0}"   # if the restored face needs it

printf '%s\n' \
  '{"cmd":"sessions"}' \
  '{"cmd":"take","session":1}' \
  '{"cmd":"tree"}' \
  '{"cmd":"state"}' \
  '{"cmd":"release"}' \
  '{"cmd":"quit"}' \
| ~/bin/facade-ctl
```

One-shot discover (no seat):

```bash
~/bin/facade-ctl sessions
```

## Success criteria (v0.9) — what “works” means for you

- [ ] List sessions via `FACE_SESSIONS` and print a readable tree after take  
- [ ] Own/given: `set` + `signal`; app logic reacts  
- [ ] `take` + `release` restore previous face without app restart  
- [x] Refuses `set`/`signal` when not seat  
- [x] No bind link, no admin on default help  
- [ ] Works against countdown + veneer/flintlock with **no app code changes**

If a live run fails one of the open boxes, capture `state`, the error
line, and `facaded.log` around `FACE_ATTACH` / `REPLACE` / `OK_SURFACE`.
