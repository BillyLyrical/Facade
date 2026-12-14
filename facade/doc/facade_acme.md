# facade-acme — LLM-puppetable Blueprint host

> Status: **Implemented** (`apps/facade-acme/`, commit `6ed82a8`)  
>   Scope lives here; agent usage: `../../apps/facade-acme/ai-acme-advice.md`
> Date: 2026-08-11 (moved `todo/` → `doc/` after implementation)
> Builds on: blueprint format, hot reload, capture, face stickiness
> Sibling: `facade_ctl.md` (inspector/driver — different seat)
> Enables: on-the-fly human UIs, agent-driven GUI tests, widget lab

## The idea

**facade-acme** (formerly sketched as “pilot”) is a normal Facade
**app** (bind seat) whose purpose is to be **puppeted**: an LLM (or
test) supplies **Blueprint text on the wire**, gets a real pixel window
in the **Face the user chooses**, then sets/reads vars and observes
events with a fine-grained control API.

```
LLM / agent ──control (stdio|sock)──► facade-acme (bind/app)
                                          │
                                     REGISTER / reload (bp string)
                                          │
                                          ▼
                                       facaded ──tree──► Face (user’s choice: veneer, rapture, …)
                                          ▲                    │
                                          └── vars / signals ──┘  human clicks
```

**Not HTML/CSS/JS.** Layout is `.face` Blueprint only — declarative,
renderer-agnostic, “BIG never MALICIOUS.” Widget power grows via the
yearly widget/spec process, not via a scripting escape hatch in the
layout format.

## Roles

| | **facade-acme** | **facade-ctl** |
|---|---|---|
| Seat | **Bind / app** (owns blueprint + logic) | **Face** (renders or holds tree for foreign apps) |
| Creates UIs | **Yes** — bp string → hot reload | No — reads/drives existing sessions |
| Human Face | **User/visage chooses**; acme never auto-switches | ctl *is* the face when attached |
| Default auth | Normal app; no admin required | Observe vs own; admin opt-in |

acme **does not replace** the Face. It is the Logic side. Multi-window
blueprints (countdown2-style) work the same as any app.

## Why this is useful (agent + product)

- Spin up a form/dialog/wizard in seconds without a new C app
- Mutate layout live (`reload`) while the user keeps the same Face
- Drive logic with `set` / record human `signals` / assert `state`
- Screenshot via existing capture for visual verification
- Lab for new widgets and for a future shared `ui_tree` dump format
- Path toward “Facade as the best LLM harness”: agents compose UIs from
  a sane, secure descriptor instead of brittle DOM scripting

## Control interface (v0.9)

### Transport choice: stdio first, socket optional

**LLMs do not “call unix sockets” natively** — they call tools. Any
local channel is fine if a **shim** exposes it:

- **C shim = facade-acme itself** reading commands on **stdin** (or a
  unix socket later) and writing JSON on stdout
- Agent runs `facade-acme` (or `facade-acme --sock …`) as a subprocess
  or talks to a long-lived process via a small wrapper

**v0.9: stdio JSON-lines** (one command object in, one reply out).
Same command set can later bind to a unix socket without changing
semantics. Long-lived sock only if we need multi-command sessions
without keeping a process in the agent’s foreground.

### Commands (v0.9)

| Command | Meaning |
|---------|---------|
| `load` / `reload` | Blueprint text or path → `facade_bind_register` / `facade_bind_reload` |
| `set <var> <value>` | `facade_bind_send_var_*` |
| `get <var>` / `state` | Cached vars, surface ids, last error |
| `signals [clear]` | Drain recorded `on_signal` (and useful `on_var`) events |
| `wait <ms>` | Pump poll loop / wait for activity |
| `screenshot <path>` | `facade_bind_capture_surface` → PNG |
| `surfaces` | Surface list from bind |
| `quit` | Clean disconnect |

**Event log:** ring buffer of `{t, type, name, surface, payload}` so the
agent does not race the poll loop.

**Errors:** explicit `{ok:false, err:…}` — no silent failure.

### Example session

```
{"cmd":"load","bp":"App[ Window[ title(\"Synth Patch\") Box[ Slider[ text(\"Cutoff\") bind(\"cutoff\") ] Button[ text(\"Save\") onclick(\"save\") ] ] ] ]"}
{"cmd":"set","var":"cutoff","value":420}
{"cmd":"signals"}
{"cmd":"screenshot","path":"test/facade_acme/tmp/ui.png"}
{"cmd":"reload","bp":"…v2…"}
{"cmd":"quit"}
```

(Exact widget/property names must match `spec/` — examples are
illustrative.)

## What acme is NOT

- Not a replacement for studying **foreign** apps → `facade_ctl.md`
- Not a browser, not CSS/JS, not an admin tool by default
- Not multi-user co-drive (see ctl / remote phases)
- Not responsible for choosing or swapping the user’s Face

## Widget set

v0.9 uses whatever is already in `spec/Widgets.d` / `blueprint.md`
(Window, Box, Grid, Label, Title, Button, Entry, Slider, Checkbox,
ComboBox, Link, Image, FilePicker, Dialog, Separator, Var, …).

**Expansion:** yearly widget buy-in process; track requests in
`new_widgets.md`. Acme is the first consumer that will stress layout
density (forms, toolbars, multi-window) — feed gaps back into specs,
do not fork a private widget dialect.

## Implementation (done)

| Piece | Approach |
|-------|----------|
| Location | `apps/facade-acme/` (it is an app) + `plan.md` |
| Language | C99, link `libfacade-bind` (same as visage/countdown) |
| Blueprint | argv/file for initial bp; `reload` for on-the-fly |
| Face | Default registry face; user switches freely |
| Logs | `~/.facade/log/` / `test/NAME/tmp` conventions when under test |
| Install | `~/bin/facade-acme` via existing tools |

## Non-goals (v0.9)

- Unix socket (design-compatible; implement if stdio hurts)
- Auto `switch_face`, admin commands, crossapp server
- HTML/CSS/JS interop, remote QUIC (URI-ready only)
- Full `ui_tree` sharing with facade-ctl (align formats in v1.0)

## Success criteria (v0.9)

- [x] `load` a blueprint string → human sees windows on chosen Face
- [x] `reload` a different bp → hot reload, same session
- [x] `set` / `state` round-trip; `signals` records a human click
- [ ] `screenshot` writes a PNG via existing capture  
  (headless / capture path may still be incomplete — verify before closing)
- [ ] Multi-window bp (two `Window[]`) works on rapture and veneer  
  (rapture multi-window still open elsewhere)
- [x] No admin, no face auto-switch, no HTML path

## Open decisions

1. Exact JSON schema (envelope, value types) — freeze with facade-ctl
   so one mental model covers both shims.
2. Whether acme and ctl share a tiny command/dispatch library or stay
   separate binaries with duplicated thin parsers (prefer separate until
   the third consumer appears).
3. Directory name on disk: `facade-acme` binary vs `acme` — keep
   **facade-** prefix in docs and install name for theme consistency.
