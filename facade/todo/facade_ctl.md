# facade-ctl — Session inspector & controller

> Status: Design (v0.9 scope frozen pending implementation)
> Date: 2026-08-11
> Builds on: session face stickiness, capture path, admin allowlist
> Sibling: `facade_acme.md` (LLM-built UIs — different seat)
> Enables: headless GUI tests, LLM app driving, later a11y tree dumps

## The idea

A CLI that lets an agent (or script) **read and drive Facade sessions**
without a mouse — xdotool’s job, but semantic (widgets, vars, signals)
instead of pixels and keycodes.

**It is not an app.** It does not replace countdown/synth logic.
It takes the **face seat** (renderer/controller peer) on sessions it is
given, so it can hold the real widget tree and emit the same signals a
button would.

```
app (countdown) ──tree──► facade-ctl (face) ◄── CLI ── LLM / test / human script
        ▲                       │
        └──── signals / vars ───┘
```

## Roles (do not merge with facade-acme)

| | **facade-ctl** | **facade-acme** |
|---|---|---|
| Seat | Face | Bind (app) |
| Job | Inspect / drive sessions we don’t “own” as logic | Host LLM-authored blueprints as a real app |
| Tree | Wire-faithful (`on_widget` / `on_prop`) | Registers bp text; sees its own app callbacks |
| Who picks Face | ctl *is* the face when attached | User/visage picks veneer/rapture/etc. |

## Security model — Option B (own-and-drive + observe)

**Default: no admin. No writes into sessions ctl does not hold.**

| Mode | May do | May not do |
|---|---|---|
| **Own / given** | Full tree, set vars, send signals, capture, close | — |
| **Observe** | sessions list, blueprint-derived tree, var snapshot, screenshot if path allows | set / signal / switch_face |
| **`--admin` (opt-in)** | `query_*`, explicit `session_switch_face` | Implicit admin on every run |

**Rationale:** universal inject (old “option A”) is xdotool with extra
steps and no auth. Face sockets today have no peer-cred; until remote
auth lands (`proxy.md`, `transports.md`), ctl must not be a global write
key. Admin stays a flag, never the default identity.

**Attach policy:** one face per surface (current rule). To drive a live
user session: explicit `--take` → `CMD_SWITCH_FACE` → ctl becomes face →
switch back when done. Observe mode never steals the window.

## Transport / remote

v0.9 is **local only** (`unix://` to facaded). Same wire protocol as
any peer — later `--connect quic://…` is a URI change, not a rewrite.
faceded remains the routing/auth daemon for peers; ctl is a normal peer,
not a special daemon. QUIC is desired but parked (`proxy.md`).

## v0.9 scope (C, libfacade-face + control channel)

### In

- **Language:** C99; binary `~/bin/facade-ctl`
- **In-tree:** `faces/facade-ctl/` (face seat) or `tools/facade-ctl/` —
  prefer **`faces/facade-ctl/`** so Makefile/plan.md match other faces
  if it links `libfacade-face`; CLI wrapper may live in same dir.
- **Control channel for LLM:** stdio JSON-lines on the CLI process that
  owns the face connection (see `facade_acme.md` for the shared command
  style). Unix socket optional later if a long-lived ctl is needed.
- **Commands (v0.9):**

  | Command | Meaning |
  |---------|---------|
  | `sessions` | `CMD_STATE_SESSIONS` dump |
  | `tree [surface]` | Blueprint-shaped + live props from face callbacks |
  | `vars` / `var <name>` | Cached / bound values |
  | `set <var> <value>` | `facade_face_send_var_*` (own/given only) |
  | `signal <name> [payload]` | Same path as widget `onclick` (own/given only) |
  | `screenshot [path]` | Via bind/face capture when applicable |
  | `take <session>` / `release` | Admin opt-in face swap |
  | `quit` | Clean disconnect |

- **Output:** indented text (LLM-friendly) matching blueprint structure;
  optional `--json` later. Node addresses = **var names and signal names**
  (what apps already speak), not a parallel `@n1` scheme. Wire `node_id`
  may appear for debugging but is not the primary handle.
- **Non-goals v0.9:** multi-face on one session, multi-user co-drive,
  QUIC, focus/geometry a11y props, pixel click injection, Perl.

### Out (phased)

| Phase | Content |
|-------|---------|
| v1.0 | Stable `ui_tree` format shared with acme/a11y docs; diff-after-act |
| v1.5 | Read-only multi-viewer (second attach observe); focus/bounds props |
| v2. | Multi-driver + multi-host; identity beyond local pid; QUIC deploy |

## Relationship to remote architecture

Docs/todo already describe facaded as **routing + auth daemon** for
local and remote peers, brokers talking to each other, QUIC desired.
facade-ctl does not implement that; it **consumes** it later as a
standard client. Keep ctl’s CLI transport-agnostic (URI in, protocol out).

## Open decisions

1. Exact stdio framing (one JSON object per line vs length-prefixed) —
   match whatever facade-acme settles on so one shim serves both.
2. Screenshot in observe mode: only if capture can be authorized
   without giving write; may be own/given-only in v0.9.
3. Directory: `faces/facade-ctl/` vs `tools/facade-ctl/` at impl time.

## Success criteria (v0.9)

- [ ] List sessions and print a readable tree for a running app
- [ ] Own/given session: set var + fire signal; app logic reacts
- [ ] Observe session: read-only; refuses set/signal without `--admin`/`take`
- [ ] No admin flag in default help path / default invocations
- [ ] Works against countdown + veneer/rapture without code changes to those apps
